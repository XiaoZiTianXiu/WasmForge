# WasmForge — Independent Fork Notice & Third-Party Disclosures

## 1. Unreal Engine EULA & Independent Fork Disclosure

**WasmForge** is an **independently maintained modified fork of Unreal Engine 5.9** for WebAssembly and WebGPU, maintained independently by **XiaoZiTianXiu** and contributors. WasmForge is **not** affiliated with, endorsed by, sponsored by, or officially supported by Epic Games, Inc.

- **Upstream Base**: Epic Games `UnrealEngine` `5.9.0-release` (`3eff67728f3af055923319b71972e86b39cc77bd`, December 10, 2026).
- **Engine License**: All Epic Code and Modified Code in this repository are governed by the **Unreal Engine End User License Agreement** (December 10, 2026), included in full at [`LICENSE.md`](LICENSE.md) and available at https://www.unrealengine.com/eula.
- **No Additional Restrictions**: In accordance with Section 3 of the Unreal Engine EULA, WasmForge imposes no additional licensing restrictions on Epic Code or Modified Code beyond the Unreal Engine EULA.
- **Trademarks**: Epic, Epic Games, Unreal, Unreal Engine, Lumen, Nanite, Niagara, and their respective logos are trademarks or registered trademarks of Epic Games, Inc. in the United States of America and elsewhere.

## 2. Standalone Independent Components (Non-Derivative Tools)

Certain standalone tools created from scratch in this repository do not derive from or link against Epic Code and carry their own permissive open-source licenses in their respective directories:

| Component | Path | License | Notes |
|---|---|---|---|
| **WasmNetGateway** | `Engine/Platforms/Wasm/Programs/WasmNetGateway/` | MIT OR Apache-2.0 | Standalone Rust WebTransport (HTTP/3) + WebSocket UDP relay for browser multiplayer. Zero external fork dependencies. |
| **wasmforge-cli** | `Engine/Platforms/Wasm/Programs/wasmforge-cli/` | MIT OR Apache-2.0 | Standalone single-binary Rust toolchain: zero-Python COOP/COEP server (with `--log-json` byte-range trace), PSO prewarm capture & `naga`-verified WGSL minifying packer, parallel Brotli-11 compressor, stage integrity checker, size analyzer, `naga` WGSL static linter, WFDP binary delta `diff`/`patch`, and IoStore `.utoc`/`.ucas` boot hot-zone `relayout`. |
| **wasmforge-delta-wasm** | `Engine/Platforms/Wasm/Programs/wasmforge-delta-wasm/` | MIT OR Apache-2.0 | Standalone zero-dependency `no_std`-friendly Rust `wasm32` WFDP v1 binary delta decoder (`wf_delta_target_size` / `wf_delta_apply`) for browser OPFS hot-update patching. |

All other engine modifications under `Engine/` are Modified Code governed by `LICENSE.md`.

## 3. Clean-Room Provenance Statement

WasmForge was created from a fresh, isolated checkout of official Epic Games `5.9.0-release`. All enhancements beyond official UE 5.9.0-release are either:

1. Original code authored by WasmForge maintainers (`XiaoZiTianXiu`), or
2. Clean-room implementations built directly against official UE 5.9 APIs (`Engine/Platforms/Wasm`, `WebGPURHI`, `ShaderFormatWGSL` / `COMPILER_WGSL`) and standard open-source libraries.

No third-party proprietary prebuilt binaries (such as Oodle `.a` archives) are committed to Git; all optional Wasm third-party static libraries (e.g., `MikkTSpace`, Wasm EH builds of `FreeType2` / `libPNG`) are compiled locally from official engine sources via `Engine/Platforms/Wasm/Build/BuildThirdParty.py` into gitignored `Intermediate/` folders.
