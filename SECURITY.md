# Security Policy

## Reporting a Vulnerability
Please report security vulnerabilities (such as CIDR/Origin bypasses in `WasmNetGateway`, cross-origin isolation regressions, or secret leaks in crash reports) privately via GitHub Security Advisories on the repository rather than opening a public issue.

## Security Hardening Defaults
- `WasmNetGateway` denies non-private UDP targets by default (`--allow-cidr` defaults to RFC1918 + loopback + CGNAT), disables `/beacon` unless `--allow-beacon` is explicitly passed, and supports constant-time `--auth-token` and `--allow-origin` enforcement.
- Wasm builds strip local machine paths via `-ffile-prefix-map` by default.
