# wasmforge-cli

Standalone, zero-Python single-binary Rust toolchain for **WasmForge** (Unreal Engine 5.9 WebAssembly + WebGPU), independently dual-licensed under **MIT OR Apache-2.0**.

## Capabilities

| Subcommand | Replaces / Enhances | Highlights |
|---|---|---|
| `wasmforge-cli serve` | `serve.py` | Zero-Python COOP/COEP/CORP HTTP server, Range `206`, transparent `.br` negotiation, `/__ue/session` SSE auto-exit, DNS-rebinding guard |
| `wasmforge-cli prewarm capture` / `pack` | `WasmPrewarmCapture.py` + `prewarm_pack.py` | One-click browser PSO capture (`POST /__wasmforge/prewarm-save`), native WebAssembly `code_hash` & stamp calculation, atomic stage install + `<Project>/Build/Wasm/PipelinePrewarm/` writeback |
| `wasmforge-cli compress` | Sequential Brotli packaging | Multi-core `rayon` parallel Brotli (q1–q11) with freshness skip & `wasm-cache.json` `.br` refresh |
| `wasmforge-cli check` | `check_stage.py` | Multi-core parallel SHA-1, size, `.br` sidecar, and unlisted-file stage integrity verifier |
| `wasmforge-cli analyze` | `WasmStageAnalyzer.py` | Raw vs wire size breakdown, First-Paint transfer time estimates, and lightweighting recommendations |
| `wasmforge-cli wgsl-lint` | *New* (powered by `naga`) | Static WGSL parser/validator for `.wgsl` files & `WebGPUPrewarm-*.json` shader modules + domestic/mobile GPU portability warnings |

## Build & Test

```bash
cd Engine/Platforms/Wasm/Programs/wasmforge-cli
cargo test
cargo build --release
```

When built (`target/release/wasmforge-cli.exe` or `target/release/wasmforge-cli`), UAT (`WasmPlatform.Automation.cs`) automatically detects and bundles `wasmforge-cli` into archived web builds so end-users can double-click `Play_<Game>.bat` or `Capture_Prewarm_<Game>.bat` with **zero Python installation required** (and automatically falls back to Python scripts if `wasmforge-cli` is not built).

## Examples

```bash
# Serve a staged build with COOP/COEP and auto-open default browser
wasmforge-cli serve --root Saved/StagedBuilds/Wasm --port 8910 --port-tries 10 --open "index.html?ue-session=1" --exit-after-session 10

# Parallel Brotli-11 compression across all CPU cores
wasmforge-cli compress --stage Saved/StagedBuilds/Wasm --quality 11

# Fast parallel integrity check
wasmforge-cli check Saved/StagedBuilds/Wasm

# One-click WebGPU PSO capture & auto-writeback to your UE project
wasmforge-cli prewarm capture --stage Saved/StagedBuilds/Wasm --project-dir /path/to/MyGame

# Validate every WGSL shader embedded in a prewarm pack with naga
wasmforge-cli wgsl-lint Build/Wasm/PipelinePrewarm/WebGPUPrewarm-SF_WEBGPU_SM5.json
```
