// SPDX-License-Identifier: MIT OR Apache-2.0
// Clean-room WebTransport (HTTP/3 unreliable datagrams) + WebSocket (WS/WSS) UDP relay library for WasmForge.

pub mod policy;
pub mod tls;

use futures_util::{SinkExt, StreamExt};
use policy::{GatewayPolicy, RelayTarget};
use std::net::{Ipv4Addr, SocketAddr};
use std::sync::atomic::{AtomicU64, AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::Duration;
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream, UdpSocket};
use tokio::sync::Semaphore;
use tokio::time::timeout;
use tokio_rustls::TlsAcceptor;
use tokio_tungstenite::tungstenite::handshake::server::{ErrorResponse, Request, Response};
use tokio_tungstenite::tungstenite::http::StatusCode;
use tokio_tungstenite::tungstenite::Message;

#[derive(Default)]
pub struct GatewayMetrics {
    pub active_sessions: AtomicUsize,
    pub total_sessions: AtomicU64,
    pub wt_datagrams_in: AtomicU64,
    pub wt_datagrams_out: AtomicU64,
    pub ws_datagrams_in: AtomicU64,
    pub ws_datagrams_out: AtomicU64,
    pub trace_bytes_in: AtomicU64,
    pub trace_bytes_out: AtomicU64,
    pub rejected_requests: AtomicU64,
}

pub struct GatewayState {
    pub policy: GatewayPolicy,
    pub permits: Arc<Semaphore>,
    pub metrics: Arc<GatewayMetrics>,
}

impl GatewayState {
    pub fn new(policy: GatewayPolicy) -> Arc<Self> {
        let permits = Arc::new(Semaphore::new(policy.max_sessions.max(1)));
        Arc::new(Self {
            policy,
            permits,
            metrics: Arc::new(GatewayMetrics::default()),
        })
    }
}

/// Runs the WebSocket (WS or WSS when `tls_acceptor` is Some) listener until cancelled.
pub async fn run_websocket_server(
    listener: TcpListener,
    tls_acceptor: Option<TlsAcceptor>,
    state: Arc<GatewayState>,
) -> std::io::Result<()> {
    loop {
        let (stream, peer) = listener.accept().await?;
        let state_clone = Arc::clone(&state);
        let acceptor_clone = tls_acceptor.clone();
        tokio::spawn(async move {
            if let Some(acceptor) = acceptor_clone {
                match acceptor.accept(stream).await {
                    Ok(tls_stream) => handle_ws_stream(tls_stream, peer, state_clone).await,
                    Err(e) => {
                        eprintln!("[WasmNetGateway][WSS] TLS handshake failed from {peer}: {e}");
                    }
                }
            } else {
                handle_ws_stream(stream, peer, state_clone).await;
            }
        });
    }
}

async fn handle_ws_stream<S>(stream: S, peer: SocketAddr, state: Arc<GatewayState>)
where
    S: AsyncRead + AsyncWrite + Unpin + Send + 'static,
{
    let permit = match state.permits.clone().try_acquire_owned() {
        Ok(p) => p,
        Err(_) => {
            state.metrics.rejected_requests.fetch_add(1, Ordering::Relaxed);
            eprintln!("[WasmNetGateway][WS] Max sessions reached; rejecting {peer}");
            return;
        }
    };

    let policy = state.policy.clone();
    let mut resolved_target: Option<RelayTarget> = None;
    let target_slot = &mut resolved_target;

    let ws_result = tokio_tungstenite::accept_hdr_async(stream, |req: &Request, response: Response| {
        let origin = req.headers().get("origin").and_then(|v| v.to_str().ok());
        if !policy.validate_origin(origin) {
            return Err(http_error(StatusCode::FORBIDDEN, "Origin denied"));
        }
        let bearer = req
            .headers()
            .get("authorization")
            .and_then(|v| v.to_str().ok())
            .and_then(|v| v.strip_prefix("Bearer "));
        let pq = req
            .uri()
            .path_and_query()
            .map(|p| p.as_str())
            .unwrap_or("/");
        match policy.parse_request_target(pq, bearer) {
            Ok(target) => {
                *target_slot = Some(target);
                Ok(response)
            }
            Err(reason) => {
                let code = if reason.starts_with("unauthorized") {
                    StatusCode::UNAUTHORIZED
                } else {
                    StatusCode::FORBIDDEN
                };
                Err(http_error(code, &reason))
            }
        }
    })
    .await;

    let Ok(ws_stream) = ws_result else {
        state.metrics.rejected_requests.fetch_add(1, Ordering::Relaxed);
        return;
    };
    let Some(target) = resolved_target else {
        return;
    };

    state.metrics.active_sessions.fetch_add(1, Ordering::Relaxed);
    state.metrics.total_sessions.fetch_add(1, Ordering::Relaxed);

    let res = match target {
        RelayTarget::Trace(insights_addr) => relay_trace_tcp_session(ws_stream, insights_addr, &state).await,
        other => relay_websocket_session(ws_stream, other, &state).await,
    };
    if let Err(e) = res {
        eprintln!("[WasmNetGateway][WS] Session ended ({peer}): {e}");
    }

    state.metrics.active_sessions.fetch_sub(1, Ordering::Relaxed);
    drop(permit);
}

fn http_error(status: StatusCode, body: &str) -> ErrorResponse {
    tokio_tungstenite::tungstenite::http::Response::builder()
        .status(status)
        .body(Some(body.to_string()))
        .unwrap()
}

async fn relay_websocket_session<S>(
    ws_stream: tokio_tungstenite::WebSocketStream<S>,
    target: RelayTarget,
    state: &GatewayState,
) -> Result<(), String>
where
    S: AsyncRead + AsyncWrite + Unpin + Send + 'static,
{
    let udp = UdpSocket::bind(SocketAddr::from((Ipv4Addr::UNSPECIFIED, 0)))
        .await
        .map_err(|e| format!("failed to bind UDP socket: {e}"))?;

    let is_beacon = match target {
        RelayTarget::Udp(addr) => {
            udp.connect(addr)
                .await
                .map_err(|e| format!("failed to connect UDP socket to {addr}: {e}"))?;
            false
        }
        RelayTarget::Beacon(_) => {
            udp.set_broadcast(true)
                .map_err(|e| format!("failed to enable broadcast: {e}"))?;
            true
        }
        RelayTarget::Trace(_) => return Err("internal error: trace target routed to UDP relay".to_string()),
    };

    let idle_limit = Duration::from_secs(state.policy.idle_timeout_secs.max(5));
    let max_dgram = state.policy.max_datagram_bytes;
    let (mut ws_tx, mut ws_rx) = ws_stream.split();
    let mut udp_buf = vec![0u8; max_dgram.max(2048)];

    loop {
        let step = timeout(idle_limit, async {
            tokio::select! {
                ws_msg = ws_rx.next() => {
                    match ws_msg {
                        Some(Ok(Message::Binary(payload))) => {
                            if payload.len() <= max_dgram {
                                match target {
                                    RelayTarget::Udp(_) => {
                                        let _ = udp.send(&payload).await;
                                    }
                                    RelayTarget::Beacon(port) => {
                                        let _ = udp.send_to(&payload, SocketAddr::from((Ipv4Addr::BROADCAST, port))).await;
                                    }
                                    RelayTarget::Trace(_) => {}
                                }
                                state.metrics.ws_datagrams_in.fetch_add(1, Ordering::Relaxed);
                            }
                            Ok::<bool, String>(true)
                        }
                        Some(Ok(Message::Ping(data))) => {
                            let _ = ws_tx.send(Message::Pong(data)).await;
                            Ok(true)
                        }
                        Some(Ok(Message::Close(_))) | None => Ok(false),
                        Some(Ok(_)) => Ok(true),
                        Some(Err(e)) => Err(format!("ws read error: {e}")),
                    }
                }
                udp_res = udp.recv_from(&mut udp_buf) => {
                    match udp_res {
                        Ok((n, src)) => {
                            if n == 0 || n > max_dgram {
                                return Ok(true);
                            }
                            let out = if is_beacon {
                                let mut framed = Vec::with_capacity(6 + n);
                                let ip_bytes = match src.ip() {
                                    std::net::IpAddr::V4(v4) => v4.octets(),
                                    _ => [0, 0, 0, 0],
                                };
                                framed.extend_from_slice(&ip_bytes);
                                framed.extend_from_slice(&src.port().to_be_bytes());
                                framed.extend_from_slice(&udp_buf[..n]);
                                framed
                            } else {
                                udp_buf[..n].to_vec()
                            };
                            ws_tx.send(Message::Binary(out.into())).await.map_err(|e| format!("ws write error: {e}"))?;
                            state.metrics.ws_datagrams_out.fetch_add(1, Ordering::Relaxed);
                            Ok(true)
                        }
                        Err(e) => Err(format!("udp recv error: {e}")),
                    }
                }
            }
        })
        .await;

        match step {
            Ok(Ok(true)) => continue,
            Ok(Ok(false)) => return Ok(()),
            Ok(Err(e)) => return Err(e),
            Err(_) => return Ok(()),
        }
    }
}

/// Relays binary WebSocket frames (`/v1/trace`) directly to a desktop Unreal Insights TCP collector.
async fn relay_trace_tcp_session<S>(
    ws_stream: tokio_tungstenite::WebSocketStream<S>,
    insights_addr: SocketAddr,
    state: &GatewayState,
) -> Result<(), String>
where
    S: AsyncRead + AsyncWrite + Unpin + Send + 'static,
{
    let tcp = TcpStream::connect(insights_addr)
        .await
        .map_err(|e| format!("failed to connect Unreal Insights TCP collector at {insights_addr}: {e}"))?;
    let _ = tcp.set_nodelay(true);
    let (mut tcp_rx, mut tcp_tx) = tcp.into_split();
    let (mut ws_tx, mut ws_rx) = ws_stream.split();
    let idle_limit = Duration::from_secs(state.policy.idle_timeout_secs.max(10));
    let mut tcp_buf = vec![0u8; 64 * 1024];

    loop {
        let step = timeout(idle_limit, async {
            tokio::select! {
                ws_msg = ws_rx.next() => {
                    match ws_msg {
                        Some(Ok(Message::Binary(payload))) => {
                            if !payload.is_empty() {
                                tcp_tx.write_all(&payload).await.map_err(|e| format!("insights tcp write error: {e}"))?;
                                state.metrics.trace_bytes_in.fetch_add(payload.len() as u64, Ordering::Relaxed);
                            }
                            Ok::<bool, String>(true)
                        }
                        Some(Ok(Message::Ping(data))) => {
                            let _ = ws_tx.send(Message::Pong(data)).await;
                            Ok(true)
                        }
                        Some(Ok(Message::Close(_))) | None => Ok(false),
                        Some(Ok(_)) => Ok(true),
                        Some(Err(e)) => Err(format!("trace ws read error: {e}")),
                    }
                }
                tcp_res = tcp_rx.read(&mut tcp_buf) => {
                    match tcp_res {
                        Ok(0) => Ok(false),
                        Ok(n) => {
                            ws_tx.send(Message::Binary(tcp_buf[..n].to_vec().into())).await
                                .map_err(|e| format!("trace ws write error: {e}"))?;
                            state.metrics.trace_bytes_out.fetch_add(n as u64, Ordering::Relaxed);
                            Ok(true)
                        }
                        Err(e) => Err(format!("insights tcp read error: {e}")),
                    }
                }
            }
        })
        .await;

        match step {
            Ok(Ok(true)) => continue,
            Ok(Ok(false)) => return Ok(()),
            Ok(Err(e)) => return Err(e),
            Err(_) => return Ok(()),
        }
    }
}

/// Runs the HTTP/3 WebTransport unreliable-datagram relay server.
pub async fn run_webtransport_server(
    bind_addr: SocketAddr,
    identity: wtransport::Identity,
    state: Arc<GatewayState>,
) -> Result<(), String> {
    let config = wtransport::ServerConfig::builder()
        .with_bind_address(bind_addr)
        .with_identity(identity)
        .keep_alive_interval(Some(Duration::from_secs(15)))
        .max_idle_timeout(Some(Duration::from_secs(state.policy.idle_timeout_secs.max(10))))
        .map_err(|e| format!("invalid idle timeout: {e}"))?
        .build();

    let endpoint = wtransport::Endpoint::server(config)
        .map_err(|e| format!("failed to bind WebTransport endpoint on {bind_addr}: {e}"))?;

    loop {
        let incoming = endpoint.accept().await;
        let state_clone = Arc::clone(&state);
        tokio::spawn(async move {
            if let Err(e) = handle_wt_session(incoming, state_clone).await {
                eprintln!("[WasmNetGateway][WT] Session ended: {e}");
            }
        });
    }
}

async fn handle_wt_session(
    incoming: wtransport::endpoint::IncomingSession,
    state: Arc<GatewayState>,
) -> Result<(), String> {
    let permit = match state.permits.clone().try_acquire_owned() {
        Ok(p) => p,
        Err(_) => {
            state.metrics.rejected_requests.fetch_add(1, Ordering::Relaxed);
            return Err("max sessions reached".to_string());
        }
    };

    let session_req = incoming.await.map_err(|e| format!("WT incoming error: {e}"))?;
    let origin = session_req.origin();
    if !state.policy.validate_origin(origin) {
        state.metrics.rejected_requests.fetch_add(1, Ordering::Relaxed);
        session_req.forbidden().await;
        return Err("origin denied".to_string());
    }

    let target = match state.policy.parse_request_target(session_req.path(), None) {
        Ok(t) => t,
        Err(reason) => {
            state.metrics.rejected_requests.fetch_add(1, Ordering::Relaxed);
            session_req.forbidden().await;
            return Err(reason);
        }
    };

    let connection = session_req.accept().await.map_err(|e| format!("WT accept error: {e}"))?;

    state.metrics.active_sessions.fetch_add(1, Ordering::Relaxed);
    state.metrics.total_sessions.fetch_add(1, Ordering::Relaxed);

    let result = relay_webtransport_datagrams(connection, target, &state).await;

    state.metrics.active_sessions.fetch_sub(1, Ordering::Relaxed);
    drop(permit);
    result
}

async fn relay_webtransport_datagrams(
    connection: wtransport::Connection,
    target: RelayTarget,
    state: &GatewayState,
) -> Result<(), String> {
    let udp = UdpSocket::bind(SocketAddr::from((Ipv4Addr::UNSPECIFIED, 0)))
        .await
        .map_err(|e| format!("failed to bind UDP socket: {e}"))?;

    let is_beacon = match target {
        RelayTarget::Udp(addr) => {
            udp.connect(addr)
                .await
                .map_err(|e| format!("failed to connect UDP socket to {addr}: {e}"))?;
            false
        }
        RelayTarget::Beacon(_) => {
            udp.set_broadcast(true)
                .map_err(|e| format!("failed to enable broadcast: {e}"))?;
            true
        }
        RelayTarget::Trace(_) => return Err("internal error: trace target routed to UDP relay".to_string()),
    };

    let idle_limit = Duration::from_secs(state.policy.idle_timeout_secs.max(5));
    let max_dgram = state.policy.max_datagram_bytes;
    let mut udp_buf = vec![0u8; max_dgram.max(2048)];

    loop {
        let step = timeout(idle_limit, async {
            tokio::select! {
                dgram = connection.receive_datagram() => {
                    match dgram {
                        Ok(payload) => {
                            if payload.len() <= max_dgram {
                                match target {
                                    RelayTarget::Udp(_) => {
                                        let _ = udp.send(&payload).await;
                                    }
                                    RelayTarget::Beacon(port) => {
                                        let _ = udp.send_to(&payload, SocketAddr::from((Ipv4Addr::BROADCAST, port))).await;
                                    }
                                    RelayTarget::Trace(_) => {}
                                }
                                state.metrics.wt_datagrams_in.fetch_add(1, Ordering::Relaxed);
                            }
                            Ok::<bool, String>(true)
                        }
                        Err(e) => Err(format!("WT datagram closed: {e}")),
                    }
                }
                udp_res = udp.recv_from(&mut udp_buf) => {
                    match udp_res {
                        Ok((n, src)) => {
                            if n == 0 || n > max_dgram {
                                return Ok(true);
                            }
                            if is_beacon {
                                let mut framed = Vec::with_capacity(6 + n);
                                let ip_bytes = match src.ip() {
                                    std::net::IpAddr::V4(v4) => v4.octets(),
                                    _ => [0, 0, 0, 0],
                                };
                                framed.extend_from_slice(&ip_bytes);
                                framed.extend_from_slice(&src.port().to_be_bytes());
                                framed.extend_from_slice(&udp_buf[..n]);
                                let _ = connection.send_datagram(&framed);
                            } else {
                                let _ = connection.send_datagram(&udp_buf[..n]);
                            }
                            state.metrics.wt_datagrams_out.fetch_add(1, Ordering::Relaxed);
                            Ok(true)
                        }
                        Err(e) => Err(format!("UDP recv error: {e}")),
                    }
                }
            }
        })
        .await;

        match step {
            Ok(Ok(true)) => continue,
            Ok(Ok(false)) => return Ok(()),
            Ok(Err(e)) => return Err(e),
            Err(_) => return Ok(()),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use tokio_tungstenite::connect_async;

    #[test]
    fn policy_enforces_cidr_port_origin_and_token() {
        let mut policy = GatewayPolicy::default();
        policy.allowed_ports = vec![7777];
        policy.allowed_origins = vec!["https://play.example.com".to_string()];
        policy.auth_token = Some("secret-token".to_string());

        assert!(policy.validate_origin(Some("https://play.example.com")));
        assert!(policy.validate_origin(Some("https://play.example.com/")));
        assert!(!policy.validate_origin(Some("https://evil.example.net")));
        assert!(!policy.validate_origin(None));

        assert!(policy.parse_request_target("/udp?to=127.0.0.1:7777&token=secret-token", None).is_ok());
        assert!(policy.parse_request_target("/udp?to=127.0.0.1:7777", Some("secret-token")).is_ok());
        assert!(policy.parse_request_target("/udp?to=127.0.0.1:7777&token=wrong", None).is_err());
        assert!(policy.parse_request_target("/udp?to=127.0.0.1:8888&token=secret-token", None).is_err());
        assert!(policy.parse_request_target("/udp?to=8.8.8.8:7777&token=secret-token", None).is_err());
        assert!(policy.parse_request_target("/beacon?port=14001&token=secret-token", None).is_err());
    }

    #[test]
    fn self_signed_dev_cert_generates_valid_sha256_and_wtransport_identity() {
        let _ = rustls::crypto::ring::default_provider().install_default();
        let tls = tls::LoadedTlsMaterial::generate_self_signed_dev(&["127.0.0.1".to_string(), "localhost".to_string()])
            .expect("dev cert generation must succeed");
        assert_eq!(tls.sha256_base64.len(), 44);
        assert!(tls.to_rustls_server_config().is_ok());
        assert!(tls.to_wtransport_identity().is_ok());
    }

    #[tokio::test]
    async fn webtransport_to_udp_datagram_echo_roundtrip() {
        let echo_udp = UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let echo_addr = echo_udp.local_addr().unwrap();
        tokio::spawn(async move {
            let mut buf = [0u8; 2048];
            if let Ok((n, src)) = echo_udp.recv_from(&mut buf).await {
                let mut reply = b"wt:".to_vec();
                reply.extend_from_slice(&buf[..n]);
                let _ = echo_udp.send_to(&reply, src).await;
            }
        });

        let tls = tls::LoadedTlsMaterial::generate_self_signed_dev(&["127.0.0.1".to_string(), "localhost".to_string()]).unwrap();
        let identity = tls.to_wtransport_identity().unwrap();
        let state = GatewayState::new(GatewayPolicy::default());
        let state_bg = Arc::clone(&state);

        // Probe a free ephemeral UDP port on loopback for WebTransport.
        let probe = UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let wt_addr = probe.local_addr().unwrap();
        drop(probe);

        tokio::spawn(async move {
            let _ = run_webtransport_server(wt_addr, identity, state_bg).await;
        });
        tokio::time::sleep(Duration::from_millis(80)).await;

        let digest_bytes = base64::Engine::decode(&base64::engine::general_purpose::STANDARD, &tls.sha256_base64).unwrap();
        let digest_arr: [u8; 32] = digest_bytes.try_into().unwrap();
        let client_cfg = wtransport::ClientConfig::builder()
            .with_bind_default()
            .with_server_certificate_hashes([wtransport::tls::Sha256Digest::new(digest_arr)])
            .build();
        let client = wtransport::Endpoint::client(client_cfg).unwrap();
        let url = format!("https://{wt_addr}/udp?to={echo_addr}");
        let conn = client.connect(&url).await.expect("connect to WasmNetGateway WebTransport");
        conn.send_datagram(b"ping-h3").expect("send H3 datagram");
        let reply = timeout(Duration::from_secs(3), conn.receive_datagram())
            .await
            .expect("timed out waiting for WT datagram")
            .expect("receive H3 datagram");
        assert_eq!(reply.as_ref(), b"wt:ping-h3");
        assert_eq!(state.metrics.wt_datagrams_in.load(Ordering::Relaxed), 1);
        assert_eq!(state.metrics.wt_datagrams_out.load(Ordering::Relaxed), 1);
    }

    #[tokio::test]
    async fn websocket_to_udp_echo_roundtrip() {
        let echo_udp = UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let echo_addr = echo_udp.local_addr().unwrap();
        tokio::spawn(async move {
            let mut buf = [0u8; 2048];
            if let Ok((n, src)) = echo_udp.recv_from(&mut buf).await {
                let mut reply = b"echo:".to_vec();
                reply.extend_from_slice(&buf[..n]);
                let _ = echo_udp.send_to(&reply, src).await;
            }
        });

        let ws_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let ws_addr = ws_listener.local_addr().unwrap();
        let state = GatewayState::new(GatewayPolicy::default());
        let state_bg = Arc::clone(&state);
        tokio::spawn(async move {
            let _ = run_websocket_server(ws_listener, None, state_bg).await;
        });

        let url = format!("ws://{ws_addr}/udp?to={echo_addr}");
        let (mut ws, _) = connect_async(&url).await.expect("connect to WasmNetGateway WS");
        ws.send(Message::Binary(b"hello-wasmforge".to_vec().into())).await.unwrap();
        let msg = ws.next().await.unwrap().unwrap();
        assert_eq!(msg, Message::Binary(b"echo:hello-wasmforge".to_vec().into()));
        assert_eq!(state.metrics.ws_datagrams_in.load(Ordering::Relaxed), 1);
        assert_eq!(state.metrics.ws_datagrams_out.load(Ordering::Relaxed), 1);
    }

    #[tokio::test]
    async fn websocket_to_insights_tcp_trace_relay_roundtrip() {
        let insights_tcp = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let insights_addr = insights_tcp.local_addr().unwrap();
        tokio::spawn(async move {
            if let Ok((mut sock, _)) = insights_tcp.accept().await {
                let mut buf = [0u8; 64];
                if let Ok(n) = sock.read(&mut buf).await {
                    let mut reply = b"ack:".to_vec();
                    reply.extend_from_slice(&buf[..n]);
                    let _ = sock.write_all(&reply).await;
                }
            }
        });

        let ws_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let ws_addr = ws_listener.local_addr().unwrap();
        let mut policy = GatewayPolicy::default();
        policy.allow_trace = true;
        policy.insights_upstream = insights_addr;
        let state = GatewayState::new(policy);
        let state_bg = Arc::clone(&state);
        tokio::spawn(async move {
            let _ = run_websocket_server(ws_listener, None, state_bg).await;
        });

        let url = format!("ws://{ws_addr}/v1/trace");
        let (mut ws, _) = connect_async(&url).await.expect("connect to /v1/trace");
        ws.send(Message::Binary(b"UE_TRACE_PKT".to_vec().into())).await.unwrap();
        let msg = ws.next().await.unwrap().unwrap();
        assert_eq!(msg, Message::Binary(b"ack:UE_TRACE_PKT".to_vec().into()));
        assert_eq!(state.metrics.trace_bytes_in.load(Ordering::Relaxed), 12);
        assert_eq!(state.metrics.trace_bytes_out.load(Ordering::Relaxed), 16);
    }
}
