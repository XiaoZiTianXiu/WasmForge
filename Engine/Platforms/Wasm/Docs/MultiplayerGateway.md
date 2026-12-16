# WasmForge Multiplayer — WebTransport + WebSocket Gateway (`WasmNetGateway`)

WasmForge upgrades UE 5.9's lock-free `SocketSubsystemWasm` (`FSlotRing`) with **HTTP/3 WebTransport unreliable datagrams** (eliminating TCP head-of-line blocking on lossy networks) and **automatic WebSocket (`wss://` / `ws://`) fallback**, backed by the standalone, MIT/Apache-2.0 Rust server **`WasmNetGateway`**.

## Architecture
1. **Browser Client (`SocketSubsystemWasm.cpp`)**:
   - Retains UE's standard `IpNetDriver`, Actor Replication, and RPCs without modifying game networking code.
   - Prefers `WebTransport` unreliable datagrams when `-WebTransportRelay=https://<host>:<port>` is configured and supported by the browser.
   - Transparently falls back to `WebSocket` (`-WebRelay=wss://<host>:<port>`) if WebTransport is unsupported or blocked by a corporate firewall.
   - Supports `-WebRelayToken=<token>` authentication and `-WebTransportCertHash=<base64_sha256>` for self-signed development certificates.
2. **Standalone Rust Relay (`Engine/Platforms/Wasm/Programs/WasmNetGateway/`)**:
   - Pure crates.io dependencies (`tokio`, `wtransport`, `tokio-tungstenite`, `rustls`, `rcgen`), zero third-party engine-fork dependencies.
   - Enforces CIDR allowlists, port allowlists, `Origin` validation, constant-time token auth, session caps, and idle timeouts.
   - Fully compatible with stock Unreal Engine dedicated/listen UDP servers (each browser session maps to its own isolated UDP socket).

See [`Programs/WasmNetGateway/README.md`](../Programs/WasmNetGateway/README.md) for build, test, and production deployment commands.
