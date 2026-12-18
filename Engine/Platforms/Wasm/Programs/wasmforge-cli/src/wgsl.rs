//! Static WebGPU WGSL parser, validator, and cross-browser / domestic-GPU portability linter
//! powered by WebGPU's official Rust shader front-end (`naga`).
//!
//! Accepts:
//! - A single `.wgsl` file
//! - A `WebGPUPrewarm-*.json` pack (lints every embedded `modules[].desc.code` WGSL shader!)
//! - A directory (recursively scans all `.wgsl` and `WebGPUPrewarm-*.json` files)

use naga::front::wgsl;
use naga::valid::{Capabilities, ValidationFlags, Validator};
use rayon::prelude::*;
use serde::Serialize;
use std::fs;
use std::path::{Path, PathBuf};
use std::time::Instant;
use walkdir::WalkDir;

#[derive(Debug, Serialize)]
pub struct WgslFinding {
    pub source: String,
    pub severity: &'static str,
    pub message: String,
}

#[derive(Debug, Serialize)]
pub struct WgslLintReport {
    pub modules_checked: usize,
    pub errors: usize,
    pub warnings: usize,
    pub elapsed_ms: u64,
    pub findings: Vec<WgslFinding>,
}

struct ShaderUnit {
    label: String,
    code: String,
}

fn collect_units(target: &Path) -> Result<Vec<ShaderUnit>, String> {
    let mut files: Vec<PathBuf> = Vec::new();
    if target.is_file() {
        files.push(target.to_path_buf());
    } else if target.is_dir() {
        for e in WalkDir::new(target).follow_links(false).into_iter().filter_map(|e| e.ok()) {
            if !e.file_type().is_file() {
                continue;
            }
            let p = e.path();
            let name = p.file_name().and_then(|s| s.to_str()).unwrap_or("");
            if name.ends_with(".wgsl")
                || (name.starts_with("WebGPUPrewarm-") && name.ends_with(".json"))
            {
                files.push(p.to_path_buf());
            }
        }
    } else {
        return Err(format!("path does not exist: {}", target.display()));
    }

    let mut units = Vec::new();
    for file in files {
        let name = file.file_name().and_then(|s| s.to_str()).unwrap_or("");
        if name.ends_with(".wgsl") {
            let code = fs::read_to_string(&file)
                .map_err(|e| format!("failed to read {}: {e}", file.display()))?;
            units.push(ShaderUnit {
                label: file.display().to_string(),
                code,
            });
        } else if name.ends_with(".json") {
            let text = fs::read_to_string(&file)
                .map_err(|e| format!("failed to read {}: {e}", file.display()))?;
            let val: serde_json::Value = serde_json::from_str(&text)
                .map_err(|e| format!("invalid JSON in {}: {e}", file.display()))?;
            if let Some(mods) = val.get("modules").and_then(|v| v.as_array()) {
                for (idx, m) in mods.iter().enumerate() {
                    if let Some(code) = m
                        .get("desc")
                        .and_then(|d| d.get("code"))
                        .and_then(|c| c.as_str())
                    {
                        let id = m.get("id").and_then(|v| v.as_str()).unwrap_or("mod");
                        units.push(ShaderUnit {
                            label: format!("{}#{}[{}]", file.display(), id, idx),
                            code: code.to_string(),
                        });
                    }
                }
            }
        }
    }
    Ok(units)
}

fn lint_single(unit: &ShaderUnit) -> Vec<WgslFinding> {
    let mut findings = Vec::new();

    // Portability advisories (conservative domestic GPU & mobile/Firefox checks)
    if unit.code.contains("enable chromium_experimental_") {
        findings.push(WgslFinding {
            source: unit.label.clone(),
            severity: "warning",
            message: "uses non-standard `chromium_experimental_*` extension (unsupported on Firefox/Safari)".to_string(),
        });
    }
    if unit.code.contains("enable subgroups") {
        findings.push(WgslFinding {
            source: unit.label.clone(),
            severity: "warning",
            message: "requires WebGPU `subgroups` feature (desktop SM5/Nanite only; verify fallback on mobile/conservative GPUs)".to_string(),
        });
    }

    match wgsl::parse_str(&unit.code) {
        Err(err) => {
            findings.push(WgslFinding {
                source: unit.label.clone(),
                severity: "error",
                message: format!("WGSL parse error: {}", err.emit_to_string(&unit.code)),
            });
        }
        Ok(module) => {
            // Enable full desktop WebGPU capabilities so valid SM5/subgroup/f16 shaders aren't false-flagged
            let mut validator = Validator::new(ValidationFlags::all(), Capabilities::all());
            if let Err(err) = validator.validate(&module) {
                findings.push(WgslFinding {
                    source: unit.label.clone(),
                    severity: "error",
                    message: format!("WGSL validation error: {}", err.emit_to_string(&unit.code)),
                });
            }
            // Check storage-buffer binding density per shader (UE mobile/conservative GPUs often limit to 8-9)
            let storage_count = module
                .global_variables
                .iter()
                .filter(|(_, gv)| matches!(gv.space, naga::AddressSpace::Storage { .. }))
                .count();
            if storage_count > 10 {
                findings.push(WgslFinding {
                    source: unit.label.clone(),
                    severity: "warning",
                    message: format!(
                        "declares {storage_count} storage buffers (>10 may exceed conservative/mobile maxStorageBuffersPerShaderStage)"
                    ),
                });
            }
        }
    }
    findings
}

/// Semantics-preserving WGSL minifier: strips line comments (`//`) and nested block comments (`/* ... */`),
/// collapses redundant whitespace, and removes unnecessary spaces around safe punctuation tokens.
/// Always validates the minified output with `naga::front::wgsl::parse_str`; if parsing fails on any
/// experimental extension syntax, returns the original `source` unchanged.
pub fn minify_wgsl(source: &str) -> String {
    let bytes = source.as_bytes();
    let len = bytes.len();
    let mut stripped = String::with_capacity(len);
    let mut i = 0;
    let mut block_depth = 0usize;

    while i < len {
        if block_depth > 0 {
            if i + 1 < len && bytes[i] == b'/' && bytes[i + 1] == b'*' {
                block_depth += 1;
                i += 2;
            } else if i + 1 < len && bytes[i] == b'*' && bytes[i + 1] == b'/' {
                block_depth -= 1;
                i += 2;
                if block_depth == 0 {
                    stripped.push(' ');
                }
            } else {
                i += 1;
            }
            continue;
        }
        if i + 1 < len && bytes[i] == b'/' && bytes[i + 1] == b'/' {
            i += 2;
            while i < len && bytes[i] != b'\n' {
                i += 1;
            }
            stripped.push('\n');
            continue;
        }
        if i + 1 < len && bytes[i] == b'/' && bytes[i + 1] == b'*' {
            block_depth = 1;
            i += 2;
            continue;
        }
        // Preserve UTF-8 characters safely
        let ch = source[i..].chars().next().unwrap();
        stripped.push(ch);
        i += ch.len_utf8();
    }

    // Token-aware whitespace compaction: preserve single spaces between adjacent word chars
    // and between operators that could merge (e.g. `- -`, `+ +`, `/ *`, `< <`, `> >`).
    let mut out = String::with_capacity(stripped.len());
    let mut pending_space = false;
    let mut last_byte: Option<u8> = None;

    let is_word = |b: u8| b.is_ascii_alphanumeric() || b == b'_' || b == b'.';
    let could_merge_op = |a: u8, b: u8| {
        matches!(
            (a, b),
            (b'-', b'-')
                | (b'+', b'+')
                | (b'/', b'/')
                | (b'/', b'*')
                | (b'*', b'/')
                | (b'<', b'<')
                | (b'<', b'=')
                | (b'>', b'>')
                | (b'>', b'=')
                | (b'&', b'&')
                | (b'|', b'|')
                | (b'=', b'=')
                | (b'!', b'=')
                | (b'-', b'>')
        )
    };

    for ch in stripped.chars() {
        if ch.is_whitespace() {
            if last_byte.is_some() {
                pending_space = true;
            }
            continue;
        }
        let next_b = if ch.is_ascii() { ch as u8 } else { b'_' };
        if pending_space {
            if let Some(prev) = last_byte {
                if (is_word(prev) && is_word(next_b)) || could_merge_op(prev, next_b) {
                    out.push(' ');
                }
            }
            pending_space = false;
        }
        out.push(ch);
        last_byte = Some(next_b);
    }

    if out.len() >= source.len() {
        return source.to_string();
    }
    // Verify with naga parser so we never risk shipping malformed WGSL
    if wgsl::parse_str(&out).is_ok() {
        out
    } else {
        source.to_string()
    }
}

pub fn lint_wgsl(target: &Path) -> Result<WgslLintReport, String> {
    let t0 = Instant::now();
    let units = collect_units(target)?;
    let findings: Vec<WgslFinding> = units
        .par_iter()
        .flat_map(|u| lint_single(u))
        .collect();
    let errors = findings.iter().filter(|f| f.severity == "error").count();
    let warnings = findings.iter().filter(|f| f.severity == "warning").count();
    Ok(WgslLintReport {
        modules_checked: units.len(),
        errors,
        warnings,
        elapsed_ms: t0.elapsed().as_millis() as u64,
        findings,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn wgsl_lint_accepts_valid_and_rejects_broken_shader() {
        let dir = std::env::temp_dir().join(format!("wasmforge_wgsl_test_{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();

        let good = dir.join("good.wgsl");
        fs::write(&good, "@compute @workgroup_size(1) fn main() {}\n").unwrap();
        let r_good = lint_wgsl(&good).unwrap();
        assert_eq!(r_good.modules_checked, 1);
        assert_eq!(r_good.errors, 0);

        let bad = dir.join("bad.wgsl");
        fs::write(&bad, "@compute @workgroup_size(1) fn main() { let x: u32 = true; }\n").unwrap();
        let r_bad = lint_wgsl(&bad).unwrap();
        assert_eq!(r_bad.modules_checked, 1);
        assert!(r_bad.errors >= 1);

        let verbose = "// header comment\n/* nested /* block */ comment */\n@compute @workgroup_size(1, 1, 1)\nfn main(@builtin(global_invocation_id) id : vec3<u32>) {\n    let a : u32 = id.x + 1u;\n    _ = a;\n}\n";
        let min = minify_wgsl(verbose);
        assert!(min.len() < verbose.len() * 3 / 4, "expected >25% shrink: {min}");
        assert!(wgsl::parse_str(&min).is_ok());

        let _ = fs::remove_dir_all(&dir);
    }
}
