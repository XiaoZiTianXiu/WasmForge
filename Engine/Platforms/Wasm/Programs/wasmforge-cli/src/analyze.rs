//! Staged WebAssembly package size analyzer & prioritized lightweighting recommender
//! (Rust counterpart of `WasmStageAnalyzer.py`).

use crate::util::rel_url;
use serde::Serialize;
use std::collections::BTreeMap;
use std::fs;
use std::path::Path;
use walkdir::WalkDir;

#[derive(Debug, Default, Serialize)]
pub struct CategoryStats {
    pub files: usize,
    pub raw_bytes: u64,
    pub wire_bytes: u64,
}

#[derive(Debug, Serialize)]
pub struct Recommendation {
    pub tier: &'static str,
    pub title: String,
    pub est_saving_mib: f64,
    pub detail: String,
}

#[derive(Debug, Serialize)]
pub struct StageAnalysis {
    pub stage: String,
    pub total_raw_bytes: u64,
    pub total_wire_bytes: u64,
    pub first_paint_wire_bytes: u64,
    pub transfer_sec_20mbps: f64,
    pub transfer_sec_100mbps: f64,
    pub categories: BTreeMap<String, CategoryStats>,
    pub recommendations: Vec<Recommendation>,
}

fn classify(rel: &str) -> &'static str {
    let lower = rel.to_ascii_lowercase();
    if lower.contains("/binaries/wasm/") && (lower.ends_with(".wasm") || lower.ends_with(".js")) {
        return "wasm_binary";
    }
    if lower.contains("/content/tierpaks/")
        || lower.contains("shaderarchive-")
        || lower.contains("globalshadercache-")
    {
        return "tier_shaders";
    }
    if lower.ends_with(".ucas") || lower.ends_with(".utoc") || lower.ends_with(".pak") {
        // pakchunk0 / global containers are boot; pakchunk1+ / optional are streamed
        if lower.contains("pakchunk0") || lower.contains("global.") {
            return "boot_containers";
        }
        return "streamed_chunks";
    }
    "page_and_other"
}

pub fn analyze_stage(stage: &Path) -> Result<StageAnalysis, String> {
    if !stage.is_dir() {
        return Err(format!("stage directory does not exist: {}", stage.display()));
    }

    let mut categories: BTreeMap<String, CategoryStats> = BTreeMap::new();
    for k in [
        "wasm_binary",
        "boot_containers",
        "streamed_chunks",
        "tier_shaders",
        "page_and_other",
    ] {
        categories.insert(k.to_string(), CategoryStats::default());
    }

    let mut total_raw = 0u64;
    let mut total_wire = 0u64;
    let mut first_paint_wire = 0u64;
    let mut uncompressed_wasm_bytes = 0u64;
    let mut raw_wasm_only = 0u64;
    let mut container_bytes = 0u64;

    for entry in WalkDir::new(stage).follow_links(false).into_iter().filter_map(|e| e.ok()) {
        if !entry.file_type().is_file() {
            continue;
        }
        let path = entry.path();
        let Some(rel) = rel_url(stage, path) else {
            continue;
        };
        if rel.ends_with(".br") || rel.ends_with(".tmp") || rel.ends_with(".lock") {
            continue;
        }
        let raw = fs::metadata(path).map(|m| m.len()).unwrap_or(0);
        let mut br_os = path.as_os_str().to_os_string();
        br_os.push(".br");
        let br_path = std::path::PathBuf::from(br_os);
        let wire = fs::metadata(&br_path).map(|m| m.len()).unwrap_or(raw);

        let cat = classify(&rel);
        let stats = categories.entry(cat.to_string()).or_default();
        stats.files += 1;
        stats.raw_bytes += raw;
        stats.wire_bytes += wire;

        total_raw += raw;
        total_wire += wire;
        if cat != "streamed_chunks" {
            first_paint_wire += wire;
        }
        if cat == "wasm_binary" {
            if !br_path.is_file() {
                uncompressed_wasm_bytes += raw;
            }
            if rel.to_ascii_lowercase().ends_with(".wasm") {
                raw_wasm_only += raw;
            }
        }
        if cat == "boot_containers" || cat == "streamed_chunks" {
            container_bytes += raw;
        }
    }

    let mib = |b: u64| (b as f64) / (1024.0 * 1024.0);
    let mut recommendations = Vec::new();

    if uncompressed_wasm_bytes > 10 * 1024 * 1024 {
        recommendations.push(Recommendation {
            tier: "ZERO-LOSS",
            title: "Pre-compress .wasm/.js with Brotli quality 11 (parallel `wasmforge-cli compress`)".to_string(),
            est_saving_mib: (mib(uncompressed_wasm_bytes) * 0.68 * 10.0).round() / 10.0,
            detail: format!(
                "{:.1} MiB of Wasm/JS binaries have no .br sidecar. Run `wasmforge-cli compress --stage <dir> --quality 11`.",
                mib(uncompressed_wasm_bytes)
            ),
        });
    }
    if raw_wasm_only > 120 * 1024 * 1024 {
        recommendations.push(Recommendation {
            tier: "ZERO-LOSS",
            title: "Enable InstantPlayPreset (Shipping + ThinLTO + -WasmSizeOpt)".to_string(),
            est_saving_mib: (mib(raw_wasm_only) * 0.35 * 10.0).round() / 10.0,
            detail: format!(
                "Raw .wasm binary is {:.1} MiB. Select InstantPlayBalanced/InstantPlayLossless in Project Settings -> Wasm -> WasmForge.",
                mib(raw_wasm_only)
            ),
        });
    }
    if container_bytes > 80 * 1024 * 1024 {
        recommendations.push(Recommendation {
            tier: "ZERO-LOSS",
            title: "Upgrade IoStore compression to Oodle Leviathan Optimal2".to_string(),
            est_saving_mib: (mib(container_bytes) * 0.14 * 10.0).round() / 10.0,
            detail: "Set PackageCompressionMethod=Leviathan and -compressionlevel=Optimal2 in DefaultGame.ini for 10-18% smaller bit-exact containers.".to_string(),
        });
        recommendations.push(Recommendation {
            tier: "NEAR-LOSSLESS",
            title: "Apply perceptual MaxLODSize caps in WasmDeviceProfiles.ini".to_string(),
            est_saving_mib: (mib(container_bytes) * 0.45 * 10.0).round() / 10.0,
            detail: "Keep Hero/UI/Sky at 2048, cap World Albedo/Normal at 1024-2048 and Roughness/Metallic/AO masks at 512-1024.".to_string(),
        });
    }

    let transfer_sec_20mbps = ((first_paint_wire as f64) * 8.0) / 20_000_000.0;
    let transfer_sec_100mbps = ((first_paint_wire as f64) * 8.0) / 100_000_000.0;

    Ok(StageAnalysis {
        stage: stage.display().to_string(),
        total_raw_bytes: total_raw,
        total_wire_bytes: total_wire,
        first_paint_wire_bytes: first_paint_wire,
        transfer_sec_20mbps,
        transfer_sec_100mbps,
        categories,
        recommendations,
    })
}

pub fn print_analysis(a: &StageAnalysis) {
    let mib = |b: u64| (b as f64) / (1024.0 * 1024.0);
    println!("WasmForge Stage Size Analysis: {}", a.stage);
    println!(
        "  Total Raw: {:.2} MiB | Total Wire (.br): {:.2} MiB | First-Paint Wire: {:.2} MiB",
        mib(a.total_raw_bytes),
        mib(a.total_wire_bytes),
        mib(a.first_paint_wire_bytes)
    );
    println!(
        "  Estimated First-Paint Transfer: {:.1}s @ 20 Mbps | {:.1}s @ 100 Mbps",
        a.transfer_sec_20mbps, a.transfer_sec_100mbps
    );
    println!("Breakdown by Category:");
    for (name, st) in &a.categories {
        println!(
            "  - {:<16} files={:<4} raw={:7.2} MiB  wire={:7.2} MiB",
            name,
            st.files,
            mib(st.raw_bytes),
            mib(st.wire_bytes)
        );
    }
    if !a.recommendations.is_empty() {
        println!("Prioritized Lightweighting Recommendations:");
        for rec in &a.recommendations {
            println!(
                "  [{}] {} (~{:.1} MiB est. saving)",
                rec.tier, rec.title, rec.est_saving_mib
            );
            println!("      {}", rec.detail);
        }
    }
}
