# wasmforge-cli

Standalone, zero-Python single-binary Rust toolchain for **WasmForge** (Unreal Engine 5.9 WebAssembly + WebGPU), independently dual-licensed under **MIT OR Apache-2.0**.

## Capabilities

| Subcommand | Replaces / Enhances | Highlights |
|---|---|---|
| `wasmforge-cli serve` | `serve.py` | Zero-Python COOP/COEP/CORP HTTP server, Range `206`, transparent `.br` negotiation, `/__ue/session` SSE auto-exit, DNS-rebinding guard, `--log-json <file>` byte-range tracer, and loopback `/__wasmforge/editor-camera` SSE relay for live Unreal Editor viewport camera sync |
| `wasmforge-cli prewarm capture` / `pack` | `WasmPrewarmCapture.py` + `prewarm_pack.py` | One-click browser PSO capture (`POST /__wasmforge/prewarm-save`), **`naga`-verified WGSL minification** (default on; opt out via `--no-minify-wgsl`), native WebAssembly `code_hash` & stamp calculation, atomic stage install + `<Project>/Build/Wasm/PipelinePrewarm/` writeback |
| `wasmforge-cli compress` | Sequential C# Brotli packaging | Multi-core `rayon` parallel Brotli (q1–q11) with freshness skip, `wasm-cache.json` `.br` refresh, and **`--skip-containers`** mode wired directly into UAT `WriteBrotliSiblings()` (`~5–10×` faster packaging) |
| `wasmforge-cli check` | `check_stage.py` | Multi-core parallel SHA-1, size, `.br` sidecar, `wasm-delta.json` / `patches/*.wfdelta`, and unlisted-file stage integrity verifier |
| `wasmforge-cli analyze` | `WasmStageAnalyzer.py` | Raw vs wire size breakdown, First-Paint transfer time estimates, and lightweighting recommendations |
| `wasmforge-cli wgsl-lint` | *New* (powered by `naga`) | Static WGSL parser/validator for `.wgsl` files & `WebGPUPrewarm-*.json` shader modules + `--compat-mode` (`dpdxFine`, `sample_mask`/`sample_index`, `texture_cube_array`, VS storage, `bgra8unorm` storage) and `--domestic` (workgroup `>16 KiB` / `>256` invocations) AST checks |
| `wasmforge-cli inspect-wasm` | *New* (zero-dep LEB128) | Inspects `.wasm` Memory/Import/Code/Data + LLVM `target_features` custom section (`memory64`/`wasm32`, `shared`, `simd128`, `relaxed-simd`, `atomics`, `bulk-memory`, `exception-handling`) and emits 6-target domestic OS/CPU/browser verdicts |
| `wasmforge-cli xinchuang-audit` | *New* | Automated domestic OS/CPU/GPU & air-gapped intranet readiness audit (`0–100` score, `A–D` grade, 8 scored checks + advisory `.wasm` binary capability check) |
| `wasmforge-cli symbolicate` | *New* | Offline crash stack symbolicator using Emscripten `.symbols` / `.psym` debug files |
| `wasmforge-cli diff` / `patch` | *New* (WFDP v1 rolling-hash) | Generates binary delta patches (`patches/*.wfdelta` + `.br` + `wasm-delta.json`) between two staged builds so returning browsers patch OPFS blobs instead of re-downloading full `.wasm` / `.utoc` files |
| `wasmforge-cli relayout` | *New* (UE 5.9 IoStore `.utoc`/`.ucas`) | Parses `--log-json` boot byte-range traces, physically reorders hot compressed blocks to offset `0` in `.ucas` (preserving exact `.ucas` byte length) and rewrites `.utoc` offsets for UAT `-WasmRelayoutDir=` |

## Build & Test

```bash
cd Engine/Platforms/Wasm/Programs/wasmforge-cli
cargo test
cargo build --release
```

When built (`target/release/wasmforge-cli.exe` or `target/release/wasmforge-cli`), UAT (`WasmPlatform.Automation.cs`) automatically detects `wasmforge-cli` to:
1. Run multi-core parallel Brotli (`compress --skip-containers`) directly inside `Package()` (`~3.9s` vs 40–60s+ sequential C# on Lyra, with automatic C# fallback if absent),
2. Run post-package `wgsl-lint` across any staged `WebGPUPrewarm-*.json` packs, and
3. Bundle `wasmforge-cli` into archived web builds so end-users can double-click `Play_<Game>.bat` or `Capture_Prewarm_<Game>.bat` with **zero Python installation required** (automatically falling back to Python scripts if `wasmforge-cli` is not built).

## Examples

```bash
# Serve a staged build with COOP/COEP, auto-open default browser, and record boot Range trace
wasmforge-cli serve --root Saved/StagedBuilds/Wasm --port 8910 --port-tries 10 --open "index.html?ue-session=1" --exit-after-session 10 --log-json boot-trace.ndjson

# Parallel Brotli-11 compression across all CPU cores
wasmforge-cli compress --stage Saved/StagedBuilds/Wasm --quality 11

# Fast parallel integrity check
wasmforge-cli check Saved/StagedBuilds/Wasm

# One-click WebGPU PSO capture & auto-writeback (with naga-verified WGSL minification)
wasmforge-cli prewarm capture --stage Saved/StagedBuilds/Wasm --project-dir /path/to/MyGame

# Validate every WGSL shader embedded in a prewarm pack with Compatibility Mode & domestic GPU checks
wasmforge-cli wgsl-lint --compat-mode --domestic Build/Wasm/PipelinePrewarm/WebGPUPrewarm-SF_WEBGPU_SM5.json

# Inspect a .wasm binary for Memory64/wasm32, target_features, and domestic browser verdicts
wasmforge-cli inspect-wasm Saved/StagedBuilds/Wasm/MyGame/Binaries/Wasm/MyGame.wasm

# Audit a staged build for domestic OS/CPU/GPU & air-gapped intranet readiness (0-100 score)
wasmforge-cli xinchuang-audit Saved/StagedBuilds/Wasm

# Generate WFDP binary delta hot-update patches between v1 and v2 staged builds
wasmforge-cli diff --old Stage_v1/Wasm --new Stage_v2/Wasm --quality 11
wasmforge-cli patch --base Stage_v1/Wasm/MyGame.wasm --patch Stage_v2/Wasm/patches/<hash>.wfdelta --out /tmp/MyGame.wasm

# Relayout UE 5.9 IoStore .utoc/.ucas containers to move boot-hot blocks to offset 0
wasmforge-cli relayout --stage Saved/StagedBuilds/Wasm --trace boot-trace.ndjson --out Saved/RelayoutWasm
```
