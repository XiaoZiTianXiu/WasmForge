# WasmForge Domestic GPU / OS Launch & Integration Kit

Self-contained helpers for deploying WasmForge WebGPU applications across Chinese domestic operating systems, CPUs, and GPUs:

| File | Purpose |
|---|---|
| `launch_chromium_uos_kylin.sh` | Linux / 统信 UOS / 银河麒麟 KylinOS / openKylin / Deepin / openEuler / 方德 launcher with automatic Vulkan ICD selection (`VK_ICD_FILENAMES`), `ldd` missing-lib detection, 16 KiB/64 KiB page check, Wayland Ozone detection, `--compat-mode` ANGLE GL fallback, `--kiosk`, and `--check-json` |
| `launch_chromium_windows_domestic.bat` | Windows launcher with PCI Vendor ID inspection (Moore Threads, Jingjia, Glenfly, Zhaoxin, Innosilicon, Huawei Maleoon, Loongson, MetaX, Iluvatar), domestic browser discovery (Chrome, Edge, 360Chrome, QAXBrowser), `--vulkan`, `--gl`, and `--compat-mode` |
| `package_xinchuang_kiosk.sh` | Air-gapped offline kiosk packager combining a staged Wasm directory + Linux `wasmforge-cli` binary into a `.desktop` + `run-kiosk.sh` bundle |
| `harmonyos_arkweb_config.json` | HarmonyOS 5.x/6.0 ArkWeb integration template (COOP/COEP headers, ASTC + `-WasmDualArch` `wasm32`, `-WebGPUNoBgraVertexFormat` for M132) |

## Quick Diagnostics
```bash
# Linux / UOS / Kylin JSON hardware & Vulkan ICD check
bash launch_chromium_uos_kylin.sh --check-json

# Package offline intranet kiosk bundle
bash package_xinchuang_kiosk.sh --stage ./Wasm --cli ./wasmforge-cli-linux --out ./MyApp-Kiosk --name MyApp
```
