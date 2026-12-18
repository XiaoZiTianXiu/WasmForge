//! High-concurrency Tokio HTTP/1.1 local server for staged UE 5.9 Wasm builds.
//!
//! Full parity with `serve.py` + `WasmPrewarmCapture.py` with zero Python dependency:
//! - Mandatory COOP/COEP/CORP cross-origin isolation headers
//! - Transparent `.br` sidecar negotiation (refuses raw `.br` & dotfiles)
//! - Single byte ranges (`Range: bytes=a-b` -> `206 Partial Content`, bad ranges -> `416`)
//! - Strict stage allowlist (unless `--serve-any-file`) & DNS rebinding `Host` guard
//! - `/__ue/session` SSE keepalive + `--exit-after-session` auto-shutdown
//! - Optional `POST /__wasmforge/prewarm-save` native Rust prewarm packer & project writeback

use crate::prewarm::{process_capture_bytes, PackOptions};
use crate::util::{mime_type, open_browser, sanitize_url_path};
use std::collections::{HashMap, HashSet};
use std::fs;
use std::io::SeekFrom;
use std::net::{IpAddr, SocketAddr};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use tokio::fs::File;
use tokio::io::{AsyncReadExt, AsyncSeekExt, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::Notify;

pub const PREWARM_UPLOAD_PATH: &str = "/__wasmforge/prewarm-save";
pub const EDITOR_CAMERA_PATH: &str = "/__wasmforge/editor-camera";
pub const EDITOR_CAMERA_STREAM_PATH: &str = "/__wasmforge/editor-camera/stream";
const MAX_CAPTURE_BYTES: usize = 64 * 1024 * 1024;
const MAX_CAMERA_BYTES: usize = 4096;
const MAX_HEADER_BYTES: usize = 64 * 1024;

const PAGE_ROOT_NAMES: &[&str] = &["_headers", "NOTICES.txt", "UECommandLine.txt"];
const PAGE_ROOT_EXTS: &[&str] = &[
    "html", "js", "mjs", "json", "css", "png", "jpg", "jpeg", "gif", "webp", "svg", "ico",
    "webmanifest", "wasm", "woff2",
];

#[derive(Debug, Clone)]
pub struct PrewarmConfig {
    pub project_dir: Option<PathBuf>,
    pub out_dir: Option<PathBuf>,
    pub pack_opts: PackOptions,
    pub auto_exit: bool,
}

#[derive(Debug, Clone)]
pub struct ServeConfig {
    pub root: PathBuf,
    pub bind: String,
    pub port: u16,
    pub port_tries: u16,
    pub open_page: Option<String>,
    pub exit_after_session_s: Option<f64>,
    pub serve_any_file: bool,
    pub immutable: bool,
    pub allow_hosts: Vec<String>,
    pub log_json: Option<PathBuf>,
    pub prewarm: Option<PrewarmConfig>,
}

struct SessionTracker {
    active: AtomicUsize,
    ever_connected: AtomicBool,
    last_closed: Mutex<Option<Instant>>,
    hold_until: Mutex<Option<Instant>>,
    server_id: String,
}

impl SessionTracker {
    fn new() -> Self {
        let nanos = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map(|d| d.as_nanos())
            .unwrap_or(0);
        Self {
            active: AtomicUsize::new(0),
            ever_connected: AtomicBool::new(false),
            last_closed: Mutex::new(None),
            hold_until: Mutex::new(None),
            server_id: format!("wf-{}-{:x}", std::process::id(), nanos),
        }
    }

    fn connect(&self) {
        self.ever_connected.store(true, Ordering::SeqCst);
        self.active.fetch_add(1, Ordering::SeqCst);
        *self.last_closed.lock().unwrap() = None;
    }

    fn disconnect(&self) {
        if self.active.fetch_sub(1, Ordering::SeqCst) == 1 {
            *self.last_closed.lock().unwrap() = Some(Instant::now());
        }
    }

    fn hold(&self, secs: u64) {
        *self.hold_until.lock().unwrap() = Some(Instant::now() + Duration::from_secs(secs));
    }

    fn expired(&self, grace_s: f64) -> bool {
        if !self.ever_connected.load(Ordering::SeqCst) {
            return false;
        }
        if self.active.load(Ordering::SeqCst) > 0 {
            return false;
        }
        if let Some(until) = *self.hold_until.lock().unwrap() {
            if Instant::now() < until {
                return false;
            }
        }
        if let Some(closed_at) = *self.last_closed.lock().unwrap() {
            return closed_at.elapsed().as_secs_f64() >= grace_s;
        }
        false
    }
}

struct ServerState {
    root: PathBuf,
    bind: String,
    port: u16,
    serve_any_file: bool,
    immutable: bool,
    allow_hosts: HashSet<String>,
    sessions: Option<SessionTracker>,
    log_json: Option<Mutex<fs::File>>,
    prewarm: Option<PrewarmConfig>,
    prewarm_lock: Mutex<()>,
    editor_camera: Mutex<Option<(u64, String)>>,
    editor_camera_notify: Notify,
    shutdown: Notify,
}

impl ServerState {
    fn is_host_allowed(&self, host_header: &str) -> bool {
        let host_no_port = strip_host_port(host_header).to_ascii_lowercase();
        let trimmed = host_no_port.trim_end_matches('.');
        if trimmed == "localhost"
            || trimmed == "127.0.0.1"
            || trimmed == "::1"
            || self.allow_hosts.contains(trimmed)
        {
            return true;
        }
        if trimmed.parse::<IpAddr>().is_ok() {
            return true;
        }
        if let Ok(hn) = std::env::var("COMPUTERNAME").or_else(|_| std::env::var("HOSTNAME")) {
            if hn.eq_ignore_ascii_case(trimmed) {
                return true;
            }
        }
        false
    }

    fn is_path_allowed(&self, rel: &Path) -> bool {
        if self.serve_any_file {
            return true;
        }
        // If not a staged build (no wasm-manifest.json and no wasm-cache.json), allow files under root
        let has_manifest = self.root.join("wasm-manifest.json").is_file();
        let has_cache = self.root.join("wasm-cache.json").is_file();
        if !has_manifest && !has_cache {
            return true;
        }
        // Root-level page files
        if rel.parent().map(|p| p.as_os_str().is_empty()).unwrap_or(true) {
            if let Some(name) = rel.file_name().and_then(|s| s.to_str()) {
                if PAGE_ROOT_NAMES.iter().any(|n| n.eq_ignore_ascii_case(name)) {
                    return true;
                }
                if let Some(ext) = rel.extension().and_then(|e| e.to_str()) {
                    if PAGE_ROOT_EXTS.iter().any(|e| e.eq_ignore_ascii_case(ext)) {
                        return true;
                    }
                }
            }
        }
        let rel_str = rel
            .components()
            .map(|c| c.as_os_str().to_string_lossy().into_owned())
            .collect::<Vec<_>>()
            .join("/");
        // Check against wasm-cache.json & wasm-manifest.json (re-read cheaply so newly installed prewarm packs serve immediately)
        for list_name in ["wasm-cache.json", "wasm-manifest.json"] {
            if let Ok(text) = fs::read_to_string(self.root.join(list_name)) {
                if let Ok(serde_json::Value::Array(arr)) = serde_json::from_str(&text) {
                    for entry in arr {
                        if entry.get("url").and_then(|v| v.as_str()) == Some(rel_str.as_str()) {
                            return true;
                        }
                        for key in ["body", "tail"] {
                            if entry.get(key).and_then(|v| v.as_str()) == Some(rel_str.as_str()) {
                                return true;
                            }
                        }
                        if let Some(parts) = entry.get("parts").and_then(|v| v.as_array()) {
                            for p in parts {
                                if p.get("url").and_then(|v| v.as_str()) == Some(rel_str.as_str()) {
                                    return true;
                                }
                            }
                        }
                    }
                }
            }
        }
        // Allow WasmForge binary delta patches listed in wasm-delta.json
        if rel_str.starts_with("patches/") && rel_str.ends_with(".wfdelta") {
            if let Ok(text) = fs::read_to_string(self.root.join("wasm-delta.json")) {
                if text.contains(&rel_str) {
                    return true;
                }
            }
        }
        // Allow game binaries when kill switch {"sw":"off"} is active
        if rel_str.contains("/Binaries/Wasm/")
            && (rel_str.ends_with(".js") || rel_str.ends_with(".wasm"))
        {
            return true;
        }
        false
    }
}

fn strip_host_port(host: &str) -> &str {
    let h = host.trim();
    if let Some(rest) = h.strip_prefix('[') {
        if let Some(end) = rest.find(']') {
            return &rest[..end];
        }
    }
    if let Some((name, _port)) = h.rsplit_once(':') {
        if !name.contains(':') {
            return name;
        }
    }
    h
}

/// Binds the server socket (respecting `--port-tries`) and runs until Ctrl+C, session expiry,
/// or prewarm `--auto-exit`.
pub async fn run_server(cfg: ServeConfig) -> Result<(), String> {
    let root = fs::canonicalize(&cfg.root)
        .map_err(|e| format!("invalid root {}: {e}", cfg.root.display()))?;
    let listener = bind_with_retries(&cfg.bind, cfg.port, cfg.port_tries).await?;
    let local_addr = listener
        .local_addr()
        .map_err(|e| format!("failed to query local_addr: {e}"))?;
    let port = local_addr.port();

    let mut allow_hosts: HashSet<String> = cfg
        .allow_hosts
        .iter()
        .map(|h| h.trim().to_ascii_lowercase().trim_end_matches('.').to_string())
        .filter(|h| !h.is_empty())
        .collect();
    allow_hosts.insert(cfg.bind.to_ascii_lowercase());

    let log_json_file = match &cfg.log_json {
        Some(p) => {
            if let Some(parent) = p.parent() {
                if !parent.as_os_str().is_empty() {
                    let _ = fs::create_dir_all(parent);
                }
            }
            let f = fs::OpenOptions::new()
                .create(true)
                .append(true)
                .open(p)
                .map_err(|e| format!("failed to open --log-json {}: {e}", p.display()))?;
            Some(Mutex::new(f))
        }
        None => None,
    };

    let state = Arc::new(ServerState {
        root: root.clone(),
        bind: cfg.bind.clone(),
        port,
        serve_any_file: cfg.serve_any_file,
        immutable: cfg.immutable,
        allow_hosts,
        sessions: cfg.exit_after_session_s.map(|_| SessionTracker::new()),
        log_json: log_json_file,
        prewarm: cfg.prewarm.clone(),
        prewarm_lock: Mutex::new(()),
        editor_camera: Mutex::new(None),
        editor_camera_notify: Notify::new(),
        shutdown: Notify::new(),
    });

    let display_host = if cfg.bind.is_empty() || cfg.bind == "0.0.0.0" {
        "127.0.0.1"
    } else {
        cfg.bind.as_str()
    };
    println!(
        "wasmforge-cli serve: http://{display_host}:{port}/ from {}",
        root.display()
    );

    if let Some(ref open_rel) = cfg.open_page {
        let url = format!("http://{display_host}:{port}/{}", open_rel.trim_start_matches('/'));
        println!("wasmforge-cli serve: opening {url}");
        let url_clone = url.clone();
        tokio::spawn(async move {
            tokio::time::sleep(Duration::from_millis(200)).await;
            open_browser(&url_clone);
        });
    }

    if let Some(grace) = cfg.exit_after_session_s {
        let st = Arc::clone(&state);
        tokio::spawn(async move {
            loop {
                tokio::time::sleep(Duration::from_millis(250)).await;
                if let Some(ref sess) = st.sessions {
                    if sess.expired(grace.max(0.0)) {
                        println!("wasmforge-cli serve: tab closed {grace}s ago; stopping");
                        st.shutdown.notify_waiters();
                        break;
                    }
                }
            }
        });
    }

    run_accept_loop(listener, state).await
}

/// Internal entry point that binds onto an already-created TcpListener (used by unit/integration tests).
#[cfg(test)]
pub async fn run_server_on_listener(
    listener: TcpListener,
    cfg: ServeConfig,
    external_shutdown: Arc<Notify>,
) -> Result<(), String> {
    let root = fs::canonicalize(&cfg.root)
        .map_err(|e| format!("invalid root {}: {e}", cfg.root.display()))?;
    let port = listener
        .local_addr()
        .map_err(|e| format!("local_addr: {e}"))?
        .port();
    let state = Arc::new(ServerState {
        root,
        bind: cfg.bind,
        port,
        serve_any_file: cfg.serve_any_file,
        immutable: cfg.immutable,
        allow_hosts: HashSet::new(),
        sessions: cfg.exit_after_session_s.map(|_| SessionTracker::new()),
        log_json: None,
        prewarm: cfg.prewarm,
        prewarm_lock: Mutex::new(()),
        editor_camera: Mutex::new(None),
        editor_camera_notify: Notify::new(),
        shutdown: Notify::new(),
    });
    let st_shut = Arc::clone(&state);
    tokio::spawn(async move {
        external_shutdown.notified().await;
        st_shut.shutdown.notify_waiters();
    });
    run_accept_loop(listener, state).await
}

async fn bind_with_retries(bind: &str, port: u16, tries: u16) -> Result<TcpListener, String> {
    if port != 0 {
        let count = tries.max(1);
        for offset in 0..count {
            let candidate = port.saturating_add(offset);
            if let Ok(l) = TcpListener::bind((bind, candidate)).await {
                return Ok(l);
            }
        }
    }
    TcpListener::bind((bind, 0u16))
        .await
        .map_err(|e| format!("failed to bind {bind}: {e}"))
}

async fn run_accept_loop(listener: TcpListener, state: Arc<ServerState>) -> Result<(), String> {
    loop {
        tokio::select! {
            _ = state.shutdown.notified() => {
                return Ok(());
            }
            _ = tokio::signal::ctrl_c() => {
                return Ok(());
            }
            accepted = listener.accept() => {
                let (stream, peer) = match accepted {
                    Ok(v) => v,
                    Err(_) => continue,
                };
                let st = Arc::clone(&state);
                tokio::spawn(async move {
                    let _ = handle_connection(stream, peer, st).await;
                });
            }
        }
    }
}

struct ParsedRequest {
    method: String,
    target: String,
    headers: HashMap<String, String>,
    body: Vec<u8>,
}

async fn read_request(stream: &mut TcpStream) -> Option<Result<ParsedRequest, (u16, &'static str)>> {
    let mut buf = Vec::with_capacity(4096);
    let mut tmp = [0u8; 4096];
    let header_end = loop {
        if let Some(pos) = find_header_end(&buf) {
            break pos;
        }
        if buf.len() > MAX_HEADER_BYTES {
            return Some(Err((431, "Request Header Fields Too Large")));
        }
        let n = match tokio::time::timeout(Duration::from_secs(30), stream.read(&mut tmp)).await {
            Ok(Ok(0)) => return None,
            Ok(Ok(n)) => n,
            _ => return None,
        };
        buf.extend_from_slice(&tmp[..n]);
    };

    let head_str = match std::str::from_utf8(&buf[..header_end]) {
        Ok(s) => s,
        Err(_) => return Some(Err((400, "Bad Request"))),
    };
    let mut lines = head_str.split("\r\n");
    let req_line = lines.next()?;
    let mut parts = req_line.split_whitespace();
    let method = parts.next()?.to_string();
    let target = parts.next()?.to_string();

    let mut headers = HashMap::new();
    for line in lines {
        if let Some((k, v)) = line.split_once(':') {
            headers.insert(k.trim().to_ascii_lowercase(), v.trim().to_string());
        }
    }

    let content_len: usize = match headers.get("content-length") {
        Some(v) => match v.parse::<usize>() {
            Ok(n) => n,
            Err(_) => return Some(Err((400, "Bad Request"))),
        },
        None => 0,
    };
    if content_len > MAX_CAPTURE_BYTES {
        return Some(Err((413, "Payload Too Large")));
    }

    let body_start = header_end + 4;
    let mut body = buf[body_start..].to_vec();
    while body.len() < content_len {
        let remain = content_len - body.len();
        let mut chunk = vec![0u8; remain.min(64 * 1024)];
        match tokio::time::timeout(Duration::from_secs(30), stream.read(&mut chunk)).await {
            Ok(Ok(0)) => return Some(Err((400, "Unexpected EOF"))),
            Ok(Ok(n)) => body.extend_from_slice(&chunk[..n]),
            _ => return None,
        }
    }
    body.truncate(content_len);

    Some(Ok(ParsedRequest {
        method,
        target,
        headers,
        body,
    }))
}

fn find_header_end(buf: &[u8]) -> Option<usize> {
    buf.windows(4).position(|w| w == b"\r\n\r\n")
}

async fn handle_connection(
    mut stream: TcpStream,
    peer: SocketAddr,
    state: Arc<ServerState>,
) -> std::io::Result<()> {
    let _ = stream.set_nodelay(true);
    let req = match read_request(&mut stream).await {
        Some(Ok(r)) => r,
        Some(Err((code, reason))) => {
            send_simple(&mut stream, code, reason, b"", "text/plain").await?;
            return Ok(());
        }
        None => return Ok(()),
    };

    if let Some(host) = req.headers.get("host") {
        if !state.is_host_allowed(host) {
            send_simple(&mut stream, 403, "Forbidden", b"forbidden host", "text/plain").await?;
            return Ok(());
        }
    }

    let (path_only, query) = req
        .target
        .split_once('?')
        .unwrap_or((req.target.as_str(), ""));

    // Special endpoints matching serve.py
    if req.method == "GET" && path_only == "/__ue/strict" {
        if state.serve_any_file {
            send_simple(&mut stream, 200, "OK", b"any", "text/plain").await?;
        } else {
            send_simple(&mut stream, 204, "No Content", b"", "text/plain").await?;
        }
        return Ok(());
    }

    if req.method == "GET" && path_only == "/__ue/hold" {
        if let Some(ref sess) = state.sessions {
            if peer.ip().is_loopback() {
                sess.hold(10);
                send_simple(&mut stream, 204, "No Content", b"", "text/plain").await?;
                return Ok(());
            }
        }
        send_simple(&mut stream, 404, "Not Found", b"", "text/plain").await?;
        return Ok(());
    }

    if req.method == "GET" && path_only.ends_with("/__ue/session") {
        if let Some(ref sess) = state.sessions {
            // If client asks for a different server id, answer 204 so old tabs don't hold this server
            if let Some(asked) = query_param(query, "server") {
                if asked != sess.server_id {
                    send_simple(&mut stream, 204, "No Content", b"", "text/plain").await?;
                    return Ok(());
                }
            }
            sess.connect();
            let header = format!(
                "HTTP/1.1 200 OK\r\n\
                 Content-Type: text/event-stream\r\n\
                 Cache-Control: no-store\r\n\
                 Cross-Origin-Opener-Policy: same-origin\r\n\
                 Cross-Origin-Embedder-Policy: require-corp\r\n\
                 Cross-Origin-Resource-Policy: same-origin\r\n\
                 Connection: close\r\n\r\n\
                 event: server\ndata: {}\n\n",
                sess.server_id
            );
            if stream.write_all(header.as_bytes()).await.is_ok() {
                loop {
                    tokio::select! {
                        _ = state.shutdown.notified() => break,
                        _ = tokio::time::sleep(Duration::from_secs(1)) => {
                            if stream.write_all(b": keepalive\n\n").await.is_err() {
                                break;
                            }
                        }
                    }
                }
            }
            sess.disconnect();
            return Ok(());
        }
        send_simple(&mut stream, 404, "Not Found", b"", "text/plain").await?;
        return Ok(());
    }

    // Editor Companion Preview live camera sync relay (loopback-only)
    if req.method == "POST" && path_only == EDITOR_CAMERA_PATH {
        if !peer.ip().is_loopback() {
            send_simple(&mut stream, 403, "Forbidden", b"loopback only", "text/plain").await?;
            return Ok(());
        }
        if req.body.is_empty() || req.body.len() > MAX_CAMERA_BYTES {
            send_simple(&mut stream, 400, "Bad Request", b"invalid camera payload", "text/plain").await?;
            return Ok(());
        }
        let Ok(text) = std::str::from_utf8(&req.body) else {
            send_simple(&mut stream, 400, "Bad Request", b"invalid utf8", "text/plain").await?;
            return Ok(());
        };
        if serde_json::from_str::<serde_json::Value>(text).is_err() {
            send_simple(&mut stream, 400, "Bad Request", b"invalid json", "text/plain").await?;
            return Ok(());
        }
        let compact = text.trim().replace(['\r', '\n'], " ");
        {
            let mut guard = state.editor_camera.lock().unwrap();
            let next_seq = guard.as_ref().map(|(s, _)| s + 1).unwrap_or(1);
            *guard = Some((next_seq, compact));
        }
        state.editor_camera_notify.notify_waiters();
        send_simple(&mut stream, 204, "No Content", b"", "text/plain").await?;
        return Ok(());
    }

    if req.method == "GET" && path_only == EDITOR_CAMERA_PATH {
        if !peer.ip().is_loopback() {
            send_simple(&mut stream, 403, "Forbidden", b"loopback only", "text/plain").await?;
            return Ok(());
        }
        let payload = state
            .editor_camera
            .lock()
            .unwrap()
            .as_ref()
            .map(|(_, s)| s.clone())
            .unwrap_or_else(|| "{}".to_string());
        send_simple(&mut stream, 200, "OK", payload.as_bytes(), "application/json").await?;
        return Ok(());
    }

    if req.method == "GET" && path_only == EDITOR_CAMERA_STREAM_PATH {
        if !peer.ip().is_loopback() {
            send_simple(&mut stream, 403, "Forbidden", b"loopback only", "text/plain").await?;
            return Ok(());
        }
        let header = "HTTP/1.1 200 OK\r\n\
                      Content-Type: text/event-stream\r\n\
                      Cache-Control: no-store\r\n\
                      Cross-Origin-Opener-Policy: same-origin\r\n\
                      Cross-Origin-Embedder-Policy: require-corp\r\n\
                      Cross-Origin-Resource-Policy: same-origin\r\n\
                      Connection: close\r\n\r\n";
        if stream.write_all(header.as_bytes()).await.is_err() {
            return Ok(());
        }
        let mut last_seq: u64 = 0;
        loop {
            let pending = {
                let guard = state.editor_camera.lock().unwrap();
                match guard.as_ref() {
                    Some((seq, payload)) if *seq != last_seq => Some((*seq, payload.clone())),
                    _ => None,
                }
            };
            if let Some((seq, payload)) = pending {
                last_seq = seq;
                let frame = format!("data: {payload}\n\n");
                if stream.write_all(frame.as_bytes()).await.is_err() {
                    break;
                }
            }
            let notified = state.editor_camera_notify.notified();
            tokio::select! {
                _ = state.shutdown.notified() => break,
                _ = notified => {}
                _ = tokio::time::sleep(Duration::from_secs(5)) => {
                    if stream.write_all(b": keepalive\n\n").await.is_err() {
                        break;
                    }
                }
            }
        }
        return Ok(());
    }

    // Native Rust Prewarm Capture POST receiver
    if req.method == "POST" && path_only == PREWARM_UPLOAD_PATH {
        handle_prewarm_post(&mut stream, peer, &req, &state).await?;
        return Ok(());
    }

    if req.method != "GET" && req.method != "HEAD" {
        send_simple(&mut stream, 405, "Method Not Allowed", b"", "text/plain").await?;
        return Ok(());
    }

    let head_only = req.method == "HEAD";
    serve_file(&mut stream, path_only, &req.headers, head_only, &state).await
}

async fn handle_prewarm_post(
    stream: &mut TcpStream,
    peer: SocketAddr,
    req: &ParsedRequest,
    state: &Arc<ServerState>,
) -> std::io::Result<()> {
    let Some(ref prewarm_cfg) = state.prewarm else {
        send_simple(
            stream,
            404,
            "Not Found",
            br#"{"ok":false,"error":"prewarm capture not enabled"}"#,
            "application/json",
        )
        .await?;
        return Ok(());
    };

    let host = req.headers.get("host").map(String::as_str).unwrap_or("");
    let origin = req.headers.get("origin").map(String::as_str);
    let has_hdr = req
        .headers
        .get("x-wasmforge-prewarm")
        .map(|s| s == "1")
        .unwrap_or(false);
    let origin_ok = match origin {
        None => true,
        Some(o) => o == format!("http://{host}") || o == format!("https://{host}"),
    };
    let expected_host_ok = {
        let clean = strip_host_port(host);
        let h_ok = clean == "127.0.0.1"
            || clean == "localhost"
            || clean == "::1"
            || clean.eq_ignore_ascii_case(&state.bind);
        let port_ok = host.ends_with(&format!(":{}", state.port))
            || state.port == 80
            || state.port == 443;
        h_ok && port_ok
    };

    if !(peer.ip().is_loopback() && has_hdr && expected_host_ok && origin_ok) {
        send_simple(
            stream,
            403,
            "Forbidden",
            br#"{"ok":false,"error":"forbidden prewarm upload origin"}"#,
            "application/json",
        )
        .await?;
        return Ok(());
    }

    if req.body.is_empty() {
        send_simple(
            stream,
            400,
            "Bad Request",
            br#"{"ok":false,"error":"empty capture body"}"#,
            "application/json",
        )
        .await?;
        return Ok(());
    }

    let result = {
        let _guard = state.prewarm_lock.lock().unwrap();
        process_capture_bytes(
            &req.body,
            &state.root,
            prewarm_cfg.project_dir.as_deref(),
            prewarm_cfg.out_dir.as_deref(),
            &prewarm_cfg.pack_opts,
            true,
        )
    };

    match result {
        Ok(summary) => {
            println!(
                "wasmforge-cli prewarm: packed {} (tier={}, pipelines={}, modules={}, {:.1} KiB)",
                summary.pack_file,
                summary.tier,
                summary.pipelines,
                summary.modules,
                summary.pack_bytes as f64 / 1024.0
            );
            for p in &summary.written_paths {
                println!("wasmforge-cli prewarm: wrote {p}");
            }
            let body = serde_json::to_vec(&summary).unwrap_or_else(|_| b"{}".to_vec());
            send_simple(stream, 200, "OK", &body, "application/json").await?;
            if prewarm_cfg.auto_exit {
                let st = Arc::clone(state);
                tokio::spawn(async move {
                    tokio::time::sleep(Duration::from_millis(250)).await;
                    st.shutdown.notify_waiters();
                });
            }
        }
        Err(err) => {
            let body = serde_json::json!({ "ok": false, "error": err }).to_string();
            send_simple(stream, 422, "Unprocessable Entity", body.as_bytes(), "application/json")
                .await?;
        }
    }
    Ok(())
}

async fn serve_file(
    stream: &mut TcpStream,
    raw_path: &str,
    headers: &HashMap<String, String>,
    head_only: bool,
    state: &ServerState,
) -> std::io::Result<()> {
    let effective = if raw_path == "/" || raw_path.is_empty() {
        "/index.html"
    } else {
        raw_path
    };
    let Some(rel) = sanitize_url_path(effective) else {
        send_simple(stream, 404, "Not Found", b"", "text/plain").await?;
        return Ok(());
    };
    if rel
        .extension()
        .and_then(|e| e.to_str())
        .map(|e| e.eq_ignore_ascii_case("br"))
        .unwrap_or(false)
    {
        send_simple(stream, 404, "Not Found", b"", "text/plain").await?;
        return Ok(());
    }
    if !state.is_path_allowed(&rel) {
        send_simple(stream, 404, "Not Found", b"", "text/plain").await?;
        return Ok(());
    }

    let candidate = state.root.join(&rel);
    let Ok(canonical) = fs::canonicalize(&candidate) else {
        send_simple(stream, 404, "Not Found", b"", "text/plain").await?;
        return Ok(());
    };
    if !canonical.starts_with(&state.root) || !canonical.is_file() {
        send_simple(stream, 404, "Not Found", b"", "text/plain").await?;
        return Ok(());
    }

    let ctype = mime_type(&canonical);
    let name = canonical.file_name().and_then(|s| s.to_str()).unwrap_or("");
    let cache_ctrl = if name == "index.html" || name == "wasm-manifest.json" || name == "wasm-cache.json" {
        "no-cache"
    } else if state.immutable {
        "public, max-age=31536000, immutable"
    } else {
        "no-cache"
    };

    // Range requests always serve raw uncompressed bytes
    if let Some(range_hdr) = headers.get("range") {
        let total = fs::metadata(&canonical)?.len();
        let Some((start, end)) = parse_single_range(range_hdr, total) else {
            let hdr = format!(
                "HTTP/1.1 416 Range Not Satisfiable\r\n\
                 Content-Range: bytes */{total}\r\n\
                 Cross-Origin-Opener-Policy: same-origin\r\n\
                 Cross-Origin-Embedder-Policy: require-corp\r\n\
                 Cross-Origin-Resource-Policy: same-origin\r\n\
                 Content-Length: 0\r\n\
                 Connection: close\r\n\r\n"
            );
            stream.write_all(hdr.as_bytes()).await?;
            return Ok(());
        };
        let len = end - start + 1;
        let hdr = format!(
            "HTTP/1.1 206 Partial Content\r\n\
             Content-Type: {ctype}\r\n\
             Content-Length: {len}\r\n\
             Content-Range: bytes {start}-{end}/{total}\r\n\
             Accept-Ranges: bytes\r\n\
             Cache-Control: {cache_ctrl}\r\n\
             Cross-Origin-Opener-Policy: same-origin\r\n\
             Cross-Origin-Embedder-Policy: require-corp\r\n\
             Cross-Origin-Resource-Policy: same-origin\r\n\
             Connection: close\r\n\r\n"
        );
        stream.write_all(hdr.as_bytes()).await?;
        if !head_only {
            stream_file_slice(stream, &canonical, start, len).await?;
            record_trace(state, &rel, Some((start, end)), len);
        }
        return Ok(());
    }

    // Transparent Brotli negotiation when client accepts `br` and sibling `<file>.br` exists
    let accepts_br = headers
        .get("accept-encoding")
        .map(|ae| ae.split(',').any(|tok| tok.trim().split(';').next() == Some("br")))
        .unwrap_or(false);
    let br_path = PathBuf::from(format!("{}.br", canonical.display()));
    let (serve_path, is_br) = if accepts_br && br_path.is_file() {
        (br_path, true)
    } else {
        (canonical, false)
    };

    let len = fs::metadata(&serve_path)?.len();
    let enc_hdr = if is_br {
        "Content-Encoding: br\r\nVary: Accept-Encoding\r\n"
    } else {
        ""
    };
    let hdr = format!(
        "HTTP/1.1 200 OK\r\n\
         Content-Type: {ctype}\r\n\
         Content-Length: {len}\r\n\
         Accept-Ranges: bytes\r\n\
         {enc_hdr}\
         Cache-Control: {cache_ctrl}\r\n\
         Cross-Origin-Opener-Policy: same-origin\r\n\
         Cross-Origin-Embedder-Policy: require-corp\r\n\
         Cross-Origin-Resource-Policy: same-origin\r\n\
         Connection: close\r\n\r\n"
    );
    stream.write_all(hdr.as_bytes()).await?;
    if !head_only {
        stream_file_slice(stream, &serve_path, 0, len).await?;
        record_trace(state, &rel, None, len);
    }
    Ok(())
}

fn record_trace(state: &ServerState, rel: &Path, range: Option<(u64, u64)>, bytes: u64) {
    let Some(ref lock) = state.log_json else {
        return;
    };
    let rel_str = rel
        .components()
        .map(|c| c.as_os_str().to_string_lossy().into_owned())
        .collect::<Vec<_>>()
        .join("/");
    let line = match range {
        Some((s, e)) => serde_json::json!({ "path": rel_str, "range": [s, e], "bytes": bytes }),
        None => serde_json::json!({ "path": rel_str, "bytes": bytes }),
    };
    if let Ok(mut f) = lock.lock() {
        use std::io::Write;
        let _ = writeln!(f, "{line}");
    }
}

async fn stream_file_slice(
    stream: &mut TcpStream,
    path: &Path,
    offset: u64,
    mut remaining: u64,
) -> std::io::Result<()> {
    let mut file = File::open(path).await?;
    if offset > 0 {
        file.seek(SeekFrom::Start(offset)).await?;
    }
    let mut buf = vec![0u8; 64 * 1024];
    while remaining > 0 {
        let to_read = (remaining as usize).min(buf.len());
        let n = file.read(&mut buf[..to_read]).await?;
        if n == 0 {
            break;
        }
        stream.write_all(&buf[..n]).await?;
        remaining -= n as u64;
    }
    Ok(())
}

fn parse_single_range(header: &str, total: u64) -> Option<(u64, u64)> {
    let rest = header.trim().strip_prefix("bytes=")?;
    if rest.contains(',') || total == 0 {
        return None;
    }
    let (a, b) = rest.split_once('-')?;
    if a.is_empty() {
        let suffix: u64 = b.parse().ok()?;
        if suffix == 0 {
            return None;
        }
        let start = total.saturating_sub(suffix);
        return Some((start, total - 1));
    }
    let start: u64 = a.parse().ok()?;
    if start >= total {
        return None;
    }
    let end = if b.is_empty() {
        total - 1
    } else {
        b.parse::<u64>().ok()?.min(total - 1)
    };
    if end < start {
        return None;
    }
    Some((start, end))
}

fn query_param<'a>(query: &'a str, key: &str) -> Option<&'a str> {
    for pair in query.split('&') {
        if let Some((k, v)) = pair.split_once('=') {
            if k == key {
                return Some(v);
            }
        }
    }
    None
}

async fn send_simple(
    stream: &mut TcpStream,
    status: u16,
    reason: &str,
    body: &[u8],
    ctype: &str,
) -> std::io::Result<()> {
    let hdr = format!(
        "HTTP/1.1 {status} {reason}\r\n\
         Content-Type: {ctype}\r\n\
         Content-Length: {}\r\n\
         Cache-Control: no-store\r\n\
         Cross-Origin-Opener-Policy: same-origin\r\n\
         Cross-Origin-Embedder-Policy: require-corp\r\n\
         Cross-Origin-Resource-Policy: same-origin\r\n\
         Connection: close\r\n\r\n",
        body.len()
    );
    stream.write_all(hdr.as_bytes()).await?;
    if !body.is_empty() {
        stream.write_all(body).await?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::compress::brotli_compress_bytes;
    use crate::util::{format_uat_json_array, sha1_hex, wasm_code_hash};

    #[tokio::test]
    async fn server_serves_coop_coep_range_brotli_and_prewarm_capture() {
        let root = std::env::temp_dir().join(format!("wasmforge_srv_test_{}", std::process::id()));
        let proj = root.join("_MockProject");
        let stage = root.join("Stage");
        let _ = fs::remove_dir_all(&root);
        fs::create_dir_all(stage.join("MockGame/Binaries/Wasm")).unwrap();
        fs::create_dir_all(stage.join("MockGame/Content/Paks")).unwrap();

        let wasm = b"\0asm\x01\0\0\0";
        let wasm_rel = "MockGame/Binaries/Wasm/MockGame.wasm";
        fs::write(stage.join(wasm_rel), wasm).unwrap();
        let toc_rel = "MockGame/Content/Paks/global.utoc";
        let toc_data = b"0123456789abcdefghijklmnopqrstuvwxyz".repeat(20);
        fs::write(stage.join(toc_rel), &toc_data).unwrap();
        let toc_br = brotli_compress_bytes(&toc_data, 5, 22).unwrap();
        fs::write(stage.join(format!("{toc_rel}.br")), &toc_br).unwrap();
        fs::write(stage.join("index.html"), b"<!doctype html><html>ok</html>").unwrap();

        let code = wasm_code_hash(&stage.join(wasm_rel)).unwrap();
        let listing = vec![
            serde_json::json!({ "url": wasm_rel, "size": wasm.len(), "sha1": sha1_hex(wasm), "code": code, "br": 0 }),
            serde_json::json!({ "url": toc_rel, "size": toc_data.len(), "sha1": sha1_hex(&toc_data), "br": toc_br.len() }),
        ];
        let manifest = vec![serde_json::json!({ "path": format!("/{toc_rel}"), "url": toc_rel, "size": toc_data.len(), "sha1": sha1_hex(&toc_data) })];
        fs::write(stage.join("wasm-cache.json"), format_uat_json_array(&listing).unwrap()).unwrap();
        fs::write(stage.join("wasm-manifest.json"), format_uat_json_array(&manifest).unwrap()).unwrap();

        let listener = TcpListener::bind(("127.0.0.1", 0u16)).await.unwrap();
        let port = listener.local_addr().unwrap().port();
        let shutdown = Arc::new(Notify::new());

        let cfg = ServeConfig {
            root: stage.clone(),
            bind: "127.0.0.1".to_string(),
            port,
            port_tries: 1,
            open_page: None,
            exit_after_session_s: None,
            serve_any_file: false,
            immutable: false,
            allow_hosts: vec![],
            log_json: None,
            prewarm: Some(PrewarmConfig {
                project_dir: Some(proj.clone()),
                out_dir: None,
                pack_opts: PackOptions::default(),
                auto_exit: false,
            }),
        };
        let shut_clone = Arc::clone(&shutdown);
        let handle = tokio::spawn(async move { run_server_on_listener(listener, cfg, shut_clone).await });

        // 1. GET /index.html checks COOP/COEP headers
        let resp1 = raw_http(port, &format!("GET /index.html HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n\r\n")).await;
        assert!(resp1.starts_with("HTTP/1.1 200 OK"), "{resp1}");
        assert!(resp1.contains("Cross-Origin-Opener-Policy: same-origin"));
        assert!(resp1.contains("Cross-Origin-Embedder-Policy: require-corp"));

        // 2. Range GET on global.utoc returns 206 Partial Content
        let resp2 = raw_http(port, &format!("GET /{toc_rel} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nRange: bytes=0-9\r\n\r\n")).await;
        assert!(resp2.starts_with("HTTP/1.1 206 Partial Content"), "{resp2}");
        assert!(resp2.ends_with("0123456789"));

        // 3. Accept-Encoding: br returns Content-Encoding: br
        let resp3 = raw_http(port, &format!("HEAD /{toc_rel} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nAccept-Encoding: gzip, br\r\n\r\n")).await;
        assert!(resp3.contains("Content-Encoding: br"), "{resp3}");

        // 4. POST /__wasmforge/prewarm-save packs, installs into stage, and writes back to project
        let capture = serde_json::json!({
            "version": 1,
            "tier": "desktop",
            "format": "SF_WEBGPU_SM5",
            "canvas_format": "bgra8unorm",
            "marks": { "ready": 1000.0 },
            "calls": [
                { "t": 100.0, "kind": "module", "id": "m0", "async": false, "desc": { "code": "@compute @workgroup_size(1) fn main() {}" } },
                { "t": 110.0, "kind": "bgl", "id": "b1", "async": false, "desc": { "entries": [] } },
                { "t": 120.0, "kind": "layout", "id": "l2", "async": false, "desc": { "bindGroupLayouts": [{"$": "b1"}] } },
                { "t": 130.0, "kind": "compute", "id": "c3", "async": true, "desc": { "compute": { "entryPoint": "main", "module": {"$": "m0"} }, "layout": {"$": "l2"} } }
            ]
        });
        let cap_body = capture.to_string();
        let post_req = format!(
            "POST {PREWARM_UPLOAD_PATH} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nOrigin: http://127.0.0.1:{port}\r\nX-WasmForge-Prewarm: 1\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{cap_body}",
            cap_body.len()
        );
        let resp4 = raw_http(port, &post_req).await;
        assert!(resp4.starts_with("HTTP/1.1 200 OK"), "{resp4}");
        assert!(stage.join("MockGame/Content/WebGPUPrewarm-SF_WEBGPU_SM5.json").is_file());
        assert!(proj.join("Build/Wasm/PipelinePrewarm/WebGPUPrewarm-SF_WEBGPU_SM5.json").is_file());

        // 5. Editor Companion Preview live camera relay (POST -> GET)
        let cam_json = r#"{"x":123.5,"y":-45.0,"z":220.0,"pitch":-12.5,"yaw":90.0,"roll":0.0,"fov":90.0}"#;
        let cam_post = format!(
            "POST {EDITOR_CAMERA_PATH} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{cam_json}",
            cam_json.len()
        );
        let resp_cam_post = raw_http(port, &cam_post).await;
        assert!(resp_cam_post.starts_with("HTTP/1.1 204 No Content"), "{resp_cam_post}");
        let resp_cam_get = raw_http(port, &format!("GET {EDITOR_CAMERA_PATH} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n\r\n")).await;
        assert!(resp_cam_get.starts_with("HTTP/1.1 200 OK"), "{resp_cam_get}");
        assert!(resp_cam_get.contains("\"x\":123.5"), "{resp_cam_get}");

        // 6. Verify check_stage passes on the freshly updated stage!
        // Add minimal required scripts for check_stage
        for f in ["sw.js", "wasm-loader.js", "wasm-play.js", "wasm-compat.js", "wasm-harness.js", "wasm-prewarm.js"] {
            fs::write(stage.join(f), b"// ok").unwrap();
        }
        let chk = crate::check::check_stage(&stage).unwrap();
        assert!(chk.passed, "check_stage failed: {:?}", chk.checks);

        shutdown.notify_waiters();
        let _ = handle.await;
        let _ = fs::remove_dir_all(&root);
    }

    async fn raw_http(port: u16, req: &str) -> String {
        let mut s = TcpStream::connect(("127.0.0.1", port)).await.unwrap();
        s.write_all(req.as_bytes()).await.unwrap();
        let mut out = Vec::new();
        s.read_to_end(&mut out).await.unwrap();
        String::from_utf8_lossy(&out).into_owned()
    }
}
