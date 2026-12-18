//! WasmForge Binary Delta Patching Engine (`WFDP` v1).
//!
//! Generates shift-resilient rolling-hash binary delta patches between two staged builds
//! (`wasmforge-cli diff --old <v1> --new <v2>`) and reconstructs target files bit-for-bit
//! (`wasmforge-cli patch`), with SHA-1 verification on both base and target payloads.
//!
//! Format (`WFDP` v1):
//!   [0..4]   magic = b"WFDP"
//!   [4..8]   version = 1u32 (LE)
//!   [8..16]  base_size: u64 (LE)
//!   [16..24] target_size: u64 (LE)
//!   [24..44] base_sha1: [u8; 20]
//!   [44..64] target_sha1: [u8; 20]
//!   [64..]   opcodes until EOF:
//!            - 0x01 (OP_COPY):   offset: u64 (LE), length: u32 (LE)
//!            - 0x02 (OP_INSERT): length: u32 (LE), literal bytes[length]

use crate::compress::brotli_compress_bytes;
use crate::util::{atomic_write, hex_lower};
use serde::Serialize;
use sha1::{Digest, Sha1};
use std::collections::{BTreeMap, HashMap};
use std::fs;
use std::path::Path;

pub const MAGIC: &[u8; 4] = b"WFDP";
pub const VERSION: u32 = 1;
pub const HEADER_SIZE: usize = 64;
pub const OP_COPY: u8 = 0x01;
pub const OP_INSERT: u8 = 0x02;

const WINDOW: usize = 64;
const MAX_BUCKET_HITS: usize = 4;

fn sha1_raw(bytes: &[u8]) -> [u8; 20] {
    let mut h = Sha1::new();
    h.update(bytes);
    let dig = h.finalize();
    let mut out = [0u8; 20];
    out.copy_from_slice(&dig);
    out
}

/// Fast Adler-32 rolling hash over a fixed `WINDOW`-byte slice.
struct RollingAdler {
    a: u32,
    b: u32,
}

impl RollingAdler {
    const MOD: u32 = 65521;

    fn from_slice(win: &[u8]) -> Self {
        let mut a = 1u32;
        let mut b = 0u32;
        for &byte in win {
            a = (a + byte as u32) % Self::MOD;
            b = (b + a) % Self::MOD;
        }
        Self { a, b }
    }

    #[inline]
    fn digest(&self) -> u32 {
        (self.b << 16) | self.a
    }

    #[inline]
    fn roll(&mut self, out_byte: u8, in_byte: u8) {
        let out_u = out_byte as u32;
        let in_u = in_byte as u32;
        self.a = (self.a + Self::MOD - (out_u % Self::MOD) + in_u) % Self::MOD;
        let w_out = ((WINDOW as u32) * out_u) % Self::MOD;
        self.b = (self.b + Self::MOD * 2 - w_out - 1 + self.a) % Self::MOD;
    }
}

/// Computes a `WFDP` v1 binary delta patch transforming `base` into `target`.
pub fn generate_delta(base: &[u8], target: &[u8]) -> Vec<u8> {
    let base_sha = sha1_raw(base);
    let target_sha = sha1_raw(target);

    let mut out = Vec::with_capacity(HEADER_SIZE + (target.len() / 8).max(256));
    out.extend_from_slice(MAGIC);
    out.extend_from_slice(&VERSION.to_le_bytes());
    out.extend_from_slice(&(base.len() as u64).to_le_bytes());
    out.extend_from_slice(&(target.len() as u64).to_le_bytes());
    out.extend_from_slice(&base_sha);
    out.extend_from_slice(&target_sha);

    if base.len() < WINDOW || target.len() < WINDOW {
        if !target.is_empty() {
            emit_insert(&mut out, target);
        }
        return out;
    }

    // Index non-overlapping WINDOW-byte chunks of `base`
    let mut index: HashMap<u32, Vec<usize>> = HashMap::with_capacity(base.len() / WINDOW);
    let mut off = 0usize;
    while off + WINDOW <= base.len() {
        let h = RollingAdler::from_slice(&base[off..off + WINDOW]).digest();
        let bucket = index.entry(h).or_default();
        if bucket.len() < MAX_BUCKET_HITS {
            bucket.push(off);
        }
        off += WINDOW;
    }

    enum Op {
        Copy(u64, u32),
        Insert(usize, usize), // range in target
    }
    let mut ops: Vec<Op> = Vec::new();
    let push_copy = |ops: &mut Vec<Op>, b_off: usize, len: usize| {
        let mut rem = len;
        let mut cur_off = b_off;
        while rem > 0 {
            let chunk = rem.min(u32::MAX as usize);
            if let Some(Op::Copy(prev_off, prev_len)) = ops.last_mut() {
                if *prev_off + (*prev_len as u64) == cur_off as u64
                    && (*prev_len as u64) + (chunk as u64) <= u32::MAX as u64
                {
                    *prev_len += chunk as u32;
                    cur_off += chunk;
                    rem -= chunk;
                    continue;
                }
            }
            ops.push(Op::Copy(cur_off as u64, chunk as u32));
            cur_off += chunk;
            rem -= chunk;
        }
    };
    let push_insert = |ops: &mut Vec<Op>, start: usize, end: usize| {
        if start >= end {
            return;
        }
        if let Some(Op::Insert(_, prev_end)) = ops.last_mut() {
            if *prev_end == start {
                *prev_end = end;
                return;
            }
        }
        ops.push(Op::Insert(start, end));
    };

    let mut t_pos = 0usize;
    let mut lit_start = 0usize;
    let mut roller = RollingAdler::from_slice(&target[0..WINDOW]);
    let mut roller_pos = 0usize;

    while t_pos + WINDOW <= target.len() {
        if roller_pos != t_pos {
            if t_pos == roller_pos + 1 {
                roller.roll(target[roller_pos], target[t_pos + WINDOW - 1]);
            } else {
                roller = RollingAdler::from_slice(&target[t_pos..t_pos + WINDOW]);
            }
            roller_pos = t_pos;
        }

        let mut best_match: Option<(usize, usize)> = None;
        if let Some(candidates) = index.get(&roller.digest()) {
            let win_slice = &target[t_pos..t_pos + WINDOW];
            for &cand in candidates {
                if &base[cand..cand + WINDOW] == win_slice {
                    // Extend match greedily forward
                    let mut mlen = WINDOW;
                    let max_ext = (base.len() - cand).min(target.len() - t_pos);
                    while mlen + 8 <= max_ext
                        && base[cand + mlen..cand + mlen + 8]
                            == target[t_pos + mlen..t_pos + mlen + 8]
                    {
                        mlen += 8;
                    }
                    while mlen < max_ext && base[cand + mlen] == target[t_pos + mlen] {
                        mlen += 1;
                    }
                    if best_match.map(|(_, l)| mlen > l).unwrap_or(true) {
                        best_match = Some((cand, mlen));
                    }
                }
            }
        }

        if let Some((b_off, mlen)) = best_match {
            push_insert(&mut ops, lit_start, t_pos);
            push_copy(&mut ops, b_off, mlen);
            t_pos += mlen;
            lit_start = t_pos;
        } else {
            t_pos += 1;
        }
    }

    push_insert(&mut ops, lit_start, target.len());

    for op in ops {
        match op {
            Op::Copy(offset, length) => {
                out.push(OP_COPY);
                out.extend_from_slice(&offset.to_le_bytes());
                out.extend_from_slice(&length.to_le_bytes());
            }
            Op::Insert(start, end) => {
                emit_insert(&mut out, &target[start..end]);
            }
        }
    }
    out
}

fn emit_insert(out: &mut Vec<u8>, bytes: &[u8]) {
    let mut pos = 0usize;
    while pos < bytes.len() {
        let chunk = (bytes.len() - pos).min(u32::MAX as usize);
        out.push(OP_INSERT);
        out.extend_from_slice(&(chunk as u32).to_le_bytes());
        out.extend_from_slice(&bytes[pos..pos + chunk]);
        pos += chunk;
    }
}

/// Applies a `WFDP` v1 delta patch to `base` and cryptographically verifies both base and target SHA-1.
pub fn apply_delta(base: &[u8], patch: &[u8]) -> Result<Vec<u8>, String> {
    if patch.len() < HEADER_SIZE || &patch[0..4] != MAGIC {
        return Err("invalid WFDP delta header".to_string());
    }
    let version = u32::from_le_bytes(patch[4..8].try_into().unwrap());
    if version != VERSION {
        return Err(format!("unsupported WFDP delta version {version}"));
    }
    let base_size = u64::from_le_bytes(patch[8..16].try_into().unwrap()) as usize;
    let target_size = u64::from_le_bytes(patch[16..24].try_into().unwrap()) as usize;
    let expected_base_sha = &patch[24..44];
    let expected_target_sha = &patch[44..64];

    if base.len() != base_size {
        return Err(format!(
            "base size mismatch: expected {base_size}, got {}",
            base.len()
        ));
    }
    if sha1_raw(base) != expected_base_sha {
        return Err("base SHA-1 mismatch".to_string());
    }

    let mut out = Vec::with_capacity(target_size);
    let mut pos = HEADER_SIZE;
    while pos < patch.len() {
        let op = patch[pos];
        pos += 1;
        match op {
            OP_COPY => {
                if pos + 12 > patch.len() {
                    return Err("truncated OP_COPY in delta patch".to_string());
                }
                let offset = u64::from_le_bytes(patch[pos..pos + 8].try_into().unwrap()) as usize;
                let length = u32::from_le_bytes(patch[pos + 8..pos + 12].try_into().unwrap()) as usize;
                pos += 12;
                let end = offset
                    .checked_add(length)
                    .ok_or_else(|| "OP_COPY offset overflow".to_string())?;
                if end > base.len() {
                    return Err(format!(
                        "OP_COPY out of bounds ({offset}..{end} > {})",
                        base.len()
                    ));
                }
                out.extend_from_slice(&base[offset..end]);
            }
            OP_INSERT => {
                if pos + 4 > patch.len() {
                    return Err("truncated OP_INSERT in delta patch".to_string());
                }
                let length = u32::from_le_bytes(patch[pos..pos + 4].try_into().unwrap()) as usize;
                pos += 4;
                let end = pos
                    .checked_add(length)
                    .ok_or_else(|| "OP_INSERT length overflow".to_string())?;
                if end > patch.len() {
                    return Err("truncated OP_INSERT payload".to_string());
                }
                out.extend_from_slice(&patch[pos..end]);
                pos = end;
            }
            other => return Err(format!("unknown WFDP opcode 0x{other:02x}")),
        }
    }

    if out.len() != target_size {
        return Err(format!(
            "reconstructed size mismatch: expected {target_size}, got {}",
            out.len()
        ));
    }
    if sha1_raw(&out) != expected_target_sha {
        return Err("reconstructed target SHA-1 mismatch".to_string());
    }
    Ok(out)
}

#[derive(Debug, Serialize)]
pub struct DeltaEntry {
    pub url: String,
    #[serde(rename = "targetUrl")]
    pub target_url: String,
    #[serde(rename = "baseSha1")]
    pub base_sha1: String,
    #[serde(rename = "baseSize")]
    pub base_size: u64,
    #[serde(rename = "targetSha1")]
    pub target_sha1: String,
    #[serde(rename = "targetSize")]
    pub target_size: u64,
    #[serde(rename = "patchBytes")]
    pub patch_bytes: u64,
    #[serde(rename = "patchBrBytes")]
    pub patch_br_bytes: u64,
}

#[derive(Debug, Serialize)]
pub struct StageDiffReport {
    pub version: u32,
    pub patches_created: usize,
    pub skipped_unchanged: usize,
    pub skipped_not_smaller: usize,
    pub total_target_wire_bytes: u64,
    pub total_patch_wire_bytes: u64,
    pub patches: BTreeMap<String, DeltaEntry>,
}

/// Generates `patches/*.wfdelta` (+ `.br`) and `wasm-delta.json` between `old_stage` and `new_stage`.
pub fn diff_stages(
    old_stage: &Path,
    new_stage: &Path,
    out_stage: &Path,
    brotli_quality: u32,
) -> Result<StageDiffReport, String> {
    let old_list: Vec<serde_json::Value> = serde_json::from_str(
        &fs::read_to_string(old_stage.join("wasm-cache.json"))
            .map_err(|e| format!("read old wasm-cache.json: {e}"))?,
    )
    .map_err(|e| format!("parse old wasm-cache.json: {e}"))?;
    let new_list: Vec<serde_json::Value> = serde_json::from_str(
        &fs::read_to_string(new_stage.join("wasm-cache.json"))
            .map_err(|e| format!("read new wasm-cache.json: {e}"))?,
    )
    .map_err(|e| format!("parse new wasm-cache.json: {e}"))?;

    let mut old_by_url: HashMap<String, (String, u64)> = HashMap::new();
    for e in &old_list {
        if let (Some(url), Some(sha)) = (
            e.get("url").and_then(|v| v.as_str()),
            e.get("sha1").and_then(|v| v.as_str()),
        ) {
            let size = e.get("size").and_then(|v| v.as_u64()).unwrap_or(0);
            old_by_url.insert(url.to_string(), (sha.to_ascii_lowercase(), size));
        }
    }

    let mut patches: BTreeMap<String, DeltaEntry> = BTreeMap::new();
    let mut skipped_unchanged = 0usize;
    let mut skipped_not_smaller = 0usize;
    let mut total_target_wire = 0u64;
    let mut total_patch_wire = 0u64;

    for e in &new_list {
        let Some(url) = e.get("url").and_then(|v| v.as_str()) else {
            continue;
        };
        let Some(target_sha) = e.get("sha1").and_then(|v| v.as_str()) else {
            continue;
        };
        let target_sha = target_sha.to_ascii_lowercase();
        let target_size = e.get("size").and_then(|v| v.as_u64()).unwrap_or(0);
        if target_size < 64 * 1024 {
            continue;
        }
        let Some((base_sha, base_size)) = old_by_url.get(url) else {
            continue;
        };
        if base_sha == &target_sha {
            skipped_unchanged += 1;
            continue;
        }

        let old_path = old_stage.join(url);
        let new_path = new_stage.join(url);
        if !old_path.is_file() || !new_path.is_file() {
            continue;
        }
        let base_bytes =
            fs::read(&old_path).map_err(|err| format!("read {}: {err}", old_path.display()))?;
        let target_bytes =
            fs::read(&new_path).map_err(|err| format!("read {}: {err}", new_path.display()))?;

        let patch_bytes = generate_delta(&base_bytes, &target_bytes);
        let patch_br = brotli_compress_bytes(&patch_bytes, brotli_quality, 24)?;

        let target_br_size = e
            .get("br")
            .and_then(|v| v.as_u64())
            .filter(|&b| b > 0)
            .unwrap_or(target_size);

        // Keep patch only when wire size is < 75% of full target wire size
        if (patch_br.len() as u64) * 4 >= target_br_size * 3 {
            skipped_not_smaller += 1;
            continue;
        }

        let rel_patch = format!("patches/{}-{}.wfdelta", &base_sha[..12], &target_sha[..12]);
        let patch_dest = out_stage.join(&rel_patch);
        let patch_br_dest = out_stage.join(format!("{rel_patch}.br"));
        atomic_write(&patch_dest, &patch_bytes)
            .map_err(|err| format!("write {}: {err}", patch_dest.display()))?;
        atomic_write(&patch_br_dest, &patch_br)
            .map_err(|err| format!("write {}: {err}", patch_br_dest.display()))?;

        total_target_wire += target_br_size;
        total_patch_wire += patch_br.len() as u64;

        patches.insert(
            target_sha.clone(),
            DeltaEntry {
                url: rel_patch,
                target_url: url.to_string(),
                base_sha1: hex_lower(&sha1_raw(&base_bytes)),
                base_size: *base_size,
                target_sha1: target_sha,
                target_size,
                patch_bytes: patch_bytes.len() as u64,
                patch_br_bytes: patch_br.len() as u64,
            },
        );
    }

    let manifest = serde_json::json!({
        "version": VERSION,
        "patches": patches,
    });
    let manifest_bytes =
        serde_json::to_vec_pretty(&manifest).map_err(|e| format!("serialize wasm-delta.json: {e}"))?;
    atomic_write(&out_stage.join("wasm-delta.json"), &manifest_bytes)
        .map_err(|e| format!("write wasm-delta.json: {e}"))?;

    Ok(StageDiffReport {
        version: VERSION,
        patches_created: patches.len(),
        skipped_unchanged,
        skipped_not_smaller,
        total_target_wire_bytes: total_target_wire,
        total_patch_wire_bytes: total_patch_wire,
        patches,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn binary_delta_roundtrip_handles_shifted_insertions_and_mutations() {
        let mut base = Vec::with_capacity(200_000);
        for i in 0..50_000u32 {
            base.extend_from_slice(&i.wrapping_mul(2654435761).to_le_bytes());
        }
        // Build v2 by inserting 128 new bytes in the middle and mutating a slice near the end
        let mut target = Vec::with_capacity(base.len() + 256);
        target.extend_from_slice(&base[..80_000]);
        target.extend_from_slice(&[0xABu8; 128]);
        target.extend_from_slice(&base[80_000..160_000]);
        target.extend_from_slice(b"WasmForge v2 hotfix!");
        target.extend_from_slice(&base[160_020..]);

        let patch = generate_delta(&base, &target);
        assert!(
            patch.len() < 2048,
            "expected tiny delta patch, got {} bytes",
            patch.len()
        );
        let rebuilt = apply_delta(&base, &patch).unwrap();
        assert_eq!(rebuilt, target);
    }
}
