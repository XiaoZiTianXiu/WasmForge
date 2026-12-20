//! Production Wasm crash stack symbolicator (`wasmforge-cli symbolicate`).
//!
//! Resolves opaque browser crash frames (`wasm-function[18423]:0x1a2b`, `wasm-function[42]`)
//! against Emscripten `.symbols` (`<func_idx>:<name>`) and `.psym` (`BUILD_ID <hex>` / `FUNC <idx> <addr> <name>`)
//! debug symbol files produced into `Saved/StagedBuilds/Wasm-Debug/`.

use serde::Serialize;
use std::collections::HashMap;
use std::fs;
use std::path::Path;

#[derive(Debug, Default)]
pub struct SymbolMap {
    pub build_id: Option<String>,
    pub by_index: HashMap<u32, String>,
    pub by_offset: Vec<(u64, String)>,
}

#[derive(Debug, Serialize)]
pub struct SymbolicateReport {
    pub symbols_loaded: usize,
    pub symbol_build_id: Option<String>,
    pub trace_build_id: Option<String>,
    pub build_id_mismatch: bool,
    pub frames_resolved: usize,
    pub lines: Vec<String>,
}

/// Loads symbols from either a single `.symbols`/`.psym` file or the first matching file in a directory (e.g. `Wasm-Debug`).
pub fn load_symbols(path: &Path) -> Result<SymbolMap, String> {
    let target_file = if path.is_dir() {
        find_symbol_file_in_dir(path)?
    } else {
        path.to_path_buf()
    };

    let text = fs::read_to_string(&target_file)
        .map_err(|e| format!("read symbols {}: {e}", target_file.display()))?;

    let mut map = SymbolMap::default();
    for raw_line in text.lines() {
        let line = raw_line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        // .psym header: "BUILD_ID <hex>" or "MODULE ... <hex>"
        if let Some(rest) = line.strip_prefix("BUILD_ID ") {
            let id = rest.trim();
            if !id.is_empty() {
                map.build_id = Some(id.to_ascii_uppercase());
            }
            continue;
        }
        if let Some(rest) = line.strip_prefix("FUNC ") {
            // Format: FUNC <index> <hex_offset> <name>
            let mut parts = rest.splitn(3, ' ');
            if let (Some(idx_s), Some(off_s), Some(name)) =
                (parts.next(), parts.next(), parts.next())
            {
                if let Ok(idx) = idx_s.parse::<u32>() {
                    map.by_index.insert(idx, name.trim().to_string());
                }
                let clean_off = off_s.trim_start_matches("0x").trim_start_matches("0X");
                if let Ok(off) = u64::from_str_radix(clean_off, 16) {
                    map.by_offset.push((off, name.trim().to_string()));
                }
            }
            continue;
        }
        // Standard Emscripten --emit-symbol-map format: "<func_index>:<symbol_name>"
        if let Some((idx_s, name)) = line.split_once(':') {
            if let Ok(idx) = idx_s.trim().parse::<u32>() {
                let sym = name.trim();
                if !sym.is_empty() {
                    map.by_index.insert(idx, sym.to_string());
                }
            }
        }
    }
    map.by_offset.sort_by_key(|(off, _)| *off);
    Ok(map)
}

fn find_symbol_file_in_dir(dir: &Path) -> Result<std::path::PathBuf, String> {
    let entries = fs::read_dir(dir)
        .map_err(|e| format!("read symbols dir {}: {e}", dir.display()))?;
    let mut candidates = Vec::new();
    for entry in entries.flatten() {
        let p = entry.path();
        if p.is_file() {
            if let Some(name) = p.file_name().and_then(|s| s.to_str()) {
                let lower = name.to_ascii_lowercase();
                if lower.ends_with(".symbols") || lower.ends_with(".psym") {
                    candidates.push(p);
                }
            }
        }
    }
    candidates.sort();
    candidates
        .into_iter()
        .next()
        .ok_or_else(|| format!("no .symbols or .psym file found in {}", dir.display()))
}

/// Symbolicates a browser Wasm stack trace text using `map`.
pub fn symbolicate_trace(trace_text: &str, map: &SymbolMap) -> SymbolicateReport {
    let mut trace_build_id: Option<String> = None;
    let mut frames_resolved = 0usize;
    let mut out_lines = Vec::new();

    for raw_line in trace_text.lines() {
        if trace_build_id.is_none() {
            if let Some(idx) = raw_line.find("Build ID:") {
                let id = raw_line[idx + "Build ID:".len()..]
                    .trim()
                    .split_whitespace()
                    .next()
                    .unwrap_or("");
                if !id.is_empty() {
                    trace_build_id = Some(id.to_ascii_uppercase());
                }
            }
        }

        let (rewritten, resolved_here) = rewrite_line(raw_line, map);
        frames_resolved += resolved_here;
        out_lines.push(rewritten);
    }

    let build_id_mismatch = match (&map.build_id, &trace_build_id) {
        (Some(a), Some(b)) => !a.eq_ignore_ascii_case(b),
        _ => false,
    };

    SymbolicateReport {
        symbols_loaded: map.by_index.len().max(map.by_offset.len()),
        symbol_build_id: map.build_id.clone(),
        trace_build_id,
        build_id_mismatch,
        frames_resolved,
        lines: out_lines,
    }
}

fn rewrite_line(line: &str, map: &SymbolMap) -> (String, usize) {
    let marker = "wasm-function[";
    let Some(start) = line.find(marker) else {
        return (line.to_string(), 0);
    };
    let after = &line[start + marker.len()..];
    let Some(close) = after.find(']') else {
        return (line.to_string(), 0);
    };
    let idx_str = &after[..close];
    let Ok(func_idx) = idx_str.parse::<u32>() else {
        return (line.to_string(), 0);
    };

    if let Some(sym) = map.by_index.get(&func_idx) {
        let mut out = String::with_capacity(line.len() + sym.len() + 4);
        out.push_str(&line[..start]);
        out.push_str(sym);
        out.push_str(" [");
        out.push_str(&line[start..start + marker.len() + close + 1]);
        out.push(']');
        out.push_str(&after[close + 1..]);
        return (out, 1);
    }

    // Fallback: resolve by hex code offset `:0x...` when `.psym` offset table is loaded
    let tail = &after[close + 1..];
    if let Some(hex_start) = tail.find("0x").or_else(|| tail.find("0X")) {
        let hex_digits: String = tail[hex_start + 2..]
            .chars()
            .take_while(|c| c.is_ascii_hexdigit())
            .collect();
        if let Ok(off) = u64::from_str_radix(&hex_digits, 16) {
            if let Some(sym) = lookup_by_offset(&map.by_offset, off) {
                let mut out = String::with_capacity(line.len() + sym.len() + 4);
                out.push_str(&line[..start]);
                out.push_str(sym);
                out.push_str(" [");
                out.push_str(&line[start..start + marker.len() + close + 1]);
                out.push(']');
                out.push_str(tail);
                return (out, 1);
            }
        }
    }

    (line.to_string(), 0)
}

fn lookup_by_offset<'a>(table: &'a [(u64, String)], addr: u64) -> Option<&'a str> {
    if table.is_empty() {
        return None;
    }
    match table.binary_search_by_key(&addr, |(off, _)| *off) {
        Ok(i) => Some(table[i].1.as_str()),
        Err(0) => None,
        Err(i) => Some(table[i - 1].1.as_str()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn symbolicate_resolves_emscripten_symbols_and_psym_build_id() {
        let tmp = std::env::temp_dir().join(format!("wf_sym_test_{}", std::process::id()));
        let _ = fs::remove_dir_all(&tmp);
        fs::create_dir_all(&tmp).unwrap();

        let sym_path = tmp.join("DemoGame.wasm.symbols");
        fs::write(
            &sym_path,
            "BUILD_ID A1B2C3D4\n42:FWebGPUCommandContext::RHIDrawIndexedPrimitive\n108:UE::Wasm::TickFrame\n",
        )
        .unwrap();

        let map = load_symbols(&tmp).unwrap();
        assert_eq!(map.build_id.as_deref(), Some("A1B2C3D4"));
        assert_eq!(map.by_index.len(), 2);

        let trace = "Module Build ID: a1b2c3d4\nRuntimeError: unreachable\n    at wasm-function[42]:0x12af\n    at wasm-function[108]:0x4400\n    at onClick (index.html:12:3)\n";
        let rep = symbolicate_trace(trace, &map);
        assert!(!rep.build_id_mismatch);
        assert_eq!(rep.frames_resolved, 2);
        assert!(rep.lines[2].contains("FWebGPUCommandContext::RHIDrawIndexedPrimitive"));
        assert!(rep.lines[3].contains("UE::Wasm::TickFrame"));
        assert_eq!(rep.lines[4], "    at onClick (index.html:12:3)");

        let _ = fs::remove_dir_all(&tmp);
    }
}
