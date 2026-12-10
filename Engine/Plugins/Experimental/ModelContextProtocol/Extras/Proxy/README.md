# unreal-mcp-proxy

Stdio bridge between an MCP client and the Unreal Editor MCP server. Keeps the client-facing connection alive across editor restarts. The proxy stores Unreal's last complete `tools/list` result. It serves that result while Unreal is unavailable. The proxy also emits `notifications/tools/list_changed` after reconnect.

## Install / uninstall

```
Bin/<Platform>/unreal_mcp_proxy[.exe] [--mcp-json PATH] install
Bin/<Platform>/unreal_mcp_proxy[.exe] [--mcp-json PATH] uninstall
```

Run from this directory (the `Proxy` directory). On Windows you may need the explicit `.\` prefix (e.g. `.\Bin\Win64\unreal_mcp_proxy.exe install`) since `PATH` lookup does not include the current directory by default.

`install` rewrites `.mcp.json` to launch the proxy in place of UE's http entry, embedding UE's full entry under `_upstreamEntry` so `uninstall` can restore it verbatim.

`--mcp-json PATH` points at a specific `.mcp.json` and is required when the proxy binary does not live inside the same workspace tree as the project (e.g. licensees with the engine and their project in separate trees). The path is baked into the registered command's args so the runtime proxy receives it without needing to rediscover the file.

Without `--mcp-json`, the proxy walks up from the binary's directory looking for `.mcp.json`.

If an in-editor integration rewrites `.mcp.json` on activation (e.g. the `ClaudeCode` plugin's `Edit > Editor Preferences > Claude Code > Write Client Configuration`), disable that setting so the editor stops clobbering the proxy entry.

## Usage

After `install`, restart the MCP client. The proxy is spawned via stdio and runs transparently. Legacy `initialize` first attempts an upstream handshake with a 10-second timeout. The proxy forwards the complete upstream initialization result without changing its fields. This includes `instructions`, `_meta`, `capabilities`, `serverInfo`, and any future fields. Only the response ID changes to match the client's request. The proxy sends this response before it refreshes the catalog. If the handshake fails, the proxy answers locally with its own identity and tool capabilities. Request-metadata negotiation passes through to UE. The proxy reconnects on connection loss and reports clean JSON-RPC errors when UE is unreachable. Independent downstream handlers keep cancellation and shutdown responsive during long Unreal calls. Logs go to stderr. Pass `-v` for debug output.

The proxy does not keep a separate protocol version list. UE accepts or rejects the client's selected version.

The proxy stores catalogs under the directory returned by Go's `os.UserCacheDir()`. This selects `%LocalAppData%` on Windows, `$HOME/Library/Caches` on macOS, and `$XDG_CACHE_HOME` or `$HOME/.cache` on Linux. The cache scope includes the configuration path, proxy path, engine build identity, and MCP protocol version. Port changes do not change the scope. The proxy replaces the cache only after it receives every catalog page from Unreal.

The cache uses the client's protocol version from `initialize` or request metadata. Before an upstream connection exists, the proxy returns a stored catalog immediately and starts connection probes. It does not wait for negotiation before this cached response. This is a temporary compatibility measure for clients that retain their initial catalog. Those clients can retain an older catalog even when Unreal is online. A successful connection refreshes the stored catalog for later connections.

Cached pagination uses a frozen snapshot and proxy-owned cursors. Recovery cannot replace pages within that snapshot. A new cached traversal expires the previous traversal's cursors. Expired cursors return an error instead of switching catalogs.

Without a stored catalog or an upstream connection, the proxy advertises only `unreal_mcp_status`. This tool reports whether the proxy holds an initialized upstream session. It does not test current reachability. Connection setup emits `notifications/tools/list_changed` for both foreground and background recovery. Clients must fetch `tools/list` again to discover the available tools. A client that ignores this notification can retain the status-only catalog after Unreal becomes available.

Failed readers and writers can remove only their own upstream connection. A failure from an old connection cannot close its replacement.

Endpoint changes start background recovery. Each proxy reads the preserved `_upstreamEntry`, including updates written by another proxy. Session cleanup has a separate one second DELETE timeout. Private handshake and catalog requests use process-specific IDs. Late private responses do not reach the client.

## Current limits

An empty cache cannot solve a client's failure to refresh tools after `notifications/tools/list_changed`. The client must implement that refresh.

The current raw Go SDK connection does not start a standalone upstream SSE stream. Request-metadata protocols carry their version on each request. Proxy-generated recovery notifications still work. Idle upstream catalog notifications need separate transport work. Cached catalogs refresh during connection setup, not after every live catalog change.

## Build

```
go run ./cmd/build_all
```

Produces statically linked binaries under `Bin/{Win64,Mac,Linux,LinuxArm64}/`. No runtime dependencies.

## Checks

Run before submitting. `goimports` and `staticcheck` need a one-time `go install`; the rest ship with the Go toolchain.

```
go install golang.org/x/tools/cmd/goimports@latest
go install honnef.co/go/tools/cmd/staticcheck@latest

gofmt -l .
goimports -l .
go vet ./...
staticcheck ./...
go test ./...
```

Empty output from `gofmt` / `goimports` / `vet` / `staticcheck` is the pass signal. Add `-w` to `gofmt` / `goimports` to rewrite in place.

Tests live alongside the implementation under `cmd/unreal_mcp_proxy/`. `config_test.go` covers `.mcp.json` discovery and atomic writes. `catalog_cache_test.go` covers cache scope, persistence, and paginated capture. `proxy_test.go` covers proxy state and forwarding through a fake `mcp.Connection`.

External protocol tests live in the separate Go module under `../Tests/`. See its [README](../Tests/README.md) for reference-server, comparison, and SDK interoperability commands.
