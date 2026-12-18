//! Multi-core parallel Brotli compressor for staged UE 5.9 Wasm folders.
//! Produces `<file>.br` sidecars using `rayon` across all CPU cores, matching UAT's
//! Brotli quality/window rules and dropping sidecars that do not shrink sufficiently.

use crate::util::{atomic_write, format_uat_json_array, rel_url};
use brotli::enc::BrotliEncoderParams;
use rayon::prelude::*;
use serde::Serialize;
use std::collections::HashMap;
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::{Instant, SystemTime};
use walkdir::WalkDir;

#[derive(Debug, Clone)]
pub struct CompressOptions {
    pub quality: u32,
    pub lgwin: u32,
    pub min_savings_ratio: f64,
    pub force: bool,
    pub threads: usize,
    pub refresh_cache_list: bool,
    /// When true, matches UAT's WriteBrotliSiblings rules: skips .ucas/.ucas.body/.ucas.tail,
    /// Manifest_*, .symbols, files < 1024 bytes, and deletes stale .br on skipped containers.
    pub skip_containers: bool,
    /// Additional stage-relative forward-slash paths to exclude (e.g., pieced containers).
    pub exclude: Vec<String>,
}

impl Default for CompressOptions {
    fn default() -> Self {
        Self {
            quality: 11,
            lgwin: 24,
            min_savings_ratio: 0.05,
            force: false,
            threads: 0,
            refresh_cache_list: true,
            skip_containers: false,
            exclude: Vec::new(),
        }
    }
}

#[derive(Debug, Serialize)]
pub struct CompressReport {
    pub files_scanned: usize,
    pub files_compressed: usize,
    pub files_skipped_fresh: usize,
    pub files_dropped_incompressible: usize,
    pub raw_bytes: u64,
    pub br_bytes: u64,
    pub elapsed_ms: u64,
}

/// Compresses an in-memory byte slice with Brotli at the requested quality and window bits.
pub fn brotli_compress_bytes(input: &[u8], quality: u32, lgwin: u32) -> Result<Vec<u8>, String> {
    let mut params = BrotliEncoderParams::default();
    params.quality = quality.clamp(1, 11) as i32;
    params.lgwin = lgwin.clamp(10, 24) as i32;
    params.size_hint = input.len();
    let mut out = Vec::with_capacity(input.len() / 2 + 64);
    {
        let mut writer = brotli::CompressorWriter::with_params(&mut out, 64 * 1024, &params);
        writer
            .write_all(input)
            .map_err(|e| format!("brotli write failed: {e}"))?;
        writer
            .flush()
            .map_err(|e| format!("brotli flush failed: {e}"))?;
    }
    Ok(out)
}

/// Decodes Brotli bytes (used in tests and verification).
#[cfg(test)]
pub fn brotli_decompress_bytes(input: &[u8]) -> Result<Vec<u8>, String> {
    use std::io::Read;
    let mut out = Vec::new();
    let mut reader = brotli::Decompressor::new(input, 64 * 1024);
    reader
        .read_to_end(&mut out)
        .map_err(|e| format!("brotli decompress failed: {e}"))?;
    Ok(out)
}

fn should_compress_file(stage: &Path, path: &Path, opts: &CompressOptions) -> bool {
    let name = match path.file_name().and_then(|s| s.to_str()) {
        Some(n) => n,
        None => return false,
    };
    if name.starts_with('.') {
        return false;
    }
    let lower = name.to_ascii_lowercase();
    // Never create .br for wasm-cache.json (always served fresh), existing .br, temp files, or already-compressed media
    if lower == "wasm-cache.json"
        || lower.ends_with(".br")
        || lower.ends_with(".tmp")
        || lower.ends_with(".lock")
        || lower.ends_with(".symbols")
        || lower.ends_with(".png")
        || lower.ends_with(".jpg")
        || lower.ends_with(".jpeg")
        || lower.ends_with(".webp")
        || lower.ends_with(".gif")
        || lower.ends_with(".woff2")
        || lower.ends_with(".mp4")
        || lower.ends_with(".webm")
        || lower.ends_with(".zip")
        || lower.ends_with(".gz")
    {
        return false;
    }
    let rel = rel_url(stage, path).unwrap_or_default();
    if rel.eq_ignore_ascii_case("wasm-cache.json") {
        return false;
    }
    if opts.skip_containers {
        let is_container = lower.ends_with(".ucas")
            || lower.ends_with(".ucas.body")
            || lower.ends_with(".ucas.tail");
        let is_excluded = opts.exclude.iter().any(|e| e == &rel);
        if is_container || is_excluded || rel.starts_with("Manifest_") {
            let stale_br = br_path_for(path);
            if stale_br.exists() {
                let _ = fs::remove_file(&stale_br);
            }
            return false;
        }
    }
    let min_bytes = if opts.skip_containers { 1024 } else { 256 };
    let Ok(meta) = fs::metadata(path) else {
        return false;
    };
    if !meta.is_file() {
        return false;
    }
    if meta.len() < min_bytes {
        let stale_br = br_path_for(path);
        if stale_br.exists() {
            let _ = fs::remove_file(&stale_br);
        }
        return false;
    }
    true
}

fn br_path_for(path: &Path) -> PathBuf {
    let mut os = path.as_os_str().to_os_string();
    os.push(".br");
    PathBuf::from(os)
}

fn is_fresh(src: &Path, dst: &Path) -> bool {
    let (Ok(sm), Ok(dm)) = (fs::metadata(src), fs::metadata(dst)) else {
        return false;
    };
    let (Ok(st), Ok(dt)) = (sm.modified(), dm.modified()) else {
        return false;
    };
    dt >= st && dm.len() < sm.len()
}

/// Runs multi-core parallel Brotli compression over `stage`.
pub fn compress_stage(stage: &Path, opts: &CompressOptions) -> Result<CompressReport, String> {
    if !stage.is_dir() {
        return Err(format!("stage directory does not exist: {}", stage.display()));
    }
    let t0 = Instant::now();

    let candidates: Vec<PathBuf> = WalkDir::new(stage)
        .follow_links(false)
        .into_iter()
        .filter_map(|e| e.ok())
        .filter(|e| e.file_type().is_file())
        .map(|e| e.into_path())
        .filter(|p| should_compress_file(stage, p, opts))
        .collect();

    // Sort largest files first so rayon schedules long-running .wasm/.ucas tasks immediately (better CPU utilization)
    let mut sized: Vec<(u64, PathBuf)> = candidates
        .into_iter()
        .filter_map(|p| fs::metadata(&p).ok().map(|m| (m.len(), p)))
        .collect();
    sized.sort_by(|a, b| b.0.cmp(&a.0));

    enum Outcome {
        Compressed { url: String, raw: u64, br: u64 },
        SkippedFresh { url: String, raw: u64, br: u64 },
        DroppedIncompressible { url: String, raw: u64 },
    }

    let work = || -> Result<Vec<Outcome>, String> {
        sized
            .par_iter()
            .map(|(raw_len, path)| {
                let url = rel_url(stage, path).unwrap_or_default();
                let br_path = br_path_for(path);
                if !opts.force && is_fresh(path, &br_path) {
                    let br_len = fs::metadata(&br_path).map(|m| m.len()).unwrap_or(0);
                    return Ok(Outcome::SkippedFresh {
                        url,
                        raw: *raw_len,
                        br: br_len,
                    });
                }
                let raw = fs::read(path)
                    .map_err(|e| format!("failed to read {}: {e}", path.display()))?;
                let compressed = brotli_compress_bytes(&raw, opts.quality, opts.lgwin)?;
                let max_kept = ((raw.len() as f64) * (1.0 - opts.min_savings_ratio)) as usize;
                if compressed.len() < raw.len() && compressed.len() <= max_kept {
                    atomic_write(&br_path, &compressed)
                        .map_err(|e| format!("failed to write {}: {e}", br_path.display()))?;
                    Ok(Outcome::Compressed {
                        url,
                        raw: raw.len() as u64,
                        br: compressed.len() as u64,
                    })
                } else {
                    if br_path.exists() {
                        let _ = fs::remove_file(&br_path);
                    }
                    Ok(Outcome::DroppedIncompressible {
                        url,
                        raw: raw.len() as u64,
                    })
                }
            })
            .collect()
    };

    let outcomes = if opts.threads > 0 {
        let pool = rayon::ThreadPoolBuilder::new()
            .num_threads(opts.threads)
            .build()
            .map_err(|e| format!("failed to build rayon thread pool: {e}"))?;
        pool.install(work)?
    } else {
        work()?
    };

    let mut report = CompressReport {
        files_scanned: outcomes.len(),
        files_compressed: 0,
        files_skipped_fresh: 0,
        files_dropped_incompressible: 0,
        raw_bytes: 0,
        br_bytes: 0,
        elapsed_ms: 0,
    };

    let mut br_sizes: HashMap<String, u64> = HashMap::new();
    for o in outcomes {
        match o {
            Outcome::Compressed { url, raw, br } => {
                report.files_compressed += 1;
                report.raw_bytes += raw;
                report.br_bytes += br;
                br_sizes.insert(url, br);
            }
            Outcome::SkippedFresh { url, raw, br } => {
                report.files_skipped_fresh += 1;
                report.raw_bytes += raw;
                report.br_bytes += br;
                br_sizes.insert(url, br);
            }
            Outcome::DroppedIncompressible { url, raw } => {
                report.files_dropped_incompressible += 1;
                report.raw_bytes += raw;
                report.br_bytes += raw;
                br_sizes.insert(url, 0);
            }
        }
    }

    if opts.refresh_cache_list {
        refresh_wasm_cache_br_sizes(stage, &br_sizes)?;
    }

    report.elapsed_ms = t0.elapsed().as_millis() as u64;
    Ok(report)
}

fn refresh_wasm_cache_br_sizes(stage: &Path, br_sizes: &HashMap<String, u64>) -> Result<(), String> {
    let cache_path = stage.join("wasm-cache.json");
    if !cache_path.is_file() {
        return Ok(());
    }
    let text = fs::read_to_string(&cache_path)
        .map_err(|e| format!("failed to read wasm-cache.json: {e}"))?;
    let mut val: serde_json::Value = serde_json::from_str(&text)
        .map_err(|e| format!("invalid wasm-cache.json: {e}"))?;
    let Some(arr) = val.as_array_mut() else {
        return Ok(());
    };
    let mut changed = false;
    for entry in arr.iter_mut() {
        let Some(obj) = entry.as_object_mut() else {
            continue;
        };
        let Some(url) = obj.get("url").and_then(|v| v.as_str()).map(str::to_string) else {
            continue;
        };
        let br_size = if let Some(&known) = br_sizes.get(&url) {
            known
        } else {
            let p = stage.join(&url);
            let br_p = br_path_for(&p);
            if br_p.is_file() {
                // Ensure .br isn't stale
                let valid = match (fs::metadata(&p), fs::metadata(&br_p)) {
                    (Ok(sm), Ok(bm)) => {
                        let sm_t = sm.modified().unwrap_or(SystemTime::UNIX_EPOCH);
                        let bm_t = bm.modified().unwrap_or(SystemTime::UNIX_EPOCH);
                        bm_t >= sm_t && bm.len() < sm.len()
                    }
                    _ => false,
                };
                if valid {
                    fs::metadata(&br_p).map(|m| m.len()).unwrap_or(0)
                } else {
                    0
                }
            } else {
                0
            }
        };
        let prev = obj.get("br").and_then(|v| v.as_u64()).unwrap_or(0);
        if prev != br_size {
            obj.insert("br".to_string(), serde_json::Value::from(br_size));
            changed = true;
        }
    }
    if changed {
        let formatted = format_uat_json_array(arr)
            .map_err(|e| format!("failed to serialize wasm-cache.json: {e}"))?;
        atomic_write(&cache_path, formatted.as_bytes())
            .map_err(|e| format!("failed to update wasm-cache.json: {e}"))?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parallel_brotli_roundtrip_and_cache_update() {
        let dir = std::env::temp_dir().join(format!("wasmforge_compress_test_{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(dir.join("Game/Binaries/Wasm")).unwrap();

        let wasm_file = dir.join("Game/Binaries/Wasm/Game.wasm");
        let payload = b"UnrealEngine WasmForge repetitive test payload 0123456789 ".repeat(400);
        fs::write(&wasm_file, &payload).unwrap();

        let cache = serde_json::json!([
            { "url": "Game/Binaries/Wasm/Game.wasm", "size": payload.len(), "sha1": crate::util::sha1_hex(&payload), "br": 0 }
        ]);
        fs::write(dir.join("wasm-cache.json"), format_uat_json_array(cache.as_array().unwrap()).unwrap()).unwrap();

        let opts = CompressOptions {
            quality: 5,
            ..Default::default()
        };
        let report = compress_stage(&dir, &opts).unwrap();
        assert_eq!(report.files_compressed, 1);
        assert!(report.br_bytes < report.raw_bytes / 10);

        let br_bytes = fs::read(dir.join("Game/Binaries/Wasm/Game.wasm.br")).unwrap();
        assert_eq!(brotli_decompress_bytes(&br_bytes).unwrap(), payload);

        let updated: serde_json::Value =
            serde_json::from_str(&fs::read_to_string(dir.join("wasm-cache.json")).unwrap()).unwrap();
        assert_eq!(updated[0]["br"].as_u64().unwrap(), br_bytes.len() as u64);

        let _ = fs::remove_dir_all(&dir);
    }
}
