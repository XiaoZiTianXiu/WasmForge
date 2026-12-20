# WasmForge Domestic GPU / OS Launch & Integration Kit

Self-contained helpers for deploying WasmForge WebGPU applications across Chinese domestic operating systems, CPUs, and GPUs:

| File | Purpose |
|---|---|
| `launch_chromium_uos_kylin.sh` | Linux / 统信 UOS / 银河麒麟 KylinOS / openKylin / Deepin / openEuler / 方德 launcher with automatic Vulkan ICD selection (`VK_ICD_FILENAMES`), `ldd` missing-lib detection, 16 KiB/64 KiB page check, Wayland Ozone detection, `--compat-mode` ANGLE GL fallback, `--kiosk`, and `--check-json` |
| `launch_chromium_windows_domestic.bat` | Windows launcher with PCI Vendor ID inspection (Moore Threads, Jingjia, Glenfly, Zhaoxin, Innosilicon, Huawei Maleoon, Loongson, MetaX, Iluvatar), domestic browser discovery (Chrome, Edge, 360Chrome, QAXBrowser), `--vulkan`, `--gl`, and `--compat-mode` |
| `package_xinchuang_kiosk.sh` | Air-gapped offline kiosk packager combining a staged Wasm directory + Linux `wasmforge-cli` binary into a `.desktop` + `run-kiosk.sh` bundle |
| `harmonyos_arkweb_config.json` | HarmonyOS 5.x/6.0 ArkWeb integration template (COOP/COEP headers, ASTC + `-WasmDualArch` `wasm32`, `-WebGPUNoBgraVertexFormat` for M132) |
| `enterprise/cef_xinchuang_switches.h` | Drop-in CEF `OnBeforeCommandLineProcessing` switch helper (`vulkan` / `gl` Compatibility Mode) |
| `enterprise/electron_xinchuang_gpu.js` | Drop-in Electron GPU switch & COOP/COEP `webRequest` isolation helper |
| `enterprise/nginx_xinchuang_airgap.conf` | Air-gapped intranet Nginx config (`COOP/COEP/CORP`, `brotli_static`, `.wasm` MIME, Range 206) |
| `enterprise/kylin_uos_systemd_kiosk.service` | Systemd user unit for 24/7 auto-restarting Xinchuang kiosk deployments |

See also `Engine/Platforms/Wasm/Programs/WasmForgeVulkanLayer/` for the standalone `VK_LAYER_WASMFORGE_domestic` Vulkan implicit layer (device reordering, extension sanitizer, persistent `VkPipelineCache`).

## Quick Diagnostics
```bash
# Linux / UOS / Kylin JSON hardware & Vulkan ICD check
bash launch_chromium_uos_kylin.sh --check-json

# Package offline intranet kiosk bundle
bash package_xinchuang_kiosk.sh --stage ./Wasm --cli ./wasmforge-cli-linux --out ./MyApp-Kiosk --name MyApp
```
