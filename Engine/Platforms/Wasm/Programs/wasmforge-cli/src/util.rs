//! Shared utilities: SHA-1, WebAssembly code-section hashing, MIME lookup, atomic file writes,
//! UAT one-entry-per-line JSON serialization, and cross-platform browser launch.

use sha1::{Digest, Sha1};
use std::fs;
use std::io::{self, Read};
use std::path::{Component, Path, PathBuf};

/// Computes lowercase hex SHA-1 of an in-memory byte slice.
pub fn sha1_hex(bytes: &[u8]) -> String {
    let mut hasher = Sha1::new();
    hasher.update(bytes);
    hex_lower(&hasher.finalize())
}

/// Streams a file and returns `(size_bytes, sha1_hex)` without loading huge containers all at once.
pub fn file_size_and_sha1(path: &Path) -> io::Result<(u64, String)> {
    let mut file = fs::File::open(path)?;
    let mut hasher = Sha1::new();
    let mut buf = vec![0u8; 256 * 1024];
    let mut total = 0u64;
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
        total += n as u64;
    }
    Ok((total, hex_lower(&hasher.finalize())))
}

pub fn hex_lower(bytes: &[u8]) -> String {
    const LUT: &[u8; 16] = b"0123456789abcdef";
    let mut out = String::with_capacity(bytes.len() * 2);
    for &b in bytes {
        out.push(LUT[(b >> 4) as usize] as char);
        out.push(LUT[(b & 0x0f) as usize] as char);
    }
    out
}

/// Decodes an unsigned LEB128 integer from `data` starting at `pos`.
fn read_leb128(data: &[u8], mut pos: usize) -> Result<(usize, usize), String> {
    let mut value: usize = 0;
    let mut shift: u32 = 0;
    loop {
        let byte = *data
            .get(pos)
            .ok_or_else(|| "unexpected EOF reading LEB128 in WebAssembly binary".to_string())?;
        pos += 1;
        value |= ((byte & 0x7f) as usize)
            .checked_shl(shift)
            .ok_or_else(|| "LEB128 overflow in WebAssembly binary".to_string())?;
        shift += 7;
        if byte < 0x80 {
            return Ok((value, pos));
        }
    }
}

/// Computes the exact WasmForge/UE 5.9 `code_hash` of a `.wasm` binary:
/// SHA-1 over every section EXCEPT section 0 (custom) and section 11 (data),
/// matching `WasmPlatform.Automation.cs:CodeHashOf` and `prewarm_pack.py:code_hash`.
pub fn wasm_code_hash(path: &Path) -> Result<String, String> {
    let data = fs::read(path).map_err(|e| format!("failed to read {}: {}", path.display(), e))?;
    wasm_code_hash_bytes(&data)
}

pub fn wasm_code_hash_bytes(data: &[u8]) -> Result<String, String> {
    if data.len() < 8 || &data[0..4] != b"\0asm" {
        return Err("not a valid WebAssembly binary (missing \\0asm magic)".to_string());
    }
    let mut hasher = Sha1::new();
    let mut pos = 8usize;
    while pos < data.len() {
        let section = data[pos];
        let (size, start) = read_leb128(data, pos + 1)?;
        let end = start
            .checked_add(size)
            .ok_or_else(|| "WebAssembly section size overflow".to_string())?;
        if end > data.len() {
            return Err("truncated WebAssembly section".to_string());
        }
        if section != 0 && section != 11 {
            hasher.update([section]);
            hasher.update(&data[start..end]);
        }
        pos = end;
    }
    Ok(hex_lower(&hasher.finalize()))
}

/// Formats a JSON array with one compact object per line, matching UAT's `wasm-manifest.json`
/// and `wasm-cache.json` formatting.
pub fn format_uat_json_array(items: &[serde_json::Value]) -> Result<String, serde_json::Error> {
    let mut out = String::from("[\n");
    for (idx, item) in items.iter().enumerate() {
        out.push_str("  ");
        out.push_str(&serde_json::to_string(item)?);
        if idx + 1 < items.len() {
            out.push(',');
        }
        out.push('\n');
    }
    out.push_str("]\n");
    Ok(out)
}

/// Atomically replaces `dest` via a sibling `.tmp` file.
pub fn atomic_write(dest: &Path, bytes: &[u8]) -> io::Result<()> {
    if let Some(parent) = dest.parent() {
        fs::create_dir_all(parent)?;
    }
    let file_name = dest
        .file_name()
        .map(|s| s.to_string_lossy().to_string())
        .unwrap_or_else(|| "file".to_string());
    let tmp = dest.with_file_name(format!(".{}.{}.tmp", file_name, std::process::id()));
    fs::write(&tmp, bytes)?;
    // On Windows fs::rename fails if dest exists in some older APIs, though Rust std uses
    // MoveFileExW(MOVEFILE_REPLACE_EXISTING). Fallback remove+rename if needed.
    if let Err(err) = fs::rename(&tmp, dest) {
        if dest.exists() {
            let _ = fs::remove_file(dest);
            if let Err(err2) = fs::rename(&tmp, dest) {
                let _ = fs::remove_file(&tmp);
                return Err(err2);
            }
        } else {
            let _ = fs::remove_file(&tmp);
            return Err(err);
        }
    }
    Ok(())
}

/// Normalizes a relative URL path (no traversal, no dotfiles, no `.br`).
pub fn sanitize_url_path(raw: &str) -> Option<PathBuf> {
    let decoded = percent_decode(raw)?;
    let trimmed = decoded.trim_start_matches('/');
    let mut out = PathBuf::new();
    for seg in trimmed.split('/') {
        if seg.is_empty() || seg == "." {
            continue;
        }
        if seg == ".." || seg.starts_with('.') || seg.contains('\\') || seg.contains('\0') {
            return None;
        }
        out.push(seg);
    }
    for comp in out.components() {
        if !matches!(comp, Component::Normal(_)) {
            return None;
        }
    }
    Some(out)
}

fn percent_decode(input: &str) -> Option<String> {
    let bytes = input.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'%' {
            if i + 2 >= bytes.len() {
                return None;
            }
            let hi = hex_val(bytes[i + 1])?;
            let lo = hex_val(bytes[i + 2])?;
            out.push((hi << 4) | lo);
            i += 3;
        } else {
            out.push(bytes[i]);
            i += 1;
        }
    }
    String::from_utf8(out).ok()
}

fn hex_val(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

/// Standard MIME types for UE 5.9 Wasm staged web assets.
pub fn mime_type(path: &Path) -> &'static str {
    match path
        .extension()
        .and_then(|e| e.to_str())
        .map(|s| s.to_ascii_lowercase())
        .as_deref()
    {
        Some("wasm") => "application/wasm",
        Some("js") | Some("mjs") => "text/javascript; charset=utf-8",
        Some("json") => "application/json",
        Some("webmanifest") => "application/manifest+json",
        Some("html") | Some("htm") => "text/html; charset=utf-8",
        Some("css") => "text/css; charset=utf-8",
        Some("png") => "image/png",
        Some("jpg") | Some("jpeg") => "image/jpeg",
        Some("gif") => "image/gif",
        Some("webp") => "image/webp",
        Some("ico") => "image/x-icon",
        Some("svg") => "image/svg+xml",
        Some("woff2") => "font/woff2",
        Some("wgsl") | Some("txt") => "text/plain; charset=utf-8",
        _ => "application/octet-stream",
    }
}

/// Converts a Path relative to `root` into a forward-slash URL string.
pub fn rel_url(root: &Path, path: &Path) -> Option<String> {
    let rel = path.strip_prefix(root).ok()?;
    let mut parts = Vec::new();
    for comp in rel.components() {
        if let Component::Normal(os) = comp {
            parts.push(os.to_string_lossy().into_owned());
        }
    }
    Some(parts.join("/"))
}

/// Launches the system default browser on `url` without external crate dependencies.
pub fn open_browser(url: &str) {
    #[cfg(target_os = "windows")]
    {
        let _ = std::process::Command::new("cmd")
            .args(["/C", "start", "", url])
            .spawn();
    }
    #[cfg(target_os = "macos")]
    {
        let _ = std::process::Command::new("open").arg(url).spawn();
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        let _ = std::process::Command::new("xdg-open").arg(url).spawn();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn wasm_code_hash_skips_custom_and_data_sections() {
        // Minimal valid wasm: header + type section (id=1, body=[0x00]) + custom section (id=0, body=[0xaa]) + data section (id=11, body=[0xbb])
        let base = [0x00, b'a', b's', b'm', 0x01, 0x00, 0x00, 0x00, 1, 1, 0x00];
        let mut with_custom_and_data = base.to_vec();
        with_custom_and_data.extend_from_slice(&[0, 1, 0xaa, 11, 1, 0xbb]);
        assert_eq!(
            wasm_code_hash_bytes(&base).unwrap(),
            wasm_code_hash_bytes(&with_custom_and_data).unwrap()
        );
    }

    #[test]
    fn sanitize_blocks_traversal_and_dotfiles() {
        assert!(sanitize_url_path("/../etc/passwd").is_none());
        assert!(sanitize_url_path("/%2e%2e/secret").is_none());
        assert!(sanitize_url_path("/.env").is_none());
        assert_eq!(
            sanitize_url_path("/Lyra/Binaries/Wasm/LyraGame.wasm").unwrap(),
            PathBuf::from("Lyra/Binaries/Wasm/LyraGame.wasm")
        );
    }
}
