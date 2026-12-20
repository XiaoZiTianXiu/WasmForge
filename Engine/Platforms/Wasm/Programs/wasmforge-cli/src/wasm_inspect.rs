//! Static WebAssembly binary inspector for WasmForge / Xinchuang deployment compatibility.
//! Parses official WebAssembly sections (Custom `target_features`, Import, Memory, Code, Data)
//! via LEB128 without external tools and emits accurate, zero-false-positive verdicts across
//! Windows Chrome, UOS/Kylin Chromium 124-132, LoongArch64, ARM64, HarmonyOS ArkWeb, and Safari.

use serde::Serialize;
use std::fs;
use std::path::Path;

#[derive(Debug, Clone, Serialize)]
pub struct TargetVerdict {
    pub target: &'static str,
    /// "pass", "warn", or "fail"
    pub status: &'static str,
    pub reason: String,
}

#[derive(Debug, Clone, Serialize)]
pub struct WasmInspectReport {
    pub path: String,
    pub file_size_bytes: u64,
    pub code_size_bytes: u64,
    pub data_size_bytes: u64,
    pub has_memory: bool,
    pub memory64: bool,
    pub shared_memory: bool,
    pub initial_mib: f64,
    pub maximum_mib: Option<f64>,
    pub has_target_features_section: bool,
    pub target_features: Vec<String>,
    pub simd128: Option<bool>,
    pub relaxed_simd: Option<bool>,
    pub atomics: Option<bool>,
    pub bulk_memory: Option<bool>,
    pub wasm_exceptions: Option<bool>,
    pub verdicts: Vec<TargetVerdict>,
}

fn read_uleb128(data: &[u8], pos: &mut usize) -> Result<u64, String> {
    let mut val = 0u64;
    let mut shift = 0u32;
    loop {
        let b = *data
            .get(*pos)
            .ok_or_else(|| "unexpected EOF decoding LEB128".to_string())?;
        *pos += 1;
        if shift < 64 {
            val |= ((b & 0x7f) as u64) << shift;
        }
        if (b & 0x80) == 0 {
            return Ok(val);
        }
        shift = shift.saturating_add(7);
        if shift > 70 {
            return Err("LEB128 integer too long".to_string());
        }
    }
}

fn read_str<'a>(data: &'a [u8], pos: &mut usize) -> Result<&'a str, String> {
    let len = read_uleb128(data, pos)? as usize;
    let end = pos
        .checked_add(len)
        .filter(|&e| e <= data.len())
        .ok_or_else(|| "truncated string in wasm binary".to_string())?;
    let s = std::str::from_utf8(&data[*pos..end]).unwrap_or("");
    *pos = end;
    Ok(s)
}

fn parse_limits(data: &[u8], pos: &mut usize) -> Result<(bool, bool, u64, Option<u64>), String> {
    let flags = read_uleb128(data, pos)? as u8;
    let has_max = (flags & 0x01) != 0;
    let shared = (flags & 0x02) != 0;
    let memory64 = (flags & 0x04) != 0;
    let init_pages = read_uleb128(data, pos)?;
    let max_pages = if has_max {
        Some(read_uleb128(data, pos)?)
    } else {
        None
    };
    Ok((memory64, shared, init_pages, max_pages))
}

/// Parses the LLVM/Emscripten `target_features` custom section (prefix byte '+' used, '-' disallowed, '=' required).
fn parse_target_features(payload: &[u8]) -> Vec<String> {
    let mut out = Vec::new();
    let mut pos = 0usize;
    let Ok(count) = read_uleb128(payload, &mut pos) else {
        return out;
    };
    for _ in 0..count {
        let Some(&prefix) = payload.get(pos) else { break };
        pos += 1;
        let Ok(name) = read_str(payload, &mut pos) else { break };
        if (prefix == b'+' || prefix == b'=') && !name.is_empty() {
            out.push(name.to_string());
        }
    }
    out
}

pub fn inspect_wasm_bytes(path_label: &str, data: &[u8]) -> Result<WasmInspectReport, String> {
    if data.len() < 8 || &data[0..4] != b"\0asm" {
        return Err(format!("{path_label}: not a valid WebAssembly binary (missing \\0asm header)"));
    }

    let mut pos = 8usize;
    let mut code_size = 0u64;
    let mut data_size = 0u64;
    let mut has_memory = false;
    let mut memory64 = false;
    let mut shared_memory = false;
    let mut initial_pages = 0u64;
    let mut max_pages: Option<u64> = None;
    let mut has_tf = false;
    let mut target_features = Vec::new();

    while pos < data.len() {
        let section_id = data[pos];
        pos += 1;
        let sec_size = read_uleb128(data, &mut pos)? as usize;
        let sec_end = pos
            .checked_add(sec_size)
            .filter(|&e| e <= data.len())
            .ok_or_else(|| format!("{path_label}: truncated section {section_id}"))?;
        let sec = &data[pos..sec_end];
        pos = sec_end;

        match section_id {
            // Section 0: Custom (look for LLVM `target_features`)
            0 => {
                let mut sp = 0usize;
                if let Ok(name) = read_str(sec, &mut sp) {
                    if name == "target_features" {
                        has_tf = true;
                        target_features = parse_target_features(&sec[sp..]);
                    }
                }
            }
            // Section 2: Import (may import memory from JS, typical for -pthread builds)
            2 => {
                let mut sp = 0usize;
                if let Ok(count) = read_uleb128(sec, &mut sp) {
                    for _ in 0..count {
                        if read_str(sec, &mut sp).is_err() || read_str(sec, &mut sp).is_err() {
                            break;
                        }
                        let Some(&kind) = sec.get(sp) else { break };
                        sp += 1;
                        match kind {
                            0 => { let _ = read_uleb128(sec, &mut sp); }
                            1 => {
                                sp = sp.saturating_add(1);
                                let _ = parse_limits(sec, &mut sp);
                            }
                            2 => {
                                if let Ok((m64, sh, init_p, max_p)) = parse_limits(sec, &mut sp) {
                                    has_memory = true;
                                    memory64 |= m64;
                                    shared_memory |= sh;
                                    initial_pages = init_p;
                                    max_pages = max_p;
                                }
                            }
                            3 => { sp = sp.saturating_add(2); }
                            4 => { sp = sp.saturating_add(1); let _ = read_uleb128(sec, &mut sp); }
                            _ => break,
                        }
                    }
                }
            }
            // Section 5: Memory
            5 => {
                let mut sp = 0usize;
                if let Ok(count) = read_uleb128(sec, &mut sp) {
                    if count > 0 {
                        if let Ok((m64, sh, init_p, max_p)) = parse_limits(sec, &mut sp) {
                            has_memory = true;
                            memory64 |= m64;
                            shared_memory |= sh;
                            initial_pages = init_p;
                            max_pages = max_p;
                        }
                    }
                }
            }
            10 => code_size = sec.len() as u64,
            11 => data_size = sec.len() as u64,
            _ => {}
        }
    }

    let has_feat = |name: &str| -> Option<bool> {
        if has_tf {
            Some(target_features.iter().any(|f| f == name))
        } else {
            None
        }
    };
    let simd128 = has_feat("simd128");
    let relaxed_simd = has_feat("relaxed-simd");
    let atomics = has_feat("atomics");
    let bulk_memory = has_feat("bulk-memory");
    let wasm_exceptions = has_feat("exception-handling");
    let has_relaxed = relaxed_simd == Some(true);

    let initial_mib = (initial_pages as f64) / 16.0;
    let maximum_mib = max_pages.map(|p| (p as f64) / 16.0);
    let max_val = maximum_mib.unwrap_or(0.0);

    let mut verdicts = Vec::with_capacity(6);
    verdicts.push(TargetVerdict {
        target: "Windows Chrome/Edge 133+",
        status: "pass",
        reason: if memory64 {
            "Supports Memory64, threads, SIMD128, and WebGPU Core.".to_string()
        } else {
            "Supports lowered wasm32, threads, SIMD128, and WebGPU Core.".to_string()
        },
    });
    verdicts.push(TargetVerdict {
        target: "UOS/Kylin Chromium 124-132",
        status: if has_relaxed { "warn" } else { "pass" },
        reason: if has_relaxed {
            "Uses relaxed-simd target feature; disable -WasmRelaxedSimd for older domestic browsers.".to_string()
        } else if !has_tf {
            "target_features section stripped; verify -WasmRelaxedSimd is disabled.".to_string()
        } else {
            "No relaxed-simd; compatible via WasmForge unorm8x4 swizzle and Compatibility Mode fallback.".to_string()
        },
    });
    verdicts.push(TargetVerdict {
        target: "LoongArch64 (Loongson 3A6000)",
        status: if memory64 || has_relaxed { "warn" } else { "pass" },
        reason: if memory64 {
            "Memory64 binary: pair with -WasmDualArch so LoongBrowser <M134 auto-selects lowered wasm32.".to_string()
        } else if has_relaxed {
            "relaxed-simd enabled; may be unsupported on early LoongArch64 V8 LSX backends.".to_string()
        } else {
            "Lowered wasm32 without relaxed-simd runs cleanly across LoongArch64 Chromium kernels.".to_string()
        },
    });
    verdicts.push(TargetVerdict {
        target: "Kunpeng / Phytium ARM64 Linux",
        status: if max_val > 4096.0 { "warn" } else { "pass" },
        reason: if max_val > 4096.0 {
            format!("Maximum heap {max_val:.0} MiB exceeds 4 GiB; relies on wasm-profile.js memory ladder on 8 GB hosts.")
        } else {
            "Compatible (worker threads capped automatically at 6 on >=24-core servers).".to_string()
        },
    });
    verdicts.push(TargetVerdict {
        target: "HarmonyOS 6.0 ArkWeb (M132)",
        status: if memory64 {
            "fail"
        } else if has_relaxed {
            "warn"
        } else {
            "pass"
        },
        reason: if memory64 {
            "Memory64-only binary fails on ArkWeb without lowered wasm32; ship -WasmDualArch or -WasmLowerMemory64.".to_string()
        } else if has_relaxed {
            "Disable -WasmRelaxedSimd for widest ArkWeb compatibility.".to_string()
        } else {
            "Lowered wasm32 compatible with HarmonyOS 6.0 ArkWeb M132 (pair with ASTC texture set).".to_string()
        },
    });
    verdicts.push(TargetVerdict {
        target: "Safari / iOS 26",
        status: if memory64 || has_relaxed { "warn" } else { "pass" },
        reason: if memory64 {
            "Safari requires lowered wasm32 (-WasmDualArch / -WasmLowerMemory64).".to_string()
        } else if has_relaxed {
            "Verify relaxed-simd support on target WebKit version.".to_string()
        } else {
            "Lowered wasm32 compatible with Safari/iOS 26 WebGPU.".to_string()
        },
    });

    Ok(WasmInspectReport {
        path: path_label.to_string(),
        file_size_bytes: data.len() as u64,
        code_size_bytes: code_size,
        data_size_bytes: data_size,
        has_memory,
        memory64,
        shared_memory,
        initial_mib: (initial_mib * 10.0).round() / 10.0,
        maximum_mib: maximum_mib.map(|v| (v as f64).round()),
        has_target_features_section: has_tf,
        target_features,
        simd128,
        relaxed_simd,
        atomics,
        bulk_memory,
        wasm_exceptions,
        verdicts,
    })
}

pub fn inspect_wasm_file(path: &Path) -> Result<WasmInspectReport, String> {
    let data = fs::read(path).map_err(|e| format!("failed to read {}: {e}", path.display()))?;
    inspect_wasm_bytes(&path.display().to_string(), &data)
}

fn fmt_opt_bool(v: Option<bool>) -> &'static str {
    match v {
        Some(true) => "true",
        Some(false) => "false",
        None => "unknown (stripped)",
    }
}

pub fn print_report(r: &WasmInspectReport) {
    println!(
        "WasmForge Binary Inspector: {} ({:.2} MiB | code={:.2} MiB, data={:.2} MiB)",
        r.path,
        r.file_size_bytes as f64 / (1024.0 * 1024.0),
        r.code_size_bytes as f64 / (1024.0 * 1024.0),
        r.data_size_bytes as f64 / (1024.0 * 1024.0),
    );
    println!(
        "  memory: {} | shared={} | init={:.1} MiB | max={}",
        if !r.has_memory {
            "none"
        } else if r.memory64 {
            "memory64 (i64)"
        } else {
            "wasm32 (i32)"
        },
        r.shared_memory,
        r.initial_mib,
        r.maximum_mib
            .map(|m| format!("{m:.1} MiB"))
            .unwrap_or_else(|| "unbounded".to_string())
    );
    println!(
        "  target_features ({}): simd128={} relaxed_simd={} atomics={} bulk_memory={} exceptions={}",
        if r.has_target_features_section {
            format!("{} declared", r.target_features.len())
        } else {
            "absent/stripped".to_string()
        },
        fmt_opt_bool(r.simd128),
        fmt_opt_bool(r.relaxed_simd),
        fmt_opt_bool(r.atomics),
        fmt_opt_bool(r.bulk_memory),
        fmt_opt_bool(r.wasm_exceptions)
    );
    for v in &r.verdicts {
        println!("  [{:>4}] {} — {}", v.status.to_ascii_uppercase(), v.target, v.reason);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn push_uleb(buf: &mut Vec<u8>, mut v: u64) {
        loop {
            let mut b = (v & 0x7f) as u8;
            v >>= 7;
            if v != 0 {
                b |= 0x80;
            }
            buf.push(b);
            if v == 0 {
                break;
            }
        }
    }

    fn append_target_features(out: &mut Vec<u8>, feats: &[&str]) {
        let mut sec = Vec::new();
        let name = b"target_features";
        push_uleb(&mut sec, name.len() as u64);
        sec.extend_from_slice(name);
        push_uleb(&mut sec, feats.len() as u64);
        for f in feats {
            sec.push(b'+');
            push_uleb(&mut sec, f.len() as u64);
            sec.extend_from_slice(f.as_bytes());
        }
        out.push(0); // custom section
        push_uleb(out, sec.len() as u64);
        out.extend_from_slice(&sec);
    }

    fn build_wasm(mem_flags: u8, init_pages: u64, max_pages: Option<u64>, feats: &[&str], code_body: &[u8]) -> Vec<u8> {
        let mut out = vec![0, b'a', b's', b'm', 1, 0, 0, 0];
        out.extend_from_slice(&[1, 4, 1, 0x60, 0, 0]);
        out.extend_from_slice(&[3, 2, 1, 0]);
        let mut mem = vec![1, mem_flags];
        push_uleb(&mut mem, init_pages);
        if let Some(m) = max_pages {
            push_uleb(&mut mem, m);
        }
        out.push(5);
        push_uleb(&mut out, mem.len() as u64);
        out.extend_from_slice(&mem);
        let mut body = vec![0];
        body.extend_from_slice(code_body);
        body.push(0x0B);
        let mut code = vec![1];
        push_uleb(&mut code, body.len() as u64);
        code.extend_from_slice(&body);
        out.push(10);
        push_uleb(&mut out, code.len() as u64);
        out.extend_from_slice(&code);
        if !feats.is_empty() {
            append_target_features(&mut out, feats);
        }
        out
    }

    #[test]
    fn detects_memory64_shared_and_fails_arkweb() {
        let wasm = build_wasm(0x07, 8192, Some(65536), &["atomics", "simd128"], &[]);
        let r = inspect_wasm_bytes("test64.wasm", &wasm).unwrap();
        assert!(r.memory64);
        assert!(r.shared_memory);
        assert_eq!(r.initial_mib, 512.0);
        assert_eq!(r.maximum_mib, Some(4096.0));
        assert_eq!(r.relaxed_simd, Some(false));
        let ark = r.verdicts.iter().find(|v| v.target.contains("HarmonyOS")).unwrap();
        assert_eq!(ark.status, "fail");
    }

    #[test]
    fn no_false_positive_from_random_code_bytes_matching_relaxed_simd() {
        // Code section contains raw bytes 0xFD 0x81 0x02 and 0x06/0x08/0x1F,
        // but target_features declares only simd128 + atomics.
        let wasm = build_wasm(0x03, 16, Some(1024), &["atomics", "simd128"], &[0xFD, 0x81, 0x02, 0x06, 0x08, 0x1F]);
        let r = inspect_wasm_bytes("norelaxed.wasm", &wasm).unwrap();
        assert_eq!(r.simd128, Some(true));
        assert_eq!(r.relaxed_simd, Some(false));
        assert_eq!(r.wasm_exceptions, Some(false));
        assert!(r.verdicts.iter().all(|v| v.status == "pass"));
    }

    #[test]
    fn detects_declared_relaxed_simd_in_target_features() {
        let wasm = build_wasm(0x03, 16, Some(1024), &["simd128", "relaxed-simd", "exception-handling"], &[]);
        let r = inspect_wasm_bytes("relaxed.wasm", &wasm).unwrap();
        assert_eq!(r.relaxed_simd, Some(true));
        assert_eq!(r.wasm_exceptions, Some(true));
        let uos = r.verdicts.iter().find(|v| v.target.contains("124-132")).unwrap();
        assert_eq!(uos.status, "warn");
    }

    #[test]
    fn handles_stripped_target_features_gracefully() {
        let wasm = build_wasm(0x03, 1024, Some(32768), &[], &[]);
        let r = inspect_wasm_bytes("stripped.wasm", &wasm).unwrap();
        assert!(!r.has_target_features_section);
        assert_eq!(r.relaxed_simd, None);
        assert_eq!(r.simd128, None);
    }

    #[test]
    fn detects_imported_memory_section() {
        let mut out = vec![0, b'a', b's', b'm', 1, 0, 0, 0];
        let mut imp = vec![1];
        imp.push(3); imp.extend_from_slice(b"env");
        imp.push(6); imp.extend_from_slice(b"memory");
        imp.push(2);
        imp.push(0x07);
        push_uleb(&mut imp, 4096);
        push_uleb(&mut imp, 131072);
        out.push(2);
        push_uleb(&mut out, imp.len() as u64);
        out.extend_from_slice(&imp);
        let r = inspect_wasm_bytes("imp.wasm", &out).unwrap();
        assert!(r.has_memory && r.memory64 && r.shared_memory);
        assert_eq!(r.maximum_mib, Some(8192.0));
    }

    #[test]
    fn rejects_invalid_magic() {
        assert!(inspect_wasm_bytes("bad.wasm", b"not-wasm").is_err());
    }
}
