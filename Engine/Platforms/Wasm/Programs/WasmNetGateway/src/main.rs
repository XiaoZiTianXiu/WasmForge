// SPDX-License-Identifier: MIT OR Apache-2.0

use clap::Parser;
use ipnet::IpNet;
use std::net::SocketAddr;
use std::path::PathBuf;
use std::sync::Arc;
use tokio::net::TcpListener;
use tokio_rustls::TlsAcceptor;
use wasm_net_gateway::policy::GatewayPolicy;
use wasm_net_gateway::tls::LoadedTlsMaterial;
use wasm_net_gateway::{run_websocket_server, run_webtransport_server, GatewayState};

#[derive(Parser, Debug)]
#[command(
    name = "wasm-net-gateway",
    version,
    about = "Standalone WebTransport (HTTP/3 datagrams) + WebSocket UDP relay for WasmForge / UE 5.9 Wasm multiplayer"
)]
struct Args {
    /// TCP bind address for WebSocket (WS / WSS) fallback listener.
    #[arg(long, default_value = "127.0.0.1:8889")]
    ws_bind: SocketAddr,

    /// UDP bind address for HTTP/3 WebTransport datagram listener (requires TLS or --self-signed-dev).
    #[arg(long, default_value = "127.0.0.1:8890")]
    wt_bind: SocketAddr,

    /// Disable the HTTP/3 WebTransport listener (run WebSocket listener only).
    #[arg(long, default_value_t = false)]
    disable_webtransport: bool,

    /// Path to TLS certificate PEM file (enables WSS and WebTransport).
    #[arg(long)]
    tls_cert: Option<PathBuf>,

    /// Path to TLS private key PEM file.
    #[arg(long)]
    tls_key: Option<PathBuf>,

    /// Generate an ephemeral 10-day ECDSA self-signed dev certificate and print its SHA-256 base64 hash for WebTransport serverCertificateHashes.
    #[arg(long, default_value_t = false)]
    self_signed_dev: bool,

    /// Comma-separated IPv4/IPv6 CIDR allowlist for relayed UDP game servers.
    #[arg(long, value_delimiter = ',', default_values_t = vec![
        "127.0.0.0/8".to_string(),
        "10.0.0.0/8".to_string(),
        "172.16.0.0/12".to_string(),
        "192.168.0.0/16".to_string(),
        "100.64.0.0/10".to_string(),
    ])]
    allow_cidr: Vec<String>,

    /// Optional comma-separated list of permitted destination UDP ports (empty = any non-zero port in allowed CIDRs).
    #[arg(long, value_delimiter = ',')]
    allow_port: Vec<u16>,

    /// Optional comma-separated list of allowed browser Origin headers (empty = allow any origin).
    #[arg(long, value_delimiter = ',')]
    allow_origin: Vec<String>,

    /// Optional shared authentication token (checked via ?token= or Authorization: Bearer).
    #[arg(long, env = "WASM_NET_GATEWAY_TOKEN")]
    auth_token: Option<String>,

    /// Enable /beacon LAN discovery broadcast relay.
    #[arg(long, default_value_t = false)]
    allow_beacon: bool,

    /// Enable /v1/trace WebSocket-to-TCP relay for live desktop Unreal Insights profiling.
    #[arg(long, default_value_t = false)]
    allow_trace: bool,

    /// Default Unreal Insights TCP collector address for /v1/trace relay.
    #[arg(long, default_value = "127.0.0.1:1981")]
    insights_upstream: SocketAddr,

    /// Maximum concurrent client relay sessions.
    #[arg(long, default_value_t = 256)]
    max_sessions: usize,

    /// Idle session timeout in seconds.
    #[arg(long, default_value_t = 300)]
    idle_timeout_secs: u64,

    /// Maximum datagram payload size in bytes.
    #[arg(long, default_value_t = 1500)]
    max_datagram_bytes: usize,
}

#[tokio::main]
async fn main() -> Result<(), Box<dyn std::error::Error>> {
    let _ = rustls::crypto::ring::default_provider().install_default();
    let args = Args::parse();

    let mut allowed_cidrs = Vec::new();
    for raw in &args.allow_cidr {
        let parsed: IpNet = raw
            .parse()
            .map_err(|e| format!("invalid CIDR '{raw}': {e}"))?;
        allowed_cidrs.push(parsed);
    }

    let policy = GatewayPolicy {
        allowed_cidrs,
        allowed_ports: args.allow_port.clone(),
        allowed_origins: args.allow_origin.clone(),
        auth_token: args.auth_token.clone(),
        max_sessions: args.max_sessions,
        idle_timeout_secs: args.idle_timeout_secs,
        max_datagram_bytes: args.max_datagram_bytes,
        allow_beacon: args.allow_beacon,
        beacon_ports: vec![14001],
        allow_trace: args.allow_trace,
        insights_upstream: args.insights_upstream,
    };

    let tls_material = match (&args.tls_cert, &args.tls_key) {
        (Some(cert), Some(key)) => Some(LoadedTlsMaterial::from_pem_files(cert, key)?),
        (None, None) if args.self_signed_dev => {
            let hosts = vec![
                "localhost".to_string(),
                "127.0.0.1".to_string(),
                args.wt_bind.ip().to_string(),
            ];
            let mat = LoadedTlsMaterial::generate_self_signed_dev(&hosts)?;
            println!("[WasmNetGateway] Ephemeral self-signed ECDSA dev cert SHA-256 (base64): {}", mat.sha256_base64);
            println!("[WasmNetGateway] Pass to browser game: -WebTransportRelay=https://{} -WebTransportCertHash={}", args.wt_bind, mat.sha256_base64);
            Some(mat)
        }
        (Some(_), None) | (None, Some(_)) => {
            return Err("both --tls-cert and --tls-key must be specified together".into());
        }
        (None, None) => None,
    };

    let state = GatewayState::new(policy);

    let tls_acceptor = match &tls_material {
        Some(mat) => Some(TlsAcceptor::from(Arc::new(mat.to_rustls_server_config()?))),
        None => None,
    };

    let ws_listener = TcpListener::bind(args.ws_bind).await?;
    let ws_scheme = if tls_acceptor.is_some() { "wss" } else { "ws" };
    println!("[WasmNetGateway] WebSocket relay listening on {ws_scheme}://{}", args.ws_bind);

    let ws_state = Arc::clone(&state);
    let ws_task = tokio::spawn(async move {
        if let Err(e) = run_websocket_server(ws_listener, tls_acceptor, ws_state).await {
            eprintln!("[WasmNetGateway][WS] fatal error: {e}");
        }
    });

    if !args.disable_webtransport {
        if let Some(mat) = tls_material {
            let identity = mat.to_wtransport_identity()?;
            println!("[WasmNetGateway] WebTransport (HTTP/3 datagrams) listening on https://{}", args.wt_bind);
            let wt_state = Arc::clone(&state);
            let wt_bind = args.wt_bind;
            tokio::spawn(async move {
                if let Err(e) = run_webtransport_server(wt_bind, identity, wt_state).await {
                    eprintln!("[WasmNetGateway][WT] fatal error: {e}");
                }
            });
        } else {
            println!("[WasmNetGateway] WebTransport disabled (supply --tls-cert/--tls-key or --self-signed-dev to enable HTTP/3 datagrams).");
        }
    }

    tokio::signal::ctrl_c().await?;
    ws_task.abort();
    println!("[WasmNetGateway] Shutting down cleanly.");
    Ok(())
}
