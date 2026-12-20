# WasmForge 24-Hour Domestic OS / CPU / GPU Continuous Optimization Plan (H0–H24)

This document tracks WasmForge's 6-wave engineering roadmap and execution results for full-stack Chinese domestic OS, CPU, GPU, and browser adaptation on top of official Unreal Engine `5.9.0-release` (`Engine/Platforms/Wasm`).

## Target Coverage Matrix

| Layer | Supported Families |
|---|---|
| **Domestic OS** | UOS (统信), KylinOS (银河麒麟), openKylin, Deepin, openEuler, HarmonyOS PC / ArkWeb (5.x M114 / 6.0 M132), NFS (方德) |
| **Domestic CPUs** | Loongson LoongArch64 (3A5000 / 3A6000 / 3C6000, 16 KiB pages), Kunpeng ARM64 (920), Phytium ARM64 (D2000 / S5000C), Huawei Kirin, Hygon C86, Zhaoxin KX/KH, RISC-V (`riscv64`) |
| **Domestic GPUs** | Moore Threads MTT (`0x1ED5`), Innosilicon Fenghua (`0x1FDE` / `0x1F66` / `0x1F0A`), Biren, MetaX (`0x1F6C`), Lisuan, Iluvatar (`0x1E3E`), Vastai, Jingjia Micro JM (`0x0731`), Glenfly Arise (`0x6766`), Zhaoxin (`0x1D17`), Huawei Maleoon (`0x19E5`), Loongson GPU (`0x0014`), Phytium |
| **Domestic Browsers** | ArkWeb, QAX Browser, 360 Browser, UOS Browser, LoongBrowser, Kylin Browser, Huawei Browser, RedLotus, Chromium 124–132 |

## 6-Wave Execution Tracker

| Wave | Window | Focus | Key Artifacts | Status | Verified |
|---|---|---|---|---|---|
| **Wave 1** | H0–H4 | WebGPU Compatibility Mode fallback, Chromium 124–132 `unorm8x4-bgra` fallback, expanded domestic GPU PCI/TBDR detection | `WebGPUPrivate.h`, `WebGPUDevice.cpp`, `WebGPUFormats.cpp`, `wasm-compat.js` | **Completed** | Win64 + Wasm64 + 12/12 matrix |
| **Wave 2** | H4–H8 | Domestic CPU arch detection, many-core worker cap, 16 KiB / low-RAM memory ladder (`3072 MB` rung), LoongArch64 `wasm32` routing, opt-in `-WasmRelaxedSimd` | `wasm-profile.js`, `wasm-loader.js`, `wasm-compat.js`, `WasmPlatformMisc.cpp`, `WasmTargetRules.cs`, `WasmToolChain.cs` | **Completed** | Win64 + Wasm64 + 12/12 matrix |
| **Wave 3** | H8–H12 | ETC2 texture compression, per-vendor GPU CVars, anti-TDR prewarm pacing (`r.WebGPU.DomesticPrewarmBatchLimit`), `?compat=1` WGSL compile latency bench, 3 new Xinchuang presets | `WebGPUDevice.cpp`, `WebGPUFormats.cpp`, `WebGPUPipelines.cpp`, `wasm-compat.js`, `WasmStageAnalyzer.py` | **Completed** | Win64 + Wasm64 + 7-preset self-test |
| **Wave 4** | H12–H16 | Auto Vulkan ICD discovery + `ldd` health check, Windows PCI/hybrid GPU check & `--compat-mode`/`--gl`, air-gapped kiosk packager, HarmonyOS ArkWeb kit | `launch_chromium_uos_kylin.sh`, `launch_chromium_windows_domestic.bat`, `package_xinchuang_kiosk.sh`, `harmonyos_arkweb_config.json`, `DomesticGPU/README.md` | **Completed** | LF + `bash -n` OK |
| **Wave 5** | H16–H20 | Rust `wasmforge-cli xinchuang-audit` (8 checks, 0–100 score, A–D grade), Linux cross-compile script (`x86_64`/`aarch64`/`loongarch64`), GitHub Actions CI expansion | `wasmforge-cli/src/xinchuang.rs`, `main.rs`, `build_xinchuang_linux.sh`, `wasmforge-hygiene.yml` | **Completed** | Cargo 14/14 + release + `--check-env` |
| **Wave 6** | H20–H24 | 12-environment Node VM matrix test, full Win64 + Wasm64 + Rust + Python + Node verification, docs & Wiki publish, green CI | `domestic_xinchuang_matrix.mjs`, `DomesticGPUCompatibility.md`, `README*.md`, Wiki | **Completed** | ES2020 + 12/12 + Audit 0 violations |

## Verification Summary

### Phase 1 (Waves 1–6, `c9167469d` / `2624d70b0`)
- **Win64 `LyraEditor` Development**: `Result: Succeeded` (5.66 s incremental)
- **Wasm64 `LyraGame` Development**: `Result: Succeeded` (41.13 s incremental)
- **GitHub Actions CI**: Run `50622735117` (3/3 jobs `success`)

### Phase 2 — Deep Engine, Driver, Binary Audit & Live Chromium Verification (Waves 7–14)

| Wave | Focus | Key Artifacts | Status | Verified |
|---|---|---|---|---|
| **Wave 7** | Real `unorm8x4` BGRA→RGBA (`.zyxw`) vertex color swizzle (struct + direct `@location(N)` inputs, cached per `(VS, PS, BgraColorMask)`) | `WebGPUPipelines.cpp` | **Completed** | Win64 + Wasm64 + live Chromium 3D Lobby colors verified |
| **Wave 8** | Real WebGPU Compatibility Mode spec compliance (`WGPUCompatibilityModeLimits` chained on `requiredLimits`, `WGPUTextureBindingViewDimension` chaining, `CubeArray` downgrade, `vsStorageBuf==0` `UseGPUScene` guard, `dpdxFine`/`dpdyFine`/`fwidthFine` rewrite) | `WebGPUPrivate.h`, `WebGPUDevice.cpp`, `WebGPUResources.cpp`, `WebGPUBindGroups.cpp` | **Completed** | Live Chromium `?compat-mode=1` 3D Lobby (0 validation errors) |
| **Wave 9** | Standalone zero-SDK C11 `VK_LAYER_WASMFORGE_domestic` Vulkan Implicit Layer (device reordering, extension sanitizer, persistent `VkPipelineCache`) + 4th CI job | `Programs/WasmForgeVulkanLayer/` (`CMakeLists.txt`, `src/wasmforge_vk_layer.c`, `tests/test_layer_mock_icd.c`, `scripts/*.sh`), `wasmforge-hygiene.yml` | **Completed** | MSVC CMake 0 warnings + CTest PASS (0.04 s) |
| **Wave 10** | Deep Rust CLI: `wgsl-lint --compat-mode/--domestic` (`naga` AST), new `inspect-wasm` (LLVM `target_features` custom section), upgraded `xinchuang-audit` (passive `<a href>` skip + Check 9 binary caps) | `wasmforge-cli/src/{wgsl.rs,wasm_inspect.rs,xinchuang.rs,main.rs}` | **Completed** | Cargo `25/25` (`PackagedLyraV2`: `83/100 Grade B`, `inspect-wasm` `6/6 PASS`) |
| **Wave 11** | Editor Settings (`bEnableCompatibilityModeFallback`, `bUseWasmRelaxedSimd`, `DomesticPrewarmBatchLimit`), UAT auto-archiving (`package_xinchuang_kiosk.sh`, `harmonyos_arkweb_config.json`, upgraded `play-*-uos-kylin.sh`), `ue-compat-mode-fallback` meta, localized Chinese no-adapter cards, 14-scenario matrix | `WasmTargetSettings.h`, `WasmTargetRules.cs`, `WasmPlatform.Automation.cs`, `index.html`, `wasm-compat.js`, `domestic_xinchuang_matrix.mjs` | **Completed** | UAT `PackagedLyraV2` archive verified + **14/14** matrix PASS |
| **Wave 12** | Enterprise custom-browser & intranet deployment kit (CEF, Electron, air-gapped Nginx, systemd kiosk) | `Build/Tools/DomesticGPU/enterprise/*`, `DomesticGPU/README.md` | **Completed** | Audited clean (`0` violations) |
| **Wave 13** | Live Chromium 152 (NVIDIA Lovelace, DXC) end-to-end verification on freshly re-cooked `PackagedLyraV2` (Brotli q5 `3.99 s`, `-59.7%`) | `?compat=1` (11/11 pass, 0 errors), `?compat-mode=1` (3D Lobby, 0 errors), `?args=-WebGPUNoBgraVertexFormat&domestic=safe` (3D Lobby colors accurate, 0 errors) | **Completed** | Verified live with host screenshot |
| **Wave 14** | Full gate re-check, docs/Wiki sync, push & 4-job green CI | Docs, Wiki, `wasmforge-hygiene.yml` | **Completed** | See GitHub Actions CI badge |
