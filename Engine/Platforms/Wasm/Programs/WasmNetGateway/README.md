# WasmNetGateway

Standalone, clean-room **WebTransport (HTTP/3 unreliable datagrams) + WebSocket (WS/WSS)** UDP relay server for **WasmForge** and Unreal Engine 5.9 Wasm multiplayer.

- **License**: Dual-licensed under **MIT OR Apache-2.0** (standalone non-derivative tool).
- **Zero Fork Dependencies**: Built strictly on standard crates.io Rust crates (`tokio`, `wtransport`, `tokio-tungstenite`, `rustls`, `rcgen`).
- **Protocol Compatible**: Implements UE 5.9's `/udp?to=<ipv4>:<port>` and optional `/beacon?port=<port>` contracts over both HTTP/3 WebTransport datagrams (eliminating TCP head-of-line blocking) and WS/WSS fallback.

## Build & Test
```bash
cargo test
cargo build --release
```

## Quick Start (Local Development with WebTransport + WSS)
```bash
cargo run --release -- --self-signed-dev --allow-port 7777
```
The gateway prints the 10-day ECDSA certificate's SHA-256 base64 fingerprint so Chromium/Firefox clients can connect with:
```text
-WebTransportRelay=https://127.0.0.1:8890 -WebTransportCertHash=<BASE64_SHA256> -WebRelay=wss://127.0.0.1:8889
```

## Production Example
```bash
./target/release/wasm-net-gateway \
  --ws-bind 0.0.0.0:8889 \
  --wt-bind 0.0.0.0:8890 \
  --tls-cert /etc/ssl/fullchain.pem \
  --tls-key /etc/ssl/privkey.pem \
  --allow-cidr 10.0.0.0/8 \
  --allow-port 7777 \
  --allow-origin https://game.example.com \
  --auth-token "$WASM_NET_GATEWAY_TOKEN"
```
