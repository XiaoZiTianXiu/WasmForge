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

- **Win64 `LyraEditor` Development**: `Result: Succeeded` (5.66 s incremental after `UE_LOGF` `%ls` fix)
- **Wasm64 `LyraGame` Development**: `Result: Succeeded` (41.13 s incremental after `EM_ASM_INT` `indexOf("Chrome/")` fix)
- **Rust Cargo Tests & Release**: `WasmNetGateway` **5/5**, `wasmforge-cli` **14/14** (incl. 5 `xinchuang::tests`), `wasmforge-delta-wasm` **1/1**, `wasmforge-cli --release` built cleanly
- **Node Tests**: `syntax_floor.mjs` ES2020 **all passed**, `domestic_xinchuang_matrix.mjs` **12/12 passed**, `TestMovieCaptureMuxer.js` **WebM + fMP4 PASS**
- **Python Audits & Self-Tests**: `WasmForgeAudit.py` **0 violations**, `WasmSpatialChunks.py` **5/5**, `WasmStageAnalyzer.py` **4/4 (7 presets)**, `WasmPrewarmCapture.py` **PASS**
- **Shell Scripts**: LF verified + `bash -n` OK on `launch_chromium_uos_kylin.sh`, `package_xinchuang_kiosk.sh`, and `build_xinchuang_linux.sh` (`--check-env` dry-run OK)
