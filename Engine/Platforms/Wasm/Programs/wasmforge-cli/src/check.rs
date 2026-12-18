//! High-speed parallel stage integrity verifier (Rust counterpart of `check_stage.py`).
//! Validates required page files, index.html tokens, manifest/cache SHA-1 + size matching,
//! `.br` sidecar consistency, and unlisted stray files across all CPU cores.

use crate::util::{file_size_and_sha1, rel_url};
use rayon::prelude::*;
use serde::Serialize;
use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};
use std::time::Instant;
use walkdir::WalkDir;

const REQUIRED_PAGE_FILES: &[&str] = &[
    "index.html",
    "sw.js",
    "wasm-loader.js",
    "wasm-play.js",
    "wasm-compat.js",
    "wasm-harness.js",
    "wasm-prewarm.js",
    "wasm-manifest.json",
    "wasm-cache.json",
];

#[derive(Debug, Serialize)]
pub struct CheckItem {
    pub pass: bool,
    pub message: String,
}

#[derive(Debug, Serialize)]
pub struct CheckReport {
    pub stage: String,
    pub passed: bool,
    pub elapsed_ms: u64,
    pub checks: Vec<CheckItem>,
}

pub fn check_stage(stage: &Path) -> Result<CheckReport, String> {
    if !stage.is_dir() {
        return Err(format!("stage directory does not exist: {}", stage.display()));
    }
    let t0 = Instant::now();
    let mut checks = Vec::new();
    let mut add = |pass: bool, msg: String| {
        checks.push(CheckItem { pass, message: msg });
    };

    // 1. Required page files
    for &name in REQUIRED_PAGE_FILES {
        let exists = stage.join(name).is_file();
        add(exists, format!("{name} is staged"));
    }

    // 2. index.html token & project binary check
    let index_path = stage.join("index.html");
    let html = fs::read_to_string(&index_path).unwrap_or_default();
    let leftover_tokens: Vec<&str> = ["%UE_PROJECT%", "%UE_GAME%", "%UE_TITLE%"]
        .into_iter()
        .filter(|tok| html.contains(tok))
        .collect();
    add(
        leftover_tokens.is_empty(),
        if leftover_tokens.is_empty() {
            "index.html has no %UE_ token left".to_string()
        } else {
            format!("index.html still has tokens: {}", leftover_tokens.join(", "))
        },
    );

    if let Some(project) = extract_meta_content(&html, "ue-project") {
        let bin_dir = stage.join(&project).join("Binaries").join("Wasm");
        let entries: Vec<String> = fs::read_dir(&bin_dir)
            .ok()
            .into_iter()
            .flatten()
            .filter_map(|e| e.ok())
            .map(|e| e.file_name().to_string_lossy().into_owned())
            .collect();
        let has_js = entries.iter().any(|f| f.ends_with(".js"));
        let has_wasm = entries.iter().any(|f| f.ends_with(".wasm"));
        add(
            has_js && has_wasm,
            format!(
                "ue-project \"{project}\" has .js and .wasm in {project}/Binaries/Wasm ({} files)",
                entries.len()
            ),
        );
    }

    // 3. Parse wasm-manifest.json and wasm-cache.json and verify all listed files in parallel
    let mut known_urls: HashSet<String> = HashSet::new();
    for list_name in ["wasm-manifest.json", "wasm-cache.json"] {
        let list_path = stage.join(list_name);
        let Ok(raw) = fs::read_to_string(&list_path) else {
            add(false, format!("{list_name}: missing or unreadable"));
            continue;
        };
        let parsed: serde_json::Value = match serde_json::from_str(&raw) {
            Ok(v) => v,
            Err(e) => {
                add(false, format!("{list_name}: invalid JSON ({e})"));
                continue;
            }
        };
        let Some(arr) = parsed.as_array() else {
            if list_name == "wasm-cache.json"
                && parsed.get("sw").and_then(|v| v.as_str()) == Some("off")
            {
                add(true, "wasm-cache.json: kill switch ({\"sw\":\"off\"})".to_string());
                continue;
            }
            add(false, format!("{list_name}: expected JSON array"));
            continue;
        };

        struct EntryCheck {
            url: String,
            expected_size: u64,
            expected_sha1: String,
            expected_br: Option<u64>,
            parts: Vec<String>,
            pieces: Vec<String>,
        }

        let mut items = Vec::with_capacity(arr.len());
        for obj in arr {
            let Some(url) = obj.get("url").and_then(|v| v.as_str()) else {
                continue;
            };
            known_urls.insert(url.to_string());
            let mut parts = Vec::new();
            if let Some(ps) = obj.get("parts").and_then(|v| v.as_array()) {
                for p in ps {
                    if let Some(u) = p.get("url").and_then(|v| v.as_str()) {
                        parts.push(u.to_string());
                        known_urls.insert(u.to_string());
                    }
                }
            }
            let mut pieces = Vec::new();
            for key in ["body", "tail"] {
                if let Some(u) = obj.get(key).and_then(|v| v.as_str()) {
                    pieces.push(u.to_string());
                    known_urls.insert(u.to_string());
                }
            }
            items.push(EntryCheck {
                url: url.to_string(),
                expected_size: obj.get("size").and_then(|v| v.as_u64()).unwrap_or(0),
                expected_sha1: obj
                    .get("sha1")
                    .and_then(|v| v.as_str())
                    .unwrap_or("")
                    .to_ascii_lowercase(),
                expected_br: if list_name == "wasm-cache.json" {
                    obj.get("br").and_then(|v| v.as_u64())
                } else {
                    None
                },
                parts,
                pieces,
            });
        }

        // Parallel verify existence, size, SHA-1, and .br consistency
        let results: Vec<(Option<String>, Option<String>, Option<String>, Option<String>)> = items
            .par_iter()
            .map(|item| {
                if !item.parts.is_empty() {
                    let missing: Vec<&String> = item
                        .parts
                        .iter()
                        .filter(|p| !stage.join(p).is_file())
                        .collect();
                    let miss_err = if missing.is_empty() {
                        None
                    } else {
                        Some(format!("{} missing {} parts", item.url, missing.len()))
                    };
                    return (miss_err, None, None, None);
                }
                let path = stage.join(&item.url);
                if !path.is_file() {
                    return (Some(item.url.clone()), None, None, None);
                }
                let (actual_size, actual_sha1) = match file_size_and_sha1(&path) {
                    Ok(v) => v,
                    Err(e) => return (Some(format!("{} ({e})", item.url)), None, None, None),
                };
                let size_err = if item.expected_size > 0 && actual_size != item.expected_size {
                    Some(format!(
                        "{}: expected {} bytes, got {}",
                        item.url, item.expected_size, actual_size
                    ))
                } else {
                    None
                };
                let sha_err = if !item.expected_sha1.is_empty() && actual_sha1 != item.expected_sha1 {
                    Some(format!(
                        "{}: expected sha1 {}, got {}",
                        item.url, item.expected_sha1, actual_sha1
                    ))
                } else {
                    None
                };
                let br_err = if let Some(exp_br) = item.expected_br {
                    let mut br_os = path.as_os_str().to_os_string();
                    br_os.push(".br");
                    let br_path = PathBuf::from(br_os);
                    let actual_br = fs::metadata(&br_path).map(|m| m.len()).unwrap_or(0);
                    if actual_br != exp_br {
                        Some(format!(
                            "{}: wasm-cache.json br={} but .br file is {}",
                            item.url, exp_br, actual_br
                        ))
                    } else {
                        None
                    }
                } else {
                    None
                };
                let _ = &item.pieces;
                (None, size_err, sha_err, br_err)
            })
            .collect();

        let missing: Vec<String> = results.iter().filter_map(|r| r.0.clone()).collect();
        let bad_size: Vec<String> = results.iter().filter_map(|r| r.1.clone()).collect();
        let bad_sha: Vec<String> = results.iter().filter_map(|r| r.2.clone()).collect();
        let bad_br: Vec<String> = results.iter().filter_map(|r| r.3.clone()).collect();

        add(
            missing.is_empty(),
            if missing.is_empty() {
                format!("{list_name}: every listed file exists ({} entries)", items.len())
            } else {
                format!("{list_name}: {} missing (e.g. {})", missing.len(), missing[0])
            },
        );
        add(
            bad_size.is_empty(),
            if bad_size.is_empty() {
                format!("{list_name}: sizes match")
            } else {
                format!("{list_name}: {} size mismatches ({})", bad_size.len(), bad_size[0])
            },
        );
        add(
            bad_sha.is_empty(),
            if bad_sha.is_empty() {
                format!("{list_name}: sha1s match")
            } else {
                format!("{list_name}: {} sha1 mismatches ({})", bad_sha.len(), bad_sha[0])
            },
        );
        if list_name == "wasm-cache.json" {
            add(
                bad_br.is_empty(),
                if bad_br.is_empty() {
                    "wasm-cache.json \"br\" matches .br sidecar files".to_string()
                } else {
                    format!("wasm-cache.json .br mismatches ({})", bad_br[0])
                },
            );
        }
    }

    // 4. Scan stage files for orphan .br, stale .br, larger .br, and unlisted subdirectory files
    let mut orphan_br = Vec::new();
    let mut larger_br = Vec::new();
    let mut older_br = Vec::new();
    let mut unlisted = Vec::new();

    for entry in WalkDir::new(stage).follow_links(false).into_iter().filter_map(|e| e.ok()) {
        if !entry.file_type().is_file() {
            continue;
        }
        let path = entry.path();
        let Some(rel) = rel_url(stage, path) else {
            continue;
        };
        if let Some(base_rel) = rel.strip_suffix(".br") {
            let base_path = stage.join(base_rel);
            if !base_path.is_file() {
                orphan_br.push(rel.clone());
            } else if let (Ok(bm), Ok(rm)) = (fs::metadata(path), fs::metadata(&base_path)) {
                if bm.len() >= rm.len() {
                    larger_br.push(rel.clone());
                }
                if let (Ok(bt), Ok(rt)) = (bm.modified(), rm.modified()) {
                    if bt < rt {
                        older_br.push(rel.clone());
                    }
                }
            }
            continue;
        }
        // Files inside subdirectories must be named by wasm-manifest.json / wasm-cache.json, bookkeeping WasmPakLayout.json, or delta patches
        if rel.contains('/') {
            let is_bookkeeping = rel.ends_with("/Content/Paks/WasmPakLayout.json");
            let is_delta_patch = rel.starts_with("patches/") && rel.ends_with(".wfdelta");
            if !is_bookkeeping && !is_delta_patch && !known_urls.contains(&rel) {
                unlisted.push(rel);
            }
        }
    }

    add(
        orphan_br.is_empty(),
        if orphan_br.is_empty() {
            "no orphan .br".to_string()
        } else {
            format!("{} orphan .br files (e.g. {})", orphan_br.len(), orphan_br[0])
        },
    );
    add(
        larger_br.is_empty(),
        if larger_br.is_empty() {
            "every .br is smaller than its file".to_string()
        } else {
            format!("{} .br files are not smaller (e.g. {})", larger_br.len(), larger_br[0])
        },
    );
    add(
        older_br.is_empty(),
        if older_br.is_empty() {
            "no .br older than its file".to_string()
        } else {
            format!("{} .br files are older than source (e.g. {})", older_br.len(), older_br[0])
        },
    );
    add(
        unlisted.is_empty(),
        if unlisted.is_empty() {
            "every file below the root is named by the lists".to_string()
        } else {
            format!("{} unlisted files below root (e.g. {})", unlisted.len(), unlisted[0])
        },
    );

    let passed = checks.iter().all(|c| c.pass);
    Ok(CheckReport {
        stage: stage.display().to_string(),
        passed,
        elapsed_ms: t0.elapsed().as_millis() as u64,
        checks,
    })
}

fn extract_meta_content(html: &str, name: &str) -> Option<String> {
    let needle = format!("name=\"{name}\"");
    let pos = html.find(&needle)?;
    let rest = &html[pos..];
    let end = rest.find('>')?;
    let tag = &rest[..end];
    let cpos = tag.find("content=\"")? + 9;
    let after = &tag[cpos..];
    let qend = after.find('"')?;
    Some(after[..qend].to_string())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::util::{format_uat_json_array, sha1_hex};

    #[test]
    fn check_stage_passes_valid_stage_and_catches_tampering() {
        let dir = std::env::temp_dir().join(format!("wasmforge_check_test_{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(dir.join("Demo/Binaries/Wasm")).unwrap();

        for &f in REQUIRED_PAGE_FILES {
            if f != "index.html" && !f.ends_with(".json") {
                fs::write(dir.join(f), b"// ok").unwrap();
            }
        }
        fs::write(
            dir.join("index.html"),
            r#"<!doctype html><meta name="ue-project" content="Demo"><title>Demo</title>"#,
        )
        .unwrap();
        let wasm = b"\0asm\x01\0\0\0";
        let js = b"console.log('ok');";
        fs::write(dir.join("Demo/Binaries/Wasm/Demo.wasm"), wasm).unwrap();
        fs::write(dir.join("Demo/Binaries/Wasm/Demo.js"), js).unwrap();

        let entries = vec![
            serde_json::json!({ "url": "Demo/Binaries/Wasm/Demo.wasm", "size": wasm.len(), "sha1": sha1_hex(wasm), "br": 0 }),
            serde_json::json!({ "url": "Demo/Binaries/Wasm/Demo.js", "size": js.len(), "sha1": sha1_hex(js), "br": 0 }),
        ];
        let text = format_uat_json_array(&entries).unwrap();
        fs::write(dir.join("wasm-manifest.json"), &text).unwrap();
        fs::write(dir.join("wasm-cache.json"), &text).unwrap();

        let report = check_stage(&dir).unwrap();
        assert!(report.passed, "expected pass: {:?}", report.checks);

        // Corrupt a file and verify check_stage catches SHA-1 mismatch
        fs::write(dir.join("Demo/Binaries/Wasm/Demo.js"), b"console.log('XX');").unwrap();
        let report2 = check_stage(&dir).unwrap();
        assert!(!report2.passed);

        let _ = fs::remove_dir_all(&dir);
    }
}
