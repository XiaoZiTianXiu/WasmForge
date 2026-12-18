//! Automated UE 5.9 IoStore (`.utoc` / `.ucas`) Boot Hot-Zone Relayout Engine.
//!
//! Physically reorders compressed blocks inside `.ucas` containers so boot-critical blocks
//! (identified from a real `serve --log-json` byte-range trace or static boot heuristics) sit
//! contiguously at offset 0 of the `.ucas` file, enabling browsers to stream-and-boot without
//! waiting for cold world data. Preserves exact `.ucas` byte length (compatible with UAT's
//! `-WasmRelayoutDir=` length check) and updates only the 40-bit physical block offsets inside `.utoc`.

use crate::util::atomic_write;
use serde::Serialize;
use std::collections::{HashMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};
use walkdir::WalkDir;

const TOC_MAGIC: &[u8; 16] = b"-==--==--==--==-";
const TOC_HEADER_SIZE: u32 = 144;
const BLOCK_ENTRY_SIZE: usize = 12;
const CONTAINER_FLAG_SIGNED: u8 = 1 << 2; // EIoContainerFlags::Signed

#[derive(Debug, Clone)]
struct TocBlock {
    offset: u64,
    compressed_size: u32,
    physical_span: u64,
}

#[derive(Debug)]
struct ParsedToc {
    blocks_byte_offset: usize,
    blocks: Vec<TocBlock>,
    first_block_offset: u64,
    partition_count: u32,
    is_signed: bool,
    toc_entry_count: u32,
    compression_block_size: u32,
    chunk_block_ranges: Vec<(usize, usize)>, // (first_block, last_block_inclusive) per TOC entry
}

fn read_u32_le(buf: &[u8], off: usize) -> u32 {
    u32::from_le_bytes(buf[off..off + 4].try_into().unwrap())
}

fn read_block_offset(entry: &[u8]) -> u64 {
    let mut tmp = [0u8; 8];
    tmp[..5].copy_from_slice(&entry[0..5]);
    u64::from_le_bytes(tmp) & ((1u64 << 40) - 1)
}

fn write_block_offset(entry: &mut [u8], new_offset: u64) {
    let masked = new_offset & ((1u64 << 40) - 1);
    let bytes = masked.to_le_bytes();
    entry[0..5].copy_from_slice(&bytes[0..5]);
}

fn read_block_compressed_size(entry: &[u8]) -> u32 {
    let w = read_u32_le(entry, 4);
    (w >> 8) & 0x00FF_FFFF
}

/// Parses a UE 5.9 `.utoc` file matching `Engine/Source/Runtime/Core/Internal/IO/IoStore.h`.
fn parse_utoc(toc_bytes: &[u8], ucas_len: u64) -> Result<ParsedToc, String> {
    if toc_bytes.len() < TOC_HEADER_SIZE as usize || &toc_bytes[0..16] != TOC_MAGIC {
        return Err("invalid .utoc header magic".to_string());
    }
    let version = toc_bytes[16];
    let header_size = read_u32_le(toc_bytes, 20);
    if header_size != TOC_HEADER_SIZE {
        return Err(format!(
            "unexpected .utoc TocHeaderSize {header_size} (expected {TOC_HEADER_SIZE})"
        ));
    }
    let toc_entry_count = read_u32_le(toc_bytes, 24);
    let block_count = read_u32_le(toc_bytes, 28);
    let block_entry_size = read_u32_le(toc_bytes, 32);
    if block_entry_size as usize != BLOCK_ENTRY_SIZE {
        return Err(format!(
            "unexpected .utoc TocCompressedBlockEntrySize {block_entry_size}"
        ));
    }
    let compression_block_size = read_u32_le(toc_bytes, 44).max(1);
    let partition_count = read_u32_le(toc_bytes, 52);
    let container_flags = toc_bytes[80];
    let is_signed = (container_flags & CONTAINER_FLAG_SIGNED) != 0;
    let perfect_hash_seeds_count = if version >= 4 {
        read_u32_le(toc_bytes, 84)
    } else {
        0
    };
    let chunks_without_ph_count = if version >= 5 {
        read_u32_le(toc_bytes, 96)
    } else {
        0
    };

    let chunk_ids_off = header_size as usize;
    let offset_lengths_off = chunk_ids_off + (toc_entry_count as usize) * 12;
    let ph_seeds_off = offset_lengths_off + (toc_entry_count as usize) * 10;
    let blocks_off = ph_seeds_off
        + (perfect_hash_seeds_count as usize) * 4
        + (chunks_without_ph_count as usize) * 4;
    let blocks_end = blocks_off + (block_count as usize) * BLOCK_ENTRY_SIZE;
    if blocks_end > toc_bytes.len() {
        return Err("truncated .utoc compression block table".to_string());
    }

    // Parse FIoOffsetAndLength (big-endian 5-byte offset + 5-byte length!) for static boot heuristic
    let mut chunk_block_ranges = Vec::with_capacity(toc_entry_count as usize);
    let bs = compression_block_size as u64;
    for i in 0..toc_entry_count as usize {
        let off_entry = &toc_bytes[offset_lengths_off + i * 10..offset_lengths_off + (i + 1) * 10];
        let mut o_be = [0u8; 8];
        o_be[3..8].copy_from_slice(&off_entry[0..5]);
        let logical_off = u64::from_be_bytes(o_be);
        let mut l_be = [0u8; 8];
        l_be[3..8].copy_from_slice(&off_entry[5..10]);
        let logical_len = u64::from_be_bytes(l_be);
        if logical_len > 0 {
            let first = (logical_off / bs) as usize;
            let last = ((logical_off + logical_len - 1) / bs) as usize;
            chunk_block_ranges.push((first, last.min(block_count.saturating_sub(1) as usize)));
        }
    }

    let mut blocks = Vec::with_capacity(block_count as usize);
    for idx in 0..block_count as usize {
        let slice = &toc_bytes[blocks_off + idx * BLOCK_ENTRY_SIZE..blocks_off + (idx + 1) * BLOCK_ENTRY_SIZE];
        blocks.push(TocBlock {
            offset: read_block_offset(slice),
            compressed_size: read_block_compressed_size(slice),
            physical_span: 0,
        });
    }

    // Sort indices by physical offset to compute exact physical slot spans (preserving alignment padding)
    let mut phys_order: Vec<usize> = (0..blocks.len()).collect();
    phys_order.sort_by_key(|&i| blocks[i].offset);
    let first_block_offset = phys_order.first().map(|&i| blocks[i].offset).unwrap_or(0);

    for pos in 0..phys_order.len() {
        let cur = phys_order[pos];
        let next_off = if pos + 1 < phys_order.len() {
            blocks[phys_order[pos + 1]].offset
        } else {
            ucas_len
        };
        if next_off < blocks[cur].offset + blocks[cur].compressed_size as u64 {
            return Err(format!(
                "overlapping or out-of-bounds block {} in .ucas (offset={}, comp={}, next={})",
                cur, blocks[cur].offset, blocks[cur].compressed_size, next_off
            ));
        }
        blocks[cur].physical_span = next_off - blocks[cur].offset;
    }

    Ok(ParsedToc {
        blocks_byte_offset: blocks_off,
        blocks,
        first_block_offset,
        partition_count,
        is_signed,
        toc_entry_count,
        compression_block_size,
        chunk_block_ranges,
    })
}

/// Reads a `serve --log-json` NDJSON file and returns per-container filename (`pakchunk0-Wasm.ucas`)
/// chronological byte ranges `(start, end_inclusive)`.
fn parse_trace_log(trace_path: &Path) -> Result<HashMap<String, Vec<(u64, u64)>>, String> {
    let text = fs::read_to_string(trace_path)
        .map_err(|e| format!("failed to read trace {}: {e}", trace_path.display()))?;
    let mut ranges: HashMap<String, Vec<(u64, u64)>> = HashMap::new();
    for line in text.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let Ok(val) = serde_json::from_str::<serde_json::Value>(trimmed) else {
            continue;
        };
        let Some(path_str) = val.get("path").and_then(|v| v.as_str()) else {
            continue;
        };
        if !path_str.ends_with(".ucas") {
            continue;
        }
        let file_name = path_str.rsplit('/').next().unwrap_or(path_str).to_string();
        if let Some(arr) = val.get("range").and_then(|v| v.as_array()) {
            if arr.len() == 2 {
                if let (Some(s), Some(e)) = (arr[0].as_u64(), arr[1].as_u64()) {
                    ranges.entry(file_name).or_default().push((s, e));
                }
            }
        }
    }
    Ok(ranges)
}

#[derive(Debug, Serialize)]
pub struct RelayoutContainerReport {
    pub container: String,
    pub total_blocks: usize,
    pub hot_blocks: usize,
    pub hot_bytes: u64,
    pub total_bytes: u64,
    pub skipped_reason: Option<String>,
}

#[derive(Debug, Serialize)]
pub struct RelayoutReport {
    pub containers_processed: usize,
    pub containers_relaid: usize,
    pub out_dir: String,
    pub containers: Vec<RelayoutContainerReport>,
}

/// Reorders a single `.ucas` + `.utoc` pair, writing both to `out_dir`.
pub fn relayout_container(
    ucas_path: &Path,
    trace_ranges: Option<&[(u64, u64)]>,
    out_dir: &Path,
) -> Result<RelayoutContainerReport, String> {
    let container_name = ucas_path
        .file_name()
        .and_then(|s| s.to_str())
        .ok_or_else(|| "invalid .ucas filename".to_string())?
        .to_string();
    let utoc_path = ucas_path.with_extension("utoc");
    if !utoc_path.is_file() {
        return Err(format!("missing companion .utoc for {}", ucas_path.display()));
    }

    let ucas_bytes =
        fs::read(ucas_path).map_err(|e| format!("read {}: {e}", ucas_path.display()))?;
    let mut toc_bytes =
        fs::read(&utoc_path).map_err(|e| format!("read {}: {e}", utoc_path.display()))?;
    let parsed = parse_utoc(&toc_bytes, ucas_bytes.len() as u64)?;

    if parsed.is_signed {
        return Ok(RelayoutContainerReport {
            container: container_name,
            total_blocks: parsed.blocks.len(),
            hot_blocks: 0,
            hot_bytes: 0,
            total_bytes: ucas_bytes.len() as u64,
            skipped_reason: Some("signed container cannot be reordered without re-signing".to_string()),
        });
    }
    if parsed.partition_count > 1 {
        return Ok(RelayoutContainerReport {
            container: container_name,
            total_blocks: parsed.blocks.len(),
            hot_blocks: 0,
            hot_bytes: 0,
            total_bytes: ucas_bytes.len() as u64,
            skipped_reason: Some("multi-partition container skipped".to_string()),
        });
    }
    if parsed.blocks.is_empty() {
        return Ok(RelayoutContainerReport {
            container: container_name,
            total_blocks: 0,
            hot_blocks: 0,
            hot_bytes: 0,
            total_bytes: ucas_bytes.len() as u64,
            skipped_reason: Some("container has 0 blocks".to_string()),
        });
    }

    // Build hot block list in exact priority order
    let mut hot_order: Vec<usize> = Vec::new();
    let mut hot_set: HashSet<usize> = HashSet::new();

    if let Some(ranges) = trace_ranges {
        // Map each traced physical range to overlapping blocks in chronological order
        let mut by_off: Vec<usize> = (0..parsed.blocks.len()).collect();
        by_off.sort_by_key(|&i| parsed.blocks[i].offset);
        for &(r_start, r_end) in ranges {
            // Binary search first block whose end > r_start
            let pos = by_off.partition_point(|&i| {
                parsed.blocks[i].offset + parsed.blocks[i].physical_span <= r_start
            });
            for &idx in &by_off[pos..] {
                let b = &parsed.blocks[idx];
                if b.offset > r_end {
                    break;
                }
                if hot_set.insert(idx) {
                    hot_order.push(idx);
                }
            }
        }
    } else {
        // Static boot heuristic: promote small metadata/header chunks (<= 2 blocks) first
        let mut small_chunks: Vec<(usize, usize)> = parsed
            .chunk_block_ranges
            .iter()
            .copied()
            .filter(|(a, b)| b >= a && (b - a) <= 2)
            .collect();
        small_chunks.truncate((parsed.toc_entry_count as usize / 4).max(32));
        for (a, b) in small_chunks {
            for idx in a..=b {
                if idx < parsed.blocks.len() && hot_set.insert(idx) {
                    hot_order.push(idx);
                }
            }
        }
    }

    // Remaining cold blocks stay in their original physical order (minimizing diff churn)
    let mut cold_order: Vec<usize> = (0..parsed.blocks.len())
        .filter(|i| !hot_set.contains(i))
        .collect();
    cold_order.sort_by_key(|&i| parsed.blocks[i].offset);

    let mut new_ucas = Vec::with_capacity(ucas_bytes.len());
    // Preserve any leading container prefix before first block
    if parsed.first_block_offset > 0 {
        new_ucas.extend_from_slice(&ucas_bytes[..parsed.first_block_offset as usize]);
    }

    let mut hot_bytes = 0u64;
    for &idx in hot_order.iter().chain(cold_order.iter()) {
        let b = &parsed.blocks[idx];
        let new_off = new_ucas.len() as u64;
        let src_start = b.offset as usize;
        let src_end = (b.offset + b.physical_span) as usize;
        new_ucas.extend_from_slice(&ucas_bytes[src_start..src_end]);
        if hot_set.contains(&idx) {
            hot_bytes += b.physical_span;
        }
        let toc_slot = parsed.blocks_byte_offset + idx * BLOCK_ENTRY_SIZE;
        write_block_offset(&mut toc_bytes[toc_slot..toc_slot + BLOCK_ENTRY_SIZE], new_off);
    }

    if new_ucas.len() != ucas_bytes.len() {
        return Err(format!(
            "internal relayout length invariant broken ({} != {})",
            new_ucas.len(),
            ucas_bytes.len()
        ));
    }

    let _ = parsed.compression_block_size;
    fs::create_dir_all(out_dir).map_err(|e| format!("create {}: {e}", out_dir.display()))?;
    atomic_write(&out_dir.join(&container_name), &new_ucas)
        .map_err(|e| format!("write relaid .ucas: {e}"))?;
    let utoc_name = utoc_path.file_name().unwrap();
    atomic_write(&out_dir.join(utoc_name), &toc_bytes)
        .map_err(|e| format!("write relaid .utoc: {e}"))?;

    Ok(RelayoutContainerReport {
        container: container_name,
        total_blocks: parsed.blocks.len(),
        hot_blocks: hot_order.len(),
        hot_bytes,
        total_bytes: ucas_bytes.len() as u64,
        skipped_reason: None,
    })
}

/// Reorders all eligible `.ucas` containers under `stage` and writes relaid pairs into `out_dir`
/// ready for `RunUAT ... -WasmRelayoutDir=<out_dir>`.
pub fn relayout_stage(
    stage: &Path,
    trace_log: Option<&Path>,
    out_dir: &Path,
) -> Result<RelayoutReport, String> {
    let trace_map = match trace_log {
        Some(p) => Some(parse_trace_log(p)?),
        None => None,
    };

    let mut ucas_files: Vec<PathBuf> = WalkDir::new(stage)
        .follow_links(false)
        .into_iter()
        .filter_map(|e| e.ok())
        .filter(|e| e.file_type().is_file())
        .map(|e| e.into_path())
        .filter(|p| {
            p.extension()
                .and_then(|e| e.to_str())
                .map(|e| e.eq_ignore_ascii_case("ucas"))
                .unwrap_or(false)
        })
        .collect();
    ucas_files.sort();

    let mut reports = Vec::new();
    let mut relaid = 0usize;
    for ucas in &ucas_files {
        let name = ucas.file_name().and_then(|s| s.to_str()).unwrap_or("");
        let ranges = trace_map
            .as_ref()
            .and_then(|m| m.get(name))
            .map(|v| v.as_slice());
        // If a trace log was supplied, only reorder containers actually touched in the trace
        if trace_map.is_some() && ranges.is_none() {
            continue;
        }
        let rep = relayout_container(ucas, ranges, out_dir)?;
        if rep.skipped_reason.is_none() {
            relaid += 1;
        }
        reports.push(rep);
    }

    Ok(RelayoutReport {
        containers_processed: reports.len(),
        containers_relaid: relaid,
        out_dir: out_dir.display().to_string(),
        containers: reports,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn relayout_moves_hot_blocks_to_front_and_preserves_exact_ucas_bytes() {
        let dir = std::env::temp_dir().join(format!("wasmforge_relayout_test_{}", std::process::id()));
        let out = dir.join("Relaid");
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();

        // Build a synthetic 3-block UE 5.9 .utoc + .ucas (each block 64 bytes)
        let block0 = [0x11u8; 64];
        let block1 = [0x22u8; 64];
        let block2 = [0x33u8; 64];
        let mut ucas = Vec::new();
        ucas.extend_from_slice(&block0);
        ucas.extend_from_slice(&block1);
        ucas.extend_from_slice(&block2);
        let ucas_path = dir.join("pakchunk0-Wasm.ucas");
        fs::write(&ucas_path, &ucas).unwrap();

        let mut utoc = vec![0u8; 144];
        utoc[0..16].copy_from_slice(TOC_MAGIC);
        utoc[16] = 8; // EIoStoreTocVersion::ReplaceIoChunkHashWithIoHash
        utoc[20..24].copy_from_slice(&144u32.to_le_bytes()); // TocHeaderSize
        utoc[24..28].copy_from_slice(&0u32.to_le_bytes()); // TocEntryCount
        utoc[28..32].copy_from_slice(&3u32.to_le_bytes()); // TocCompressedBlockEntryCount
        utoc[32..36].copy_from_slice(&12u32.to_le_bytes()); // TocCompressedBlockEntrySize
        utoc[44..48].copy_from_slice(&65536u32.to_le_bytes()); // CompressionBlockSize
        utoc[52..56].copy_from_slice(&1u32.to_le_bytes()); // PartitionCount
        for idx in 0..3u64 {
            let mut entry = [0u8; 12];
            write_block_offset(&mut entry, idx * 64);
            let b4 = entry[4] as u32;
            let comp_word: u32 = 64u32 << 8;
            entry[4..8].copy_from_slice(&(b4 | comp_word).to_le_bytes());
            entry[8..12].copy_from_slice(&64u32.to_le_bytes());
            utoc.extend_from_slice(&entry);
        }
        fs::write(dir.join("pakchunk0-Wasm.utoc"), &utoc).unwrap();

        // Mark block 2 (offset 128..191) as hot in boot trace
        let rep = relayout_container(&ucas_path, Some(&[(128, 191)]), &out).unwrap();
        assert_eq!(rep.hot_blocks, 1);
        assert_eq!(rep.total_bytes, 192);

        let new_ucas = fs::read(out.join("pakchunk0-Wasm.ucas")).unwrap();
        assert_eq!(new_ucas.len(), 192);
        // Block 2 should now be at byte 0!
        assert_eq!(&new_ucas[0..64], &block2);
        assert_eq!(&new_ucas[64..128], &block0);
        assert_eq!(&new_ucas[128..192], &block1);

        let new_utoc = fs::read(out.join("pakchunk0-Wasm.utoc")).unwrap();
        let parsed = parse_utoc(&new_utoc, new_ucas.len() as u64).unwrap();
        assert_eq!(parsed.blocks[2].offset, 0);
        assert_eq!(parsed.blocks[0].offset, 64);
        assert_eq!(parsed.blocks[1].offset, 128);

        let _ = fs::remove_dir_all(&dir);
    }
}
