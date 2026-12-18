//! Native Rust WebGPU PSO Prewarm Packer & Stage Installer.
//! Exact schema and stamp parity with `Engine/Platforms/Wasm/Build/Tools/web/prewarm_pack.py`
//! and `Engine/Platforms/Wasm/Build/Template/wasm-prewarm.js`.

use crate::compress::brotli_compress_bytes;
use crate::util::{atomic_write, format_uat_json_array, sha1_hex, wasm_code_hash};
use serde::Serialize;
use serde_json::{json, Map, Value};
use std::collections::{BTreeMap, HashMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};

pub fn tier_id(tier: &str) -> &str {
    match tier {
        "mobile" => "forward",
        other => other,
    }
}

pub fn shader_format_for_tier(tier: &str) -> Option<&'static str> {
    match tier_id(tier) {
        "desktop" => Some("SF_WEBGPU_SM5"),
        "forward" => Some("SF_WEBGPU_ES3_1"),
        "deferred" => Some("SF_WEBGPU_ES3_1_DEFERRED"),
        _ => None,
    }
}

pub fn shader_platform_for_tier(tier: &str) -> Option<&'static str> {
    match tier_id(tier) {
        "desktop" => Some("SP_WEBGPU_SM5"),
        "forward" => Some("SP_WEBGPU_ES3_1"),
        "deferred" => Some("SP_WEBGPU_ES3_1_DEFERRED"),
        _ => None,
    }
}

pub fn tier_from_format(fmt: &str) -> Option<&'static str> {
    match fmt {
        "SF_WEBGPU_SM5" => Some("desktop"),
        "SF_WEBGPU_ES3_1" => Some("forward"),
        "SF_WEBGPU_ES3_1_DEFERRED" => Some("deferred"),
        _ => None,
    }
}

fn is_wasm_binary_url(url: &str) -> bool {
    url.contains("/Binaries/Wasm/") && url.ends_with(".wasm")
}

/// Computes `stamp` over a stage's `wasm-cache.json` entries for `tier`, matching
/// `prewarm_pack.py:stamp_of` and `wasm-prewarm.js:stampOf`.
pub fn compute_stage_stamp(stage: &Path, entries: &[Value], tier: &str) -> Result<String, String> {
    let fmt = shader_format_for_tier(tier)
        .ok_or_else(|| format!("unknown tier '{tier}' (expected desktop, deferred, or forward)"))?;
    let platform = shader_platform_for_tier(tier).unwrap();

    let mut binaries: Vec<(&str, Option<String>)> = Vec::new();
    for e in entries {
        let Some(url) = e.get("url").and_then(|v| v.as_str()) else {
            continue;
        };
        if is_wasm_binary_url(url) {
            let code = match e.get("code").and_then(|v| v.as_str()) {
                Some(c) if !c.is_empty() => Some(c.to_string()),
                _ => {
                    let full = stage.join(url);
                    if full.is_file() {
                        Some(wasm_code_hash(&full)?)
                    } else {
                        None
                    }
                }
            };
            binaries.push((url, code));
        }
    }

    let mut lines: Vec<String> = Vec::new();
    if !binaries.is_empty() && binaries.iter().all(|(_, c)| c.is_some()) {
        lines.push(format!("format {fmt}"));
        for (_, c) in binaries {
            lines.push(format!("code {}", c.unwrap()));
        }
    } else {
        let fmt_needle = format!("-{fmt}-");
        let global_suffix = format!("GlobalShaderCache-{platform}.bin");
        let loose_libs = entries.iter().any(|e| {
            e.get("url")
                .and_then(|v| v.as_str())
                .map(|u| u.contains("/ShaderArchive-") && u.ends_with(".ushaderbytecode") && u.contains(&fmt_needle))
                .unwrap_or(false)
        });
        for e in entries {
            let Some(url) = e.get("url").and_then(|v| v.as_str()) else {
                continue;
            };
            let Some(sha) = e.get("sha1").and_then(|v| v.as_str()) else {
                continue;
            };
            if sha.is_empty() {
                continue;
            }
            let is_shader = (url.contains("/ShaderArchive-")
                && url.ends_with(".ushaderbytecode")
                && url.contains(&fmt_needle))
                || url.ends_with(&global_suffix);
            let is_toc = !loose_libs && url.contains("/Content/Paks/") && url.ends_with(".utoc");
            if is_wasm_binary_url(url) || is_shader || is_toc {
                lines.push(format!("{url} {sha}"));
            }
        }
    }
    lines.sort();
    Ok(sha1_hex(lines.join("\n").as_bytes()))
}

fn canonical_json(v: &Value) -> Value {
    match v {
        Value::Object(map) => {
            let mut sorted: BTreeMap<String, Value> = BTreeMap::new();
            for (k, val) in map {
                sorted.insert(k.clone(), canonical_json(val));
            }
            let mut out = Map::new();
            for (k, val) in sorted {
                out.insert(k, val);
            }
            Value::Object(out)
        }
        Value::Array(arr) => Value::Array(arr.iter().map(canonical_json).collect()),
        other => other.clone(),
    }
}

fn collect_refs(v: &Value, out: &mut Vec<String>) {
    match v {
        Value::Object(map) => {
            if map.len() == 1 {
                if let Some(id) = map.get("$").and_then(|x| x.as_str()) {
                    out.push(id.to_string());
                    return;
                }
            }
            for val in map.values() {
                collect_refs(val, out);
            }
        }
        Value::Array(arr) => {
            for val in arr {
                collect_refs(val, out);
            }
        }
        _ => {}
    }
}

fn rename_refs(v: &Value, mapping: &HashMap<String, String>) -> Value {
    match v {
        Value::Object(map) => {
            if map.len() == 1 {
                if let Some(id) = map.get("$").and_then(|x| x.as_str()) {
                    let mapped = mapping.get(id).cloned().unwrap_or_else(|| id.to_string());
                    let mut m = Map::new();
                    m.insert("$".to_string(), Value::String(mapped));
                    return Value::Object(m);
                }
            }
            let mut out = Map::new();
            for (k, val) in map {
                out.insert(k.clone(), rename_refs(val, mapping));
            }
            Value::Object(out)
        }
        Value::Array(arr) => Value::Array(arr.iter().map(|x| rename_refs(x, mapping)).collect()),
        other => other.clone(),
    }
}

fn is_urgent_pipeline(kind: &str, desc: &Value) -> bool {
    if kind == "compute" {
        return true;
    }
    let Some(ds) = desc.get("depthStencil").and_then(|v| v.as_object()) else {
        return false;
    };
    if ds.get("depthWriteEnabled").and_then(|v| v.as_bool()).unwrap_or(false) {
        return true;
    }
    let mask = ds
        .get("stencilWriteMask")
        .and_then(|v| v.as_u64())
        .unwrap_or(0xFFFF_FFFF);
    if mask != 0 {
        for face in ["stencilFront", "stencilBack"] {
            if let Some(ops) = ds.get(face).and_then(|v| v.as_object()) {
                for op_key in ["failOp", "depthFailOp", "passOp"] {
                    if ops
                        .get(op_key)
                        .and_then(|v| v.as_str())
                        .map(|s| s != "keep")
                        .unwrap_or(false)
                    {
                        return true;
                    }
                }
            }
        }
    }
    false
}

#[derive(Debug, Clone)]
pub struct PackOptions {
    pub after_ready_s: f64,
    pub in_flight: u32,
    pub module_kb_per_frame: u32,
    pub max_pipelines: usize,
    pub minify_wgsl: bool,
}

impl Default for PackOptions {
    fn default() -> Self {
        Self {
            after_ready_s: 4.0,
            in_flight: 16,
            module_kb_per_frame: 128,
            max_pipelines: 0,
            minify_wgsl: true,
        }
    }
}

#[derive(Debug, Serialize)]
pub struct PackSummary {
    pub ok: bool,
    pub tier: String,
    pub format: String,
    pub stamp: String,
    pub pack_file: String,
    pub pack_bytes: usize,
    pub modules: usize,
    pub bgls: usize,
    pub layouts: usize,
    pub pipelines: usize,
    pub installed_to_stage: bool,
    pub written_paths: Vec<String>,
}

/// Builds a `WebGPUPrewarm-<Format>.json` JSON object from one or more captures.
pub fn build_pack(
    captures: &[Value],
    stamp: &str,
    opts: &PackOptions,
) -> Result<(Value, String, String), String> {
    if captures.is_empty() {
        return Err("at least one capture JSON is required".to_string());
    }
    let mut tiers = HashSet::new();
    let mut canvas_formats = HashSet::new();
    for cap in captures {
        let t = cap
            .get("tier")
            .and_then(|v| v.as_str())
            .map(tier_id)
            .filter(|s| shader_format_for_tier(s).is_some())
            .or_else(|| {
                cap.get("format")
                    .and_then(|v| v.as_str())
                    .and_then(tier_from_format)
            })
            .unwrap_or("desktop");
        tiers.insert(t.to_string());
        let cf = cap
            .get("canvas_format")
            .and_then(|v| v.as_str())
            .unwrap_or("bgra8unorm");
        canvas_formats.insert(cf.to_string());
    }
    if tiers.len() != 1 {
        return Err(format!("captures span multiple tiers: {:?}", tiers));
    }
    if canvas_formats.len() != 1 {
        return Err(format!(
            "captures span multiple canvas formats: {:?}",
            canvas_formats
        ));
    }
    let tier = tiers.into_iter().next().unwrap();
    let fmt = shader_format_for_tier(&tier)
        .ok_or_else(|| format!("unsupported tier '{tier}'"))?
        .to_string();
    let canvas_format = canvas_formats.into_iter().next().unwrap();

    #[derive(Clone)]
    struct CallRec {
        id: String,
        kind: String,
        desc: Option<Value>,
        dup: bool,
        error: bool,
        t: f64,
        before: bool,
    }

    let multi = captures.len() > 1;
    let mut all_calls: Vec<CallRec> = Vec::new();
    for cap in captures {
        let ready = cap
            .get("marks")
            .and_then(|m| m.get("ready"))
            .and_then(|v| v.as_f64());
        let limit = ready.map(|r| r + opts.after_ready_s * 1000.0);
        let raw_calls = cap
            .get("calls")
            .and_then(|v| v.as_array())
            .ok_or_else(|| "capture JSON missing 'calls' array".to_string())?;

        let mut content_ids: HashMap<String, String> = HashMap::new();
        for c in raw_calls {
            let kind = c.get("kind").and_then(|v| v.as_str()).unwrap_or("").to_string();
            let orig_id = c.get("id").and_then(|v| v.as_str()).unwrap_or("").to_string();
            let dup = c.get("dup").and_then(|v| v.as_bool()).unwrap_or(false);
            let error = c.get("error").is_some();
            let t = c.get("t").and_then(|v| v.as_f64()).unwrap_or(0.0);
            let before = limit.map(|lim| t <= lim).unwrap_or(true);

            let (id, desc) = if multi {
                let renamed_desc = if !dup {
                    c.get("desc").map(|d| {
                        let rd = rename_refs(d, &content_ids);
                        let key = format!(
                            "{}{}",
                            kind,
                            serde_json::to_string(&canonical_json(&rd)).unwrap_or_default()
                        );
                        let prefix = kind.chars().next().unwrap_or('x');
                        let cid = format!("{}{}", prefix, &sha1_hex(key.as_bytes())[..16]);
                        content_ids.entry(orig_id.clone()).or_insert(cid);
                        rd
                    })
                } else {
                    None
                };
                let cid = content_ids.get(&orig_id).cloned().unwrap_or(orig_id);
                (cid, renamed_desc)
            } else {
                (orig_id, c.get("desc").cloned())
            };

            all_calls.push(CallRec {
                id,
                kind,
                desc,
                dup,
                error,
                t,
                before,
            });
        }
    }

    let mut first: HashMap<String, CallRec> = HashMap::new();
    for c in &all_calls {
        if !c.dup && c.desc.is_some() && !first.contains_key(&c.id) {
            first.insert(c.id.clone(), c.clone());
        }
    }
    let mut first_t: HashMap<String, f64> = HashMap::new();
    for c in all_calls.iter().filter(|c| c.before) {
        let entry = first_t.entry(c.id.clone()).or_insert(f64::INFINITY);
        if c.t < *entry {
            *entry = c.t;
        }
    }
    let mut used: Vec<String> = first_t.keys().cloned().collect();
    used.sort_by(|a, b| {
        first_t[a]
            .partial_cmp(&first_t[b])
            .unwrap_or(std::cmp::Ordering::Equal)
            .then_with(|| a.cmp(b))
    });

    let mut pipelines: Vec<Value> = Vec::new();
    for urgent_group in [true, false] {
        for id in &used {
            let Some(c) = first.get(id) else {
                continue;
            };
            if (c.kind != "compute" && c.kind != "render") || c.error {
                continue;
            }
            let Some(ref desc) = c.desc else {
                continue;
            };
            if is_urgent_pipeline(&c.kind, desc) != urgent_group {
                continue;
            }
            pipelines.push(json!({ "id": c.id, "kind": c.kind, "desc": desc }));
        }
    }
    if opts.max_pipelines > 0 && pipelines.len() > opts.max_pipelines {
        pipelines.truncate(opts.max_pipelines);
    }

    let mut needed: HashSet<String> = HashSet::new();
    let mut stack: Vec<String> = pipelines
        .iter()
        .filter_map(|p| p.get("id").and_then(|v| v.as_str()).map(str::to_string))
        .collect();
    while let Some(id) = stack.pop() {
        let Some(c) = first.get(&id) else {
            continue;
        };
        if let Some(ref desc) = c.desc {
            let mut refs_found = Vec::new();
            collect_refs(desc, &mut refs_found);
            for r in refs_found {
                if needed.insert(r.clone()) {
                    stack.push(r);
                }
            }
        }
    }
    for id in &used {
        if let Some(c) = first.get(id) {
            if matches!(c.kind.as_str(), "module" | "bgl" | "layout") {
                needed.insert(id.clone());
            }
        }
    }

    let order: HashMap<&str, usize> = used
        .iter()
        .enumerate()
        .map(|(idx, id)| (id.as_str(), idx))
        .collect();

    let collect_kind = |kind: &str| -> Vec<Value> {
        let mut ids: Vec<&String> = needed
            .iter()
            .filter(|id| {
                first
                    .get(*id)
                    .map(|c| c.kind == kind && c.desc.is_some())
                    .unwrap_or(false)
            })
            .collect();
        ids.sort_by_key(|id| order.get(id.as_str()).copied().unwrap_or(usize::MAX));
        ids.into_iter()
            .map(|id| {
                let c = &first[id];
                let mut desc = c.desc.as_ref().unwrap().clone();
                if kind == "module" && opts.minify_wgsl {
                    if let Some(obj) = desc.as_object_mut() {
                        if let Some(code) = obj.get("code").and_then(|v| v.as_str()) {
                            let minified = crate::wgsl::minify_wgsl(code);
                            obj.insert("code".to_string(), Value::String(minified));
                        }
                    }
                }
                json!({ "id": c.id, "desc": desc })
            })
            .collect()
    };

    let at_list: Vec<Value> = captures
        .iter()
        .map(|c| c.get("at").cloned().unwrap_or(Value::Null))
        .collect();
    let ua = captures[0].get("ua").cloned().unwrap_or(Value::Null);

    let pack = json!({
        "version": 1,
        "tier": tier,
        "format": fmt,
        "stamp": stamp,
        "canvas_format": canvas_format,
        "in_flight": opts.in_flight,
        "module_kb_per_frame": opts.module_kb_per_frame,
        "captured": {
            "captures": captures.len(),
            "at": at_list,
            "ua": ua,
            "after_ready_s": opts.after_ready_s,
        },
        "modules": collect_kind("module"),
        "bgls": collect_kind("bgl"),
        "layouts": collect_kind("layout"),
        "pipelines": pipelines,
    });

    Ok((pack, tier, fmt))
}

fn infer_project_name(stage: &Path, listing: &[Value]) -> Result<String, String> {
    for e in listing {
        if let Some(url) = e.get("url").and_then(|v| v.as_str()) {
            if is_wasm_binary_url(url) {
                if let Some(proj) = url.split('/').next() {
                    if !proj.is_empty() {
                        return Ok(proj.to_string());
                    }
                }
            }
        }
    }
    // Fallback: inspect index.html ue-project meta
    if let Ok(html) = fs::read_to_string(stage.join("index.html")) {
        if let Some(pos) = html.find("name=\"ue-project\"") {
            let rest = &html[pos..];
            if let Some(cpos) = rest.find("content=\"") {
                let after = &rest[cpos + 9..];
                if let Some(end) = after.find('"') {
                    let proj = &after[..end];
                    if !proj.is_empty() && !proj.starts_with('%') {
                        return Ok(proj.to_string());
                    }
                }
            }
        }
    }
    Err(format!(
        "could not determine project name from stage {}",
        stage.display()
    ))
}

/// Atomically installs a packed `WebGPUPrewarm-<Format>.json` into `stage`, updating
/// `wasm-manifest.json`, `wasm-cache.json`, and Brotli `.br` siblings if the stage uses `.br`.
pub fn install_pack_into_stage(stage: &Path, pack: &Value) -> Result<PathBuf, String> {
    let cache_path = stage.join("wasm-cache.json");
    let manifest_path = stage.join("wasm-manifest.json");
    if !cache_path.is_file() || !manifest_path.is_file() {
        return Err(format!(
            "stage {} must have both wasm-cache.json and wasm-manifest.json (package it first)",
            stage.display()
        ));
    }

    let mut listing: Vec<Value> = serde_json::from_str(
        &fs::read_to_string(&cache_path).map_err(|e| format!("read wasm-cache.json: {e}"))?,
    )
    .map_err(|e| format!("parse wasm-cache.json: {e}"))?;
    let mut manifest: Vec<Value> = serde_json::from_str(
        &fs::read_to_string(&manifest_path)
            .map_err(|e| format!("read wasm-manifest.json: {e}"))?,
    )
    .map_err(|e| format!("parse wasm-manifest.json: {e}"))?;

    let fmt = pack
        .get("format")
        .and_then(|v| v.as_str())
        .ok_or_else(|| "pack missing 'format'".to_string())?;
    let tier = pack
        .get("tier")
        .and_then(|v| v.as_str())
        .or_else(|| tier_from_format(fmt))
        .ok_or_else(|| format!("pack has unknown format '{fmt}'"))?;
    let pack_stamp = pack
        .get("stamp")
        .and_then(|v| v.as_str())
        .ok_or_else(|| "pack missing 'stamp'".to_string())?;
    let expected_stamp = compute_stage_stamp(stage, &listing, tier)?;
    if pack_stamp != expected_stamp {
        return Err(format!(
            "pack stamp mismatch for {fmt}: pack has {pack_stamp}, stage expects {expected_stamp}"
        ));
    }

    let project = infer_project_name(stage, &listing)?;
    let rel = format!("{project}/Content/WebGPUPrewarm-{fmt}.json");
    let dest = stage.join(&rel);

    let pack_bytes = serde_json::to_vec(pack).map_err(|e| format!("serialize pack: {e}"))?;
    let pack_sha1 = sha1_hex(&pack_bytes);
    let pack_size = pack_bytes.len() as u64;

    let stage_uses_br = stage.join("index.html.br").is_file()
        || listing
            .iter()
            .any(|e| e.get("br").and_then(|v| v.as_u64()).unwrap_or(0) > 0);

    // Follow UAT/prewarm_pack.py invariant: remove wasm-cache.json before modifying stage, write it last!
    let _ = fs::remove_file(&cache_path);

    atomic_write(&dest, &pack_bytes)
        .map_err(|e| format!("failed to write {}: {e}", dest.display()))?;

    let mut br_size = 0u64;
    let br_dest = PathBuf::from(format!("{}.br", dest.display()));
    if stage_uses_br {
        let compressed = brotli_compress_bytes(&pack_bytes, 11, 24)?;
        if (compressed.len() as f64) < (pack_bytes.len() as f64) * 0.75 {
            atomic_write(&br_dest, &compressed)
                .map_err(|e| format!("failed to write {}: {e}", br_dest.display()))?;
            br_size = compressed.len() as u64;
        } else if br_dest.exists() {
            let _ = fs::remove_file(&br_dest);
        }
    } else if br_dest.exists() {
        let _ = fs::remove_file(&br_dest);
    }

    // Update wasm-manifest.json
    manifest.retain(|e| e.get("url").and_then(|v| v.as_str()) != Some(rel.as_str()));
    manifest.push(json!({
        "path": format!("/{rel}"),
        "url": rel,
        "size": pack_size,
        "sha1": pack_sha1,
    }));
    let manifest_text =
        format_uat_json_array(&manifest).map_err(|e| format!("serialize manifest: {e}"))?;
    atomic_write(&manifest_path, manifest_text.as_bytes())
        .map_err(|e| format!("write wasm-manifest.json: {e}"))?;

    let manifest_br = stage.join("wasm-manifest.json.br");
    if stage_uses_br {
        let compressed = brotli_compress_bytes(manifest_text.as_bytes(), 11, 24)?;
        if (compressed.len() as f64) < (manifest_text.len() as f64) * 0.75 {
            atomic_write(&manifest_br, &compressed)
                .map_err(|e| format!("write wasm-manifest.json.br: {e}"))?;
        } else if manifest_br.exists() {
            let _ = fs::remove_file(&manifest_br);
        }
    }

    // Update wasm-cache.json last
    listing.retain(|e| e.get("url").and_then(|v| v.as_str()) != Some(rel.as_str()));
    listing.push(json!({
        "url": rel,
        "size": pack_size,
        "sha1": pack_sha1,
        "br": br_size,
    }));
    let cache_text =
        format_uat_json_array(&listing).map_err(|e| format!("serialize wasm-cache.json: {e}"))?;
    atomic_write(&cache_path, cache_text.as_bytes())
        .map_err(|e| format!("write wasm-cache.json: {e}"))?;

    Ok(dest)
}

/// Processes raw capture JSON bytes: packs, optionally installs into `stage`, and writes back to
/// `project_dir/Build/Wasm/PipelinePrewarm/` and/or `out_dir`.
pub fn process_capture_bytes(
    raw: &[u8],
    stage: &Path,
    project_dir: Option<&Path>,
    out_dir: Option<&Path>,
    opts: &PackOptions,
    install_to_stage: bool,
) -> Result<PackSummary, String> {
    let capture: Value =
        serde_json::from_slice(raw).map_err(|e| format!("invalid capture JSON: {e}"))?;
    let tier = capture
        .get("tier")
        .and_then(|v| v.as_str())
        .map(tier_id)
        .filter(|s| shader_format_for_tier(s).is_some())
        .or_else(|| {
            capture
                .get("format")
                .and_then(|v| v.as_str())
                .and_then(tier_from_format)
        })
        .unwrap_or("desktop");

    let cache_path = stage.join("wasm-cache.json");
    let listing: Vec<Value> = serde_json::from_str(
        &fs::read_to_string(&cache_path)
            .map_err(|e| format!("read {}: {e}", cache_path.display()))?,
    )
    .map_err(|e| format!("parse wasm-cache.json: {e}"))?;

    let stamp = compute_stage_stamp(stage, &listing, tier)?;
    let (pack, resolved_tier, fmt) = build_pack(&[capture], &stamp, opts)?;
    let pack_file = format!("WebGPUPrewarm-{fmt}.json");
    let pack_bytes = serde_json::to_vec(&pack).map_err(|e| format!("serialize pack: {e}"))?;

    if install_to_stage {
        install_pack_into_stage(stage, &pack)?;
    }

    let mut written_paths = Vec::new();
    if let Some(proj) = project_dir {
        let dest = proj
            .join("Build")
            .join("Wasm")
            .join("PipelinePrewarm")
            .join(&pack_file);
        atomic_write(&dest, &pack_bytes)
            .map_err(|e| format!("write {}: {e}", dest.display()))?;
        written_paths.push(dest.display().to_string());
    }
    if let Some(out) = out_dir {
        let dest = out.join(&pack_file);
        atomic_write(&dest, &pack_bytes)
            .map_err(|e| format!("write {}: {e}", dest.display()))?;
        written_paths.push(dest.display().to_string());
    }

    Ok(PackSummary {
        ok: true,
        tier: resolved_tier,
        format: fmt,
        stamp,
        pack_file,
        pack_bytes: pack_bytes.len(),
        modules: pack["modules"].as_array().map(|a| a.len()).unwrap_or(0),
        bgls: pack["bgls"].as_array().map(|a| a.len()).unwrap_or(0),
        layouts: pack["layouts"].as_array().map(|a| a.len()).unwrap_or(0),
        pipelines: pack["pipelines"].as_array().map(|a| a.len()).unwrap_or(0),
        installed_to_stage: install_to_stage,
        written_paths,
    })
}
