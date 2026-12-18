//! WasmForge `WFDP` v1 binary delta patch decoder (`wasm32-unknown-unknown` & native Rust).
//! Zero external dependencies; compiles to a tiny (~15 KB) standalone WebAssembly module for browser Workers.

use core::slice;

pub const MAGIC: &[u8; 4] = b"WFDP";
pub const VERSION: u32 = 1;
pub const HEADER_SIZE: usize = 64;
pub const OP_COPY: u8 = 0x01;
pub const OP_INSERT: u8 = 0x02;

#[derive(Debug, PartialEq, Eq)]
pub enum DeltaError {
    BadHeader,
    UnsupportedVersion,
    BaseSizeMismatch,
    TruncatedPatch,
    CopyOutOfBounds,
    UnknownOpcode,
    TargetSizeMismatch,
}

/// Decodes a `WFDP` v1 patch against `base` into a newly allocated target `Vec<u8>`.
/// Caller verifies cryptographic target SHA-1 via WebCrypto (`crypto.subtle.digest('SHA-1', ...)`).
pub fn apply_wfdp(base: &[u8], patch: &[u8]) -> Result<Vec<u8>, DeltaError> {
    if patch.len() < HEADER_SIZE || &patch[0..4] != MAGIC {
        return Err(DeltaError::BadHeader);
    }
    let version = u32::from_le_bytes([patch[4], patch[5], patch[6], patch[7]]);
    if version != VERSION {
        return Err(DeltaError::UnsupportedVersion);
    }
    let base_size = u64::from_le_bytes(patch[8..16].try_into().unwrap()) as usize;
    let target_size = u64::from_le_bytes(patch[16..24].try_into().unwrap()) as usize;
    if base.len() != base_size {
        return Err(DeltaError::BaseSizeMismatch);
    }

    let mut out = Vec::with_capacity(target_size);
    let mut pos = HEADER_SIZE;
    while pos < patch.len() {
        let op = patch[pos];
        pos += 1;
        match op {
            OP_COPY => {
                if pos + 12 > patch.len() {
                    return Err(DeltaError::TruncatedPatch);
                }
                let offset = u64::from_le_bytes(patch[pos..pos + 8].try_into().unwrap()) as usize;
                let length = u32::from_le_bytes(patch[pos + 8..pos + 12].try_into().unwrap()) as usize;
                pos += 12;
                let end = offset.checked_add(length).ok_or(DeltaError::CopyOutOfBounds)?;
                if end > base.len() {
                    return Err(DeltaError::CopyOutOfBounds);
                }
                out.extend_from_slice(&base[offset..end]);
            }
            OP_INSERT => {
                if pos + 4 > patch.len() {
                    return Err(DeltaError::TruncatedPatch);
                }
                let length = u32::from_le_bytes(patch[pos..pos + 4].try_into().unwrap()) as usize;
                pos += 4;
                let end = pos.checked_add(length).ok_or(DeltaError::TruncatedPatch)?;
                if end > patch.len() {
                    return Err(DeltaError::TruncatedPatch);
                }
                out.extend_from_slice(&patch[pos..end]);
                pos = end;
            }
            _ => return Err(DeltaError::UnknownOpcode),
        }
    }
    if out.len() != target_size {
        return Err(DeltaError::TargetSizeMismatch);
    }
    Ok(out)
}

/// Extracts the target output size from a valid 64-byte `WFDP` header, or 0 on error.
#[no_mangle]
pub unsafe extern "C" fn wf_delta_target_size(patch_ptr: *const u8, patch_len: usize) -> usize {
    if patch_ptr.is_null() || patch_len < HEADER_SIZE {
        return 0;
    }
    let patch = slice::from_raw_parts(patch_ptr, patch_len);
    if &patch[0..4] != MAGIC {
        return 0;
    }
    u64::from_le_bytes(patch[16..24].try_into().unwrap()) as usize
}

/// Applies `WFDP` patch directly into caller-allocated `out_ptr[0..out_cap]`.
/// Returns bytes written on success, or negative error code on failure.
#[no_mangle]
pub unsafe extern "C" fn wf_delta_apply(
    base_ptr: *const u8,
    base_len: usize,
    patch_ptr: *const u8,
    patch_len: usize,
    out_ptr: *mut u8,
    out_cap: usize,
) -> isize {
    if base_ptr.is_null() || patch_ptr.is_null() || out_ptr.is_null() {
        return -1;
    }
    let base = slice::from_raw_parts(base_ptr, base_len);
    let patch = slice::from_raw_parts(patch_ptr, patch_len);
    match apply_wfdp(base, patch) {
        Ok(buf) if buf.len() <= out_cap => {
            core::ptr::copy_nonoverlapping(buf.as_ptr(), out_ptr, buf.len());
            buf.len() as isize
        }
        Ok(_) => -2,
        Err(_) => -3,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn decodes_copy_and_insert_opcodes() {
        let base = b"Hello WasmForge v1 World!";
        let target = b"Hello WasmForge v2 Delta World!";
        let mut patch = Vec::new();
        patch.extend_from_slice(MAGIC);
        patch.extend_from_slice(&VERSION.to_le_bytes());
        patch.extend_from_slice(&(base.len() as u64).to_le_bytes());
        patch.extend_from_slice(&(target.len() as u64).to_le_bytes());
        patch.extend_from_slice(&[0u8; 40]); // sha1 slots verified by host
        // COPY "Hello WasmForge v" (0..17)
        patch.push(OP_COPY);
        patch.extend_from_slice(&0u64.to_le_bytes());
        patch.extend_from_slice(&17u32.to_le_bytes());
        // INSERT "2 Delta"
        patch.push(OP_INSERT);
        patch.extend_from_slice(&7u32.to_le_bytes());
        patch.extend_from_slice(b"2 Delta");
        // COPY " World!" (18..25)
        patch.push(OP_COPY);
        patch.extend_from_slice(&18u64.to_le_bytes());
        patch.extend_from_slice(&7u32.to_le_bytes());

        let out = apply_wfdp(base, &patch).unwrap();
        assert_eq!(out, target);
    }
}
