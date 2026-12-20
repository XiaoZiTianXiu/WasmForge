//! Automated Xinchuang (domestic OS / CPU / GPU / air-gapped intranet) readiness auditor.
//! Evaluates a staged Wasm directory across 8 checks (0-100 score, A-D grade) with concrete
//! remediation commands for UOS, Kylin, openKylin, Deepin, openEuler, and HarmonyOS ArkWeb.

use crate::util::rel_url;
use serde::Serialize;
use std::fs;
use std::path::Path;
use walkdir::WalkDir;

#[derive(Debug, Clone, Serialize)]
pub struct XinchuangCheck {
    pub id: &'static str,
    pub title: &'static str,
    /// "pass", "warn", or "fail"
    pub status: &'static str,
    pub score: u32,
    pub max_score: u32,
    pub detail: String,
    pub remediation: Option<String>,
}

#[derive(Debug, Serialize)]
pub struct XinchuangReport {
    pub stage: String,
    pub score: u32,
    pub max_score: u32,
    pub grade: &'static str,
    pub air_gap_ready: bool,
    pub first_paint_wire_mib: f64,
    pub checks: Vec<XinchuangCheck>,
}

fn extract_meta(html: &str, name: &str) -> Option<String> {
    let lower = html.to_ascii_lowercase();
    let needle = format!("name=\"{}\"", name.to_ascii_lowercase());
    let needle_alt = format!("name={}", name.to_ascii_lowercase());
    let pos = lower.find(&needle).or_else(|| lower.find(&needle_alt))?;
    let tag_start = lower[..pos].rfind('<')?;
    let tag_end = lower[pos..].find('>')? + pos;
    let tag = &html[tag_start..=tag_end];
    let tag_lower = tag.to_ascii_lowercase();
    let cpos = tag_lower.find("content=")?;
    let rest = tag[cpos + 8..].trim_start();
    if let Some(stripped) = rest.strip_prefix('"') {
        let end = stripped.find('"')?;
        Some(stripped[..end].to_string())
    } else if let Some(stripped) = rest.strip_prefix('\'') {
        let end = stripped.find('\'')?;
        Some(stripped[..end].to_string())
    } else {
        let end = rest
            .find(|c: char| c.is_whitespace() || c == '>' || c == '/')
            .unwrap_or(rest.len());
        Some(rest[..end].to_string())
    }
}

fn is_safe_url(url: &str) -> bool {
    let u = url.to_ascii_lowercase();
    u.starts_with("http://localhost")
        || u.starts_with("https://localhost")
        || u.starts_with("http://127.0.0.1")
        || u.starts_with("https://127.0.0.1")
        || u.starts_with("http://[::1]")
        || u.starts_with("https://[::1]")
        || u.starts_with("http://0.0.0.0")
        || u.contains("www.w3.org/")
        || u.contains("schema.org/")
        || u.contains("example.com")
        || u.contains("example.org")
}

/// Scans an HTML document for runtime external URL references (script/link/img/iframe/css url).
fn find_external_html_refs(html: &str) -> Vec<String> {
    let mut hits = Vec::new();
    let bytes = html.as_bytes();
    let mut i = 0usize;
    while i < bytes.len() {
        // Skip HTML comments
        if html[i..].starts_with("<!--") {
            if let Some(end) = html[i + 4..].find("-->") {
                i += 4 + end + 3;
                continue;
            } else {
                break;
            }
        }
        let rest = &html[i..];
        let matched = if rest.starts_with("https://") || rest.starts_with("http://") {
            let end = rest
                .find(|c: char| {
                    c.is_whitespace()
                        || matches!(c, '"' | '\'' | ')' | '>' | '<' | ';' | ',' | '`' | '\\')
                })
                .unwrap_or(rest.len());
            let url = &rest[..end];
            if !is_safe_url(url) {
                // Only flag active runtime resource fetches (skip passive <a href=...> help links).
                let ctx_start = i.saturating_sub(48);
                let ctx = html[ctx_start..i].to_ascii_lowercase();
                let is_passive_anchor = ctx.rfind("<a ").is_some_and(|a_pos| {
                    ctx[a_pos..].contains("href=") && !ctx[a_pos..].contains('>')
                });
                if !is_passive_anchor
                    && (ctx.contains("src=")
                        || ctx.contains("href=")
                        || ctx.contains("url(")
                        || ctx.contains("fetch(")
                        || ctx.contains("import(")
                        || ctx.contains("content="))
                {
                    hits.push(url.to_string());
                }
            }
            end.max(1)
        } else {
            1
        };
        i += matched;
    }
    hits.sort();
    hits.dedup();
    hits
}

/// Audits external fetch/CDN URLs in top-level HTML/CSS files (excludes code comments inside JS).
fn scan_air_gap_external_urls(stage: &Path) -> Vec<String> {
    let mut all_hits = Vec::new();
    for entry in WalkDir::new(stage)
        .max_depth(3)
        .follow_links(false)
        .into_iter()
        .filter_map(|e| e.ok())
    {
        if !entry.file_type().is_file() {
            continue;
        }
        let path = entry.path();
        let Some(rel) = rel_url(stage, path) else {
            continue;
        };
        let lower = rel.to_ascii_lowercase();
        if !(lower.ends_with(".html") || lower.ends_with(".css")) {
            continue;
        }
        let meta = match fs::metadata(path) {
            Ok(m) if m.len() <= 2 * 1024 * 1024 => m,
            _ => continue,
        };
        let _ = meta;
        if let Ok(content) = fs::read_to_string(path) {
            for url in find_external_html_refs(&content) {
                all_hits.push(format!("{rel} -> {url}"));
            }
        }
    }
    all_hits.sort();
    all_hits.dedup();
    all_hits
}

fn compute_wire_and_brotli_stats(stage: &Path) -> (u64, usize, usize, u64) {
    let mut first_paint_wire = 0u64;
    let mut wasm_js_total = 0usize;
    let mut wasm_js_with_br = 0usize;
    let mut uncompressed_wasm_js_bytes = 0u64;

    for entry in WalkDir::new(stage)
        .follow_links(false)
        .into_iter()
        .filter_map(|e| e.ok())
    {
        if !entry.file_type().is_file() {
            continue;
        }
        let path = entry.path();
        let Some(rel) = rel_url(stage, path) else {
            continue;
        };
        let lower = rel.to_ascii_lowercase();
        if lower.ends_with(".br") || lower.ends_with(".tmp") || lower.ends_with(".lock") {
            continue;
        }
        let raw = fs::metadata(path).map(|m| m.len()).unwrap_or(0);
        let mut br_os = path.as_os_str().to_os_string();
        br_os.push(".br");
        let br_path = std::path::PathBuf::from(br_os);
        let has_br = br_path.is_file();
        let wire = fs::metadata(&br_path).map(|m| m.len()).unwrap_or(raw);

        let is_streamed_chunk = (lower.ends_with(".ucas") || lower.ends_with(".utoc") || lower.ends_with(".pak"))
            && !(lower.contains("pakchunk0") || lower.contains("global."));
        if !is_streamed_chunk {
            first_paint_wire += wire;
        }

        if (lower.ends_with(".wasm") || (lower.contains("/binaries/wasm/") && lower.ends_with(".js")))
            && raw >= 1024
        {
            wasm_js_total += 1;
            if has_br {
                wasm_js_with_br += 1;
            } else {
                uncompressed_wasm_js_bytes += raw;
            }
        }
    }

    (first_paint_wire, wasm_js_total, wasm_js_with_br, uncompressed_wasm_js_bytes)
}

pub fn audit_xinchuang(stage: &Path) -> Result<XinchuangReport, String> {
    if !stage.is_dir() {
        return Err(format!("stage directory does not exist: {}", stage.display()));
    }

    let html = fs::read_to_string(stage.join("index.html")).unwrap_or_default();
    let compat_js = fs::read_to_string(stage.join("wasm-compat.js")).unwrap_or_default();
    let profile_js = fs::read_to_string(stage.join("wasm-profile.js")).unwrap_or_default();
    let manifest_raw = fs::read_to_string(stage.join("wasm-manifest.json")).unwrap_or_default();
    let tiers_raw = fs::read_to_string(stage.join("wasm-tiers.json")).unwrap_or_default();
    let headers_raw = fs::read_to_string(stage.join("_headers")).unwrap_or_default();

    let mut checks = Vec::with_capacity(8);

    // 1. Air-gap external URL check (15 pts)
    let external_hits = scan_air_gap_external_urls(stage);
    let air_gap_ready = external_hits.is_empty();
    checks.push(if air_gap_ready {
        XinchuangCheck {
            id: "air_gap_clean",
            title: "Air-gapped intranet clean (no external HTTP/HTTPS assets)",
            status: "pass",
            score: 15,
            max_score: 15,
            detail: "No external CDN/font/script URLs detected in staged HTML/CSS.".to_string(),
            remediation: None,
        }
    } else {
        let preview = external_hits.iter().take(3).cloned().collect::<Vec<_>>().join("; ");
        XinchuangCheck {
            id: "air_gap_clean",
            title: "Air-gapped intranet clean (no external HTTP/HTTPS assets)",
            status: "fail",
            score: 0,
            max_score: 15,
            detail: format!("Found {} external reference(s): {preview}", external_hits.len()),
            remediation: Some("Vendor external fonts/scripts locally inside the stage directory for offline UOS/Kylin/intranet kiosks.".to_string()),
        }
    });

    // 2. Dual-arch wasm64 + wasm32 check (15 pts)
    let mem64_meta = extract_meta(&html, "ue-memory64")
        .unwrap_or_default()
        .to_ascii_lowercase();
    let manifest_has_dual = manifest_raw.contains("\"dualArch\"");
    checks.push(if mem64_meta == "dual" || manifest_has_dual {
        XinchuangCheck {
            id: "dual_arch",
            title: "Dual-architecture Wasm64 + lowered Wasm32",
            status: "pass",
            score: 15,
            max_score: 15,
            detail: "Stage includes dualArch (wasm64 + wasm32) for Memory64 desktops, LoongArch64 <M134, and HarmonyOS ArkWeb.".to_string(),
            remediation: None,
        }
    } else if mem64_meta == "lowered" {
        XinchuangCheck {
            id: "dual_arch",
            title: "Dual-architecture Wasm64 + lowered Wasm32",
            status: "warn",
            score: 10,
            max_score: 15,
            detail: "Stage ships lowered wasm32 only (works on HarmonyOS/LoongArch64, caps addressable heap at 4 GiB).".to_string(),
            remediation: Some("Build with `-WasmDualArch` to serve wasm64 to modern desktop browsers and wasm32 to legacy/ArkWeb kernels.".to_string()),
        }
    } else {
        XinchuangCheck {
            id: "dual_arch",
            title: "Dual-architecture Wasm64 + lowered Wasm32",
            status: "warn",
            score: 5,
            max_score: 15,
            detail: "Stage is wasm64-only; HarmonyOS ArkWeb / LoongArch64 Chromium <134 / 32-bit browsers cannot fall back to wasm32.".to_string(),
            remediation: Some("Rebuild with UBT/UAT `-WasmDualArch` (or `-WasmLowerMemory64` for HarmonyOS-only targets).".to_string()),
        }
    });

    // 3. Multi-tier shader check (10 pts)
    let has_es31 = tiers_raw.contains("\"ES3_1\"") || tiers_raw.is_empty();
    let has_deferred = tiers_raw.contains("\"ES3_1_DEFERRED\"") || tiers_raw.contains("\"deferred\": true");
    checks.push(if !tiers_raw.is_empty() && has_es31 && has_deferred {
        XinchuangCheck {
            id: "multi_tier_shaders",
            title: "Multi-tier shaders (ES3_1 forward + ES3_1_DEFERRED)",
            status: "pass",
            score: 10,
            max_score: 10,
            detail: "wasm-tiers.json provides both ES3_1 (Compatibility Mode fallback) and ES3_1_DEFERRED (domestic discrete GPU perf tier).".to_string(),
            remediation: None,
        }
    } else if has_es31 {
        XinchuangCheck {
            id: "multi_tier_shaders",
            title: "Multi-tier shaders (ES3_1 forward + ES3_1_DEFERRED)",
            status: "warn",
            score: 6,
            max_score: 10,
            detail: "Forward ES3_1 only (safe fallback works; domestic discrete GPUs miss Mobile Deferred performance tier).".to_string(),
            remediation: Some("Enable `bTargetMobileDeferredTier=true` in Project Settings > Platforms > Wasm and re-cook.".to_string()),
        }
    } else {
        XinchuangCheck {
            id: "multi_tier_shaders",
            title: "Multi-tier shaders (ES3_1 forward + ES3_1_DEFERRED)",
            status: "fail",
            score: 0,
            max_score: 10,
            detail: "wasm-tiers.json missing ES3_1 forward fallback tier required for Compatibility Mode.".to_string(),
            remediation: Some("Ensure ES3_1 forward shaders are cooked and listed in wasm-tiers.json.".to_string()),
        }
    });

    // 4. Multi-texture-set check (15 pts)
    let tex_sets = extract_meta(&html, "ue-texture-sets")
        .unwrap_or_default()
        .to_ascii_lowercase();
    let tex_formats = extract_meta(&html, "ue-texture-formats")
        .unwrap_or_default()
        .to_ascii_lowercase();
    let has_bc = tex_sets.contains("texture-compression-bc") || tex_formats.contains("texture-compression-bc");
    let has_astc = tex_sets.contains("texture-compression-astc") || tex_formats.contains("texture-compression-astc");
    let has_etc2 = tex_sets.contains("texture-compression-etc2") || tex_formats.contains("texture-compression-etc2");
    checks.push(if has_bc && (has_astc || has_etc2) {
        XinchuangCheck {
            id: "texture_sets",
            title: "Multi-texture-set compression (BC + ASTC/ETC2)",
            status: "pass",
            score: 15,
            max_score: 15,
            detail: format!(
                "Covers desktop BC plus {}{} for TBDR/mobile/HarmonyOS GPUs.",
                if has_astc { "ASTC" } else { "" },
                if has_astc && has_etc2 { "+ETC2" } else if has_etc2 { "ETC2" } else { "" }
            ),
            remediation: None,
        }
    } else if has_bc || has_astc || has_etc2 {
        XinchuangCheck {
            id: "texture_sets",
            title: "Multi-texture-set compression (BC + ASTC/ETC2)",
            status: "warn",
            score: 8,
            max_score: 15,
            detail: format!(
                "Single texture family staged ({}). TBDR/Maleoon/Fenghua or legacy GPUs benefit from dual BC+ASTC/ETC2 sets.",
                if has_bc { "BC" } else if has_astc { "ASTC" } else { "ETC2" }
            ),
            remediation: Some("Use UAT `-WasmAddTextureSet=astc` (and optionally `etc2`) so HarmonyOS/TBDR GPUs load native block formats.".to_string()),
        }
    } else {
        XinchuangCheck {
            id: "texture_sets",
            title: "Multi-texture-set compression (BC + ASTC/ETC2)",
            status: "fail",
            score: 0,
            max_score: 15,
            detail: "No BC/ASTC/ETC2 texture compression meta declared in index.html.".to_string(),
            remediation: Some("Check `ue-texture-formats` / `ue-texture-sets` meta tags in staged index.html.".to_string()),
        }
    });

    // 5. COOP/COEP isolation + SW + OPFS check (10 pts)
    let has_headers = headers_raw.to_ascii_lowercase().contains("cross-origin-opener-policy")
        && headers_raw.to_ascii_lowercase().contains("cross-origin-embedder-policy");
    let has_sw = stage.join("sw.js").is_file();
    let has_opfs_broker = stage.join("wasm-opfs-broker.js").is_file();
    let iso_score = (if has_headers { 5 } else { 0 })
        + (if has_sw { 3 } else { 0 })
        + (if has_opfs_broker { 2 } else { 0 });
    checks.push(XinchuangCheck {
        id: "isolation_and_opfs",
        title: "COOP/COEP isolation, Service Worker & OPFS broker",
        status: if iso_score >= 8 { "pass" } else if iso_score >= 5 { "warn" } else { "fail" },
        score: iso_score,
        max_score: 10,
        detail: format!(
            "_headers COOP/COEP={}, sw.js={}, wasm-opfs-broker.js={}",
            if has_headers { "yes" } else { "no" },
            if has_sw { "yes" } else { "no" },
            if has_opfs_broker { "yes" } else { "no" }
        ),
        remediation: if iso_score == 10 {
            None
        } else {
            Some("Include `_headers` with COOP/COEP, `sw.js`, and `wasm-opfs-broker.js` (or serve via `wasmforge-cli serve` / `package_xinchuang_kiosk.sh`).".to_string())
        },
    });

    // 6. Domestic runtime & CPU profile scripts check (10 pts)
    let has_domestic_gpu = compat_js.contains("detectDomesticGpu");
    let has_cpu_profile = profile_js.contains("recommendedWorkerThreads")
        && profile_js.contains("shouldUseMemoryLadder");
    let rt_score = (if has_domestic_gpu { 5 } else { 0 }) + (if has_cpu_profile { 5 } else { 0 });
    checks.push(XinchuangCheck {
        id: "domestic_runtime_config",
        title: "Domestic GPU & CPU/memory ladder template scripts",
        status: if rt_score == 10 { "pass" } else if rt_score >= 5 { "warn" } else { "fail" },
        score: rt_score,
        max_score: 10,
        detail: format!(
            "wasm-compat.js detectDomesticGpu={}, wasm-profile.js CPU/memory ladder={}",
            if has_domestic_gpu { "yes" } else { "no" },
            if has_cpu_profile { "yes" } else { "no" }
        ),
        remediation: if rt_score == 10 {
            None
        } else {
            Some("Re-stage with latest WasmForge `Build/Template/wasm-compat.js` and `wasm-profile.js`.".to_string())
        },
    });

    // 7. Brotli .br & LAN First-Paint wire size check (15 pts)
    let (first_paint_wire, wasm_js_total, wasm_js_with_br, uncompressed_bytes) =
        compute_wire_and_brotli_stats(stage);
    let first_paint_mib = (first_paint_wire as f64) / (1024.0 * 1024.0);
    let all_br = wasm_js_total > 0 && wasm_js_with_br == wasm_js_total;
    let br_score = if all_br && first_paint_mib <= 120.0 {
        15
    } else if all_br {
        10
    } else if wasm_js_with_br > 0 {
        6
    } else {
        0
    };
    checks.push(XinchuangCheck {
        id: "brotli_and_wire_size",
        title: "Brotli .br sidecars & First-Paint wire size (<=120 MiB target)",
        status: if br_score >= 15 { "pass" } else if br_score >= 6 { "warn" } else { "fail" },
        score: br_score,
        max_score: 15,
        detail: format!(
            "First-Paint wire={first_paint_mib:.1} MiB; Wasm/JS .br coverage={wasm_js_with_br}/{wasm_js_total} ({:.1} MiB uncompressed)",
            (uncompressed_bytes as f64) / (1024.0 * 1024.0)
        ),
        remediation: if br_score == 15 {
            None
        } else {
            Some("Run `wasmforge-cli compress --stage <dir> --quality 11` and apply `WasmStageAnalyzer.py --profile xinchuang-loongson`.".to_string())
        },
    });

    // 8. Legacy Chromium 124-132 & Compatibility Mode readiness (10 pts)
    let has_legacy_floor = compat_js.contains("MIN_CHROMIUM_DOMESTIC")
        && compat_js.contains("-WebGPUNoBgraVertexFormat");
    let has_compat_mode = compat_js.contains("featureLevel: 'compatibility'")
        && compat_js.contains("-WebGPUCompatibilityMode");
    let domestic_meta_off = extract_meta(&html, "ue-domestic-gpu")
        .map(|v| matches!(v.trim().to_ascii_lowercase().as_str(), "off" | "0" | "false"))
        .unwrap_or(false);
    let legacy_score = if has_legacy_floor && has_compat_mode && !domestic_meta_off {
        10
    } else if domestic_meta_off {
        2
    } else if has_legacy_floor || has_compat_mode {
        5
    } else {
        0
    };
    checks.push(XinchuangCheck {
        id: "legacy_chromium_compat",
        title: "Chromium 124-132 unlock & WebGPU Compatibility Mode",
        status: if legacy_score == 10 { "pass" } else if legacy_score >= 5 { "warn" } else { "fail" },
        score: legacy_score,
        max_score: 10,
        detail: format!(
            "MIN_CHROMIUM_DOMESTIC+unorm8x4={}, CompatibilityMode={}, ue-domestic-gpu disabled={}",
            if has_legacy_floor { "yes" } else { "no" },
            if has_compat_mode { "yes" } else { "no" },
            if domestic_meta_off { "YES" } else { "no" }
        ),
        remediation: if legacy_score == 10 {
            None
        } else if domestic_meta_off {
            Some("Remove `content=\"off\"` from `<meta name=\"ue-domestic-gpu\">` in index.html so domestic profiles stay enabled.".to_string())
        } else {
            Some("Update staged `wasm-compat.js` to the latest WasmForge template with Chromium 124-132 and Compatibility Mode fallback.".to_string())
        },
    });

    let score: u32 = checks.iter().map(|c| c.score).sum();
    let max_score: u32 = checks.iter().map(|c| c.max_score).sum();
    let grade = if score >= 90 {
        "A"
    } else if score >= 75 {
        "B"
    } else if score >= 55 {
        "C"
    } else {
        "D"
    };

    // Optional advisory check 9: inspect real .wasm binary when present in stage (does not skew 0-100 baseline score).
    let mut found_wasm: Option<std::path::PathBuf> = None;
    for entry in WalkDir::new(stage)
        .max_depth(4)
        .follow_links(false)
        .into_iter()
        .filter_map(|e| e.ok())
    {
        if entry.file_type().is_file() {
            let name = entry.file_name().to_string_lossy();
            if name.ends_with(".wasm") && !name.contains("wasmforge") {
                found_wasm = Some(entry.path().to_path_buf());
                break;
            }
        }
    }
    if let Some(wasm_path) = found_wasm {
        match crate::wasm_inspect::inspect_wasm_file(&wasm_path) {
            Ok(info) => {
                let has_relaxed = info.relaxed_simd == Some(true);
                let status = if has_relaxed { "warn" } else { "pass" };
                let remediation = if has_relaxed {
                    Some("Disable `-WasmRelaxedSimd` for older domestic Chromium/LoongArch64/ArkWeb kernels.".to_string())
                } else if info.memory64 && !manifest_has_dual && mem64_meta != "dual" {
                    Some("Binary uses Memory64 without dualArch; pass `-WasmDualArch` for HarmonyOS ArkWeb & LoongArch64 <M134.".to_string())
                } else {
                    None
                };
                checks.push(XinchuangCheck {
                    id: "wasm_binary_caps",
                    title: "Binary capability inspection (.wasm header & target_features)",
                    status: if remediation.is_some() { "warn" } else { status },
                    score: 0,
                    max_score: 0,
                    detail: format!(
                        "{}: {}, shared={}, init={:.0} MiB, max={} MiB, simd128={:?}, relaxed_simd={:?}",
                        wasm_path.file_name().unwrap_or_default().to_string_lossy(),
                        if info.memory64 { "memory64" } else { "wasm32" },
                        info.shared_memory,
                        info.initial_mib,
                        info.maximum_mib.map(|v| format!("{v:.0}")).unwrap_or_else(|| "inf".to_string()),
                        info.simd128,
                        info.relaxed_simd
                    ),
                    remediation,
                });
            }
            Err(err) => {
                checks.push(XinchuangCheck {
                    id: "wasm_binary_caps",
                    title: "Binary capability inspection (.wasm header & opcode scan)",
                    status: "warn",
                    score: 0,
                    max_score: 0,
                    detail: format!("Skipped invalid/synthetic wasm file ({err})."),
                    remediation: None,
                });
            }
        }
    }

    Ok(XinchuangReport {
        stage: stage.display().to_string(),
        score,
        max_score,
        grade,
        air_gap_ready,
        first_paint_wire_mib: (first_paint_mib * 10.0).round() / 10.0,
        checks,
    })
}

pub fn print_report(report: &XinchuangReport) {
    println!(
        "WasmForge Xinchuang Readiness Audit: {} — Score {}/{} (Grade {}) | Air-Gap: {} | First-Paint: {:.1} MiB",
        report.stage,
        report.score,
        report.max_score,
        report.grade,
        if report.air_gap_ready { "READY" } else { "BLOCKED" },
        report.first_paint_wire_mib
    );
    for c in &report.checks {
        println!(
            "  [{:>4}] {:>2}/{:<2} {} — {}",
            c.status.to_ascii_uppercase(),
            c.score,
            c.max_score,
            c.title,
            c.detail
        );
        if let Some(ref rem) = c.remediation {
            println!("         fix: {rem}");
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::{SystemTime, UNIX_EPOCH};

    fn make_temp_dir(prefix: &str) -> std::path::PathBuf {
        let nanos = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!("{prefix}_{}_{nanos}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    fn write_file(root: &Path, rel: &str, content: &[u8]) {
        let p = root.join(rel);
        if let Some(parent) = p.parent() {
            fs::create_dir_all(parent).unwrap();
        }
        fs::write(p, content).unwrap();
    }

    fn populate_full_stage(dir: &Path) {
        write_file(
            dir,
            "index.html",
            br#"<!doctype html><html><head>
<meta name="ue-memory64" content="dual">
<meta name="ue-texture-sets" content="bc=texture-compression-bc;astc=texture-compression-astc;etc2=texture-compression-etc2">
</head><body><script src="wasm-compat.js"></script></body></html>"#,
        );
        write_file(
            dir,
            "wasm-compat.js",
            b"const MIN_CHROMIUM_DOMESTIC = 124; function detectDomesticGpu(){} '-WebGPUNoBgraVertexFormat'; { featureLevel: 'compatibility' }; '-WebGPUCompatibilityMode';",
        );
        write_file(
            dir,
            "wasm-profile.js",
            b"const recommendedWorkerThreads = 2; profile.shouldUseMemoryLadder = () => true;",
        );
        write_file(dir, "wasm-manifest.json", br#"{"dualArch":{"wasm64":{},"wasm32":{}}}"#);
        write_file(dir, "wasm-tiers.json", br#"{"shaderPlatforms":["ES3_1","ES3_1_DEFERRED"],"deferred":true}"#);
        write_file(
            dir,
            "_headers",
            b"/*\n  Cross-Origin-Opener-Policy: same-origin\n  Cross-Origin-Embedder-Policy: require-corp\n",
        );
        write_file(dir, "sw.js", b"// sw");
        write_file(dir, "wasm-opfs-broker.js", b"// opfs");
        let wasm = vec![0u8; 4096];
        let br = vec![0u8; 1024];
        write_file(dir, "Game/Binaries/Wasm/Game.wasm", &wasm);
        write_file(dir, "Game/Binaries/Wasm/Game.wasm.br", &br);
        write_file(dir, "Game/Binaries/Wasm/Game.js", &wasm);
        write_file(dir, "Game/Binaries/Wasm/Game.js.br", &br);
    }

    #[test]
    fn full_ready_stage_gets_grade_a() {
        let dir = make_temp_dir("wf_xc_full");
        populate_full_stage(&dir);
        let report = audit_xinchuang(&dir).unwrap();
        assert_eq!(report.score, 100);
        assert_eq!(report.grade, "A");
        assert!(report.air_gap_ready);
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn external_cdn_url_flagged() {
        let dir = make_temp_dir("wf_xc_cdn");
        populate_full_stage(&dir);
        write_file(
            &dir,
            "index.html",
            br#"<!doctype html><html><head>
<link rel="stylesheet" href="https://fonts.example-cdn.invalid/css2?family=Inter">
<meta name="ue-memory64" content="dual">
<meta name="ue-texture-sets" content="bc=texture-compression-bc;astc=texture-compression-astc">
</head><body><a href="https://www.google.com/chrome/">Chrome</a><!-- https://ignored-comment.invalid/foo --></body></html>"#,
        );
        let report = audit_xinchuang(&dir).unwrap();
        assert!(!report.air_gap_ready);
        let check = report.checks.iter().find(|c| c.id == "air_gap_clean").unwrap();
        assert_eq!(check.status, "fail");
        assert!(check.detail.contains("fonts.example-cdn.invalid"));
        assert!(!check.detail.contains("google.com/chrome"));
        assert!(!check.detail.contains("ignored-comment.invalid"));
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn minimal_bc_only_stage_gives_lower_grade_with_remediations() {
        let dir = make_temp_dir("wf_xc_min");
        write_file(
            &dir,
            "index.html",
            br#"<!doctype html><html><head><meta name="ue-texture-formats" content="texture-compression-bc"></head></html>"#,
        );
        write_file(&dir, "Game/Binaries/Wasm/Game.wasm", &vec![0u8; 2048]);
        let report = audit_xinchuang(&dir).unwrap();
        assert!(report.score < 55, "expected score < 55, got {}", report.score);
        assert_eq!(report.grade, "D");
        assert!(report.checks.iter().any(|c| c.remediation.is_some()));
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn domestic_gpu_off_meta_is_flagged() {
        let dir = make_temp_dir("wf_xc_off");
        populate_full_stage(&dir);
        write_file(
            &dir,
            "index.html",
            br#"<!doctype html><html><head>
<meta name="ue-memory64" content="dual">
<meta name="ue-domestic-gpu" content="off">
<meta name="ue-texture-sets" content="bc=texture-compression-bc;astc=texture-compression-astc">
</head></html>"#,
        );
        let report = audit_xinchuang(&dir).unwrap();
        let check = report.checks.iter().find(|c| c.id == "legacy_chromium_compat").unwrap();
        assert_eq!(check.status, "fail");
        assert_eq!(check.score, 2);
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn missing_stage_dir_errors() {
        let bogus = std::env::temp_dir().join("wf_xc_definitely_missing_987654321");
        assert!(audit_xinchuang(&bogus).is_err());
    }
}
