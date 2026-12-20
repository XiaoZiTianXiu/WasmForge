# Zero-Black-Frame & Domestic GPU Performance & Compatibility Guide (零黑块与国产显卡全适配指南)

WasmForge provides first-class **Zero-Black-Frame** rendering, **tiered Chinese Domestic GPU performance unlocking**, driver-stall avoidance, OS launch helpers, and one-click GPU diagnostic export across **Windows** and **Linux (统信 UOS / 银河麒麟 Kylin OS, x86_64 / ARM64 / LoongArch64)**.

---

## 1. Eliminating Transient Black Mosaic / Silhouette Blocks (100% Zero-Black-Frame)

Transient black silhouettes or mosaic blocks on first view come from three main sources:

1. **Async Render Pipeline Draw Skipping (`r.WebGPU.AsyncPipelines=1`)**:
   - Even with `r.WebGPU.SyncDepthWrites=1`, depth-equal base pass / translucency / post-process draws skip while compiling asynchronously—leaving depth populated and color black (`0,0,0`) for several frames.
   - **WasmForge Fix**: **`r.WebGPU.ZeroBlackFrame=1`** (or `-WebGPUZeroBlackFrame`, enabled automatically on all domestic GPUs). Loading-cover prewarm stays fast and asynchronous, while **live frame draws NEVER skip** (even if an async prewarm compile is still in flight, live draws synchronously materialize the PSO immediately).
   - Pair with UE 5.9's **`prewarm_pack.py`** / `ShaderHotList` so 99%+ of PSOs warm the browser's persistent shader cache behind the loading cover.
2. **Experimental Nanite Shading Bins**:
   - Keep WasmForge's default **`r.Nanite.ProjectEnabled=False`** for maximum browser stability and zero bin-culling black tiles.
3. **SSR Temporal History & `R11G11B10` NaN Propagation**:
   - **`r.SSR.Quality=0`** is applied automatically on domestic GPUs (unless explicitly overridden by project/cmdline).

---

## 2. Tiered Domestic GPU Performance Unlock (`WebGPURHI`)

Instead of throttling every domestic GPU to mobile phone limits, WasmForge automatically classifies detected GPUs into two distinct runtime profiles (`WebGPUDevice.cpp`, `WebGPURenderBundles.cpp`, `WebGPUFormats.cpp`):

| Profile | Hardware Families | Automatic RHI & Driver Optimizations |
|---|---|---|
| **`Performance`** (国产高性能独显档) | **Moore Threads (摩尔线程)** MTT S80 / S70 / S90 / S4000 / S3000 / S2000 / S60 / S50 / S30 / X300 (`0x1ED5`), **Innosilicon (芯动风华)** Fenghua 1/2/3 (`0x1FDE`), **Biren (壁仞)**, **MetaX (沐曦)**, **Lisuan (砺算)**, **Iluvatar**, **Vastai** | • **Lifts Mobile Deferred texture streaming pool cap** from `192 MB` (phone tab cap) → **`768 MB`** (bounded by device RAM, heap, and `maxBufferSize`)<br>• **Unlocks `RenderBundles` on ALL tiers** (including SM5) to slash per-draw CPU/driver submit overhead<br>• **Unlocks adapter `DynamicUniformBuffers`** (cuts BindGroup creation churn under high-overhead drivers)<br>• **Prevents 128-bit `RGBA32Float` bandwidth halving** on Mobile Deferred (`Unorm16AsFloat32=0`)<br>• **Disables per-pass `timestampWrites` pipe stalls** (`r.WebGPU.GPUFrameTime=0` unless `-WebGPUGPUTime`)<br>• **Disables risky `subgroups`** unless `-WebGPUForceSubgroups` & enforces **`ZeroBlackFrame=1`** + **`r.SSR.Quality=0`**<br>• **Anti-misdowngrade bench**: strips Chromium IPC latency on wall-timed drivers and keeps discrete cards on Mobile Deferred up to `0.85 ms` instead of wrongly demoting to Forward |
| **`Conservative`** (信创常规独显 / 核显档) | **Jingjia Micro (景嘉微)** JM9 / JM11 / JM7 (`0x0731`), **Glenfly (格兰菲)** Arise (`0x6766`), **Zhaoxin (兆芯)** C-1080 / C-960 / KX / KH (`0x1D17`), **Huawei (华为马良)** Maleoon (`0x19E5`), **Loongson (龙芯)** 7A2000 / 9A1000 / LG100 / LG200 (`0x0014`), **Phytium (飞腾)**, MTT S10 / M | • All bandwidth & stability guards above (**`ZeroBlackFrame=1`**, **`RenderBundles=1`**, **`Unorm16AsFloat32=0`** on all tiers, **`r.SSR.Quality=0`**, **`r.WebGPU.GPUFrameTime=0`**, no subgroups)<br>• **Disables hardware occlusion queries** (`r.AllowOcclusionQueries=0` unless `-WebGPUAllowOcclusionQueries`) to prevent render-pass breaks & driver flushes on immature Vulkan/D3D12 drivers<br>• Raises Mobile Deferred texture pool cap to **`384 MB`** on discrete cards (`maxBufferSize >= 512 MiB`) |

### Runtime Override Switches (Command Line & Browser URL)
- **Browser URL query**:
  - `?domestic=perf` → force `Performance` profile (`-WebGPUDomesticPerfMode`)
  - `?domestic=safe` → force `Conservative` profile (`-WebGPUDomesticSafeMode`)
  - `?domestic=off` → disable automatic domestic GPU tuning (`-NoWebGPUDomesticSafeMode`)
  - `?tier=deferred` / `?tier=forward` / `?tier=desktop` → override renderer tier
  - `?compat=1` → open the interactive **GPU Diagnostic Report** card and click **Download JSON** (`wasmforge-gpu-diagnostics.json`) to share with driver vendors or attach to bug reports

![WasmForge Live WebGPU Compatibility & Diagnostic Report](images/wasmforge-compat-report.png)
- **Engine command-line switches**:
  - `-WebGPUDomesticPerfMode` / `-WebGPUDomesticSafeMode` / `-NoWebGPUDomesticSafeMode`
  - `-WebGPUForceSubgroups` / `-WebGPUNoSubgroups`
  - `-WebGPUAllowOcclusionQueries` / `-WebGPUGPUTime` / `-WebGPUCapDynamicUniforms`
  - `-WebGPURenderBundles=0|1` / `-WebGPUZeroBlackFrame`

---

## 3. 3-Tier Automatic Hardware Fallback & Dual Texture Compression

### 3-Tier Rendering Pyramid
Keep `bTargetMobileDeferredTier=True` when targeting mixed domestic GPUs:
- **Tier 3 — `SP_WEBGPU_SM5` (Desktop Deferred + Lumen)**: High-end NVIDIA / AMD / Intel Arc / full-extension Moore Threads (when passing `desktopTiers` and SM5 feature checks).
- **Tier 2 — `SP_WEBGPU_ES3_1_DEFERRED` (Mobile Deferred — Golden Sweet Spot for Domestic GPUs)**: Full PBR deferred shading, dynamic lights, and CSM shadows **without requiring `texture-formats-tier2`, `clip-distances`, `subgroups`, or 16 storage buffers**.
- **Tier 1 — `SP_WEBGPU_ES3_1` (Forward Fallback)**: Runs on the widest baseline of integrated and legacy domestic GPUs, and serves as the automatic `device.lost` recovery fallback target (`wasm-play.js`).

### Dual / Triple Texture Compression Sets (x86 BC + TBDR/ARM ASTC + Legacy ETC2)
- x86 domestic GPUs (Moore Threads, Jingjia, Glenfly, Zhaoxin, Innosilicon) typically expose **`texture-compression-bc`**.
- TBDR and ARM64 domestic GPUs (Innosilicon Fenghua, Huawei Kirin / Maleoon, Phytium) often expose **`texture-compression-astc`**; WasmForge requests ASTC automatically on detected TBDR domestic GPUs and prefers ASTC-first when staged.
- Legacy / OpenGL ES / Compatibility Mode GPUs lacking both BC and ASTC fall back automatically to **`texture-compression-etc2`** (`PF_ETC2_RGB`, `PF_ETC2_RGBA`, `PF_ETC2_R11_EAC`, `PF_ETC2_RG11_EAC`, or `-WebGPUETC2`).
- Package multiple sets with UE 5.9 UAT **`-WasmAddTextureSet`** (`bc=texture-compression-bc;astc=texture-compression-astc;etc2=texture-compression-etc2`)—each browser downloads **only** the format its GPU supports.

### WebGPU Compatibility Mode, Chromium 124–132 & HarmonyOS ArkWeb
- **Automatic Compatibility Mode Fallback**: Both `WebGPUDevice.cpp` and `wasm-compat.js` retry `requestAdapter({ featureLevel: 'compatibility' })` when Core WebGPU fails (or immediately via `?compat-mode=1` / `-WebGPUCompatibilityMode`), chaining `WGPUCompatibilityModeLimits` onto `requiredLimits`, chaining `WGPUTextureBindingViewDimension` on textures & dummy views, downgrading `CubeArray` views to `Cube`/`2DArray`, rewriting `dpdxFine`/`dpdyFine`/`fwidthFine` to coarse variants, disabling `ExtendedGBuffer`/`PointLightCubemapShadows`/`UseGPUScene` when `maxStorageBuffersInVertexStage == 0`, relaxing `maxStorageBuffersPerShaderStage` from `9 → 4`, and staying strictly on `SP_WEBGPU_ES3_1`. Opt out via Project Settings `bEnableCompatibilityModeFallback` (`<meta name="ue-compat-mode-fallback" content="0">`).
- **Chromium 124–132 / Domestic Browser Unlock + BGRA→RGBA Swizzle**: Recognized domestic browsers (`ArkWeb`, `360Browser`, `QAXBrowser`, `UOSBrowser`, `LoongBrowser`, `KylinBrowser`, `HuaweiBrowser`, `RedLotus`) and Xinchuang distros (`UOS`, `Kylin`, `openKylin`, `Deepin`, `openEuler`, `HarmonyOS`, `NFS`) lower the minimum engine floor from `133 → 124` (or via `?legacy-chromium=1`), switch `VET_Color` from `unorm8x4-bgra` to `unorm8x4` (`-WebGPUNoBgraVertexFormat`), **and inject a cached `.zyxw` BGRA→RGBA swizzle in `WebGPUPipelines.cpp`** so UI/fonts/particles/meshes never invert Red and Blue.
- **Anti-TDR Prewarm Batching & Per-Vendor CVars**: `r.WebGPU.DomesticPrewarmBatchLimit` (default `-1`, auto `8` in domestic mode; exposed in Project Settings) throttles PSO prewarm launches per tick to avoid 2-second driver TDR resets; TBDR GPUs apply `r.Mobile.MSAA=1`, Jingjia caps CSM/bloom, and Glenfly/Zhaoxin/Loongson/Phytium disable volumetric fog and motion blur at `ECVF_SetByDeviceProfile`.
- **Vulkan Implicit Layer (`VK_LAYER_WASMFORGE_domestic`) & Enterprise Kit**: Standalone zero-SDK C11 layer under `Engine/Platforms/Wasm/Programs/WasmForgeVulkanLayer/` (MIT/Apache-2.0) provides domestic GPU device reordering ahead of `llvmpipe`, `WASMFORGE_VK_STRIP_EXTS` extension sanitization, and persistent on-disk `VkPipelineCache` across sessions. Enterprise CEF / Electron / air-gapped Nginx / systemd kiosk templates live under `Engine/Platforms/Wasm/Build/Tools/DomesticGPU/enterprise/`.

### Domestic CPU Architecture & Memory Ladder
- **`wasm-profile.js` & `WasmPlatformMisc.cpp`**: Detects `loongarch64`, `arm64`, `riscv64`, and `x86_64`; caps default workers to `2` on `loongarch64`/`riscv64`/`<=4` cores and `6` on many-core domestic servers (`>=24` cores in JS / `>=32` cores in C++, pool `33` / `29`), activates the extended `3072 → 2048 → 1536 → 1024 → 768 MB` memory ladder on LoongArch64/RISC-V/ARM64-Linux/HarmonyOS/low-RAM systems, and auto-routes LoongArch64 Chromium `<134` dual-arch builds to lowered `wasm32`.
- **Opt-In Relaxed SIMD**: Pass UBT `-WasmRelaxedSimd` (default `false`) to emit `-mrelaxed-simd` on modern Chromium targets.

---

## 4. OS & Driver Launch Helpers (Solving Hybrid GPU / FXC / Linux Vulkan Traps)

Because browser sandboxes cannot override OS GPU routing or Chromium's Linux Vulkan default, WasmForge ships ready-to-use launcher scripts, an air-gapped kiosk packager, and a HarmonyOS config kit in `Engine/Platforms/Wasm/Build/Tools/DomesticGPU/` (see its `README.md`):

### Windows (Moore Threads / Jingjia / Glenfly / Innosilicon)
1. **Prevent Integrated GPU Hijacking**: Chrome on Windows ignores WebGPU `powerPreference` and runs on the OS compositor GPU. On dual-GPU machines, add `chrome.exe` / `msedge.exe` in **Settings → System → Display → Graphics → High performance** and restart the browser.
2. **Avoid 6× Slower FXC Shader Compilation**: The Windows launcher scans display adapter PCI Vendor IDs via PowerShell CIM, detects `360chrome.exe`/`qaxbrowser.exe`, and supports `--vulkan`, `--gl`, and `--compat-mode`:
   ```bat
   Engine\Platforms\Wasm\Build\Tools\DomesticGPU\launch_chromium_windows_domestic.bat http://127.0.0.1:8080/ --vulkan
   Engine\Platforms\Wasm\Build\Tools\DomesticGPU\launch_chromium_windows_domestic.bat http://127.0.0.1:8080/ --compat-mode
   ```

### Linux — 统信 UOS / 银河麒麟 Kylin OS / openKylin / Deepin / openEuler (x86_64, ARM64, LoongArch64)
Use the upgraded launcher with OS/arch/page-size detection, `--auto-icd` hardware Vulkan ICD discovery (skipping `lvp`/`llvmpipe`), `ldd` missing-lib check, Wayland Ozone, `--kiosk`, `--compat-mode`, and `--check-json`:
```bash
bash Engine/Platforms/Wasm/Build/Tools/DomesticGPU/launch_chromium_uos_kylin.sh http://127.0.0.1:8080/ --auto-icd --prime --ignore-blocklist
bash Engine/Platforms/Wasm/Build/Tools/DomesticGPU/launch_chromium_uos_kylin.sh --check-json
```
Bundle an offline air-gapped kiosk package (`.desktop` + `run-kiosk.sh`), or inspect the HarmonyOS ArkWeb M132 config template (`harmonyos_arkweb_config.json`):
```bash
bash Engine/Platforms/Wasm/Build/Tools/DomesticGPU/package_xinchuang_kiosk.sh --stage <StageDir> --out <KioskOutDir> --name MyApp
```

---

## 5. One-Command Project Preset Generator, Xinchuang Audit & Linux Cross-Build

Generate ready-to-drop `WasmEngine.ini` + `WasmDeviceProfiles.ini` + `DefaultGame.ini` presets (all 7 profiles):

```bash
# High-VRAM domestic discrete GPUs (Moore Threads MTT S80/S70/S4000, Innosilicon Fenghua, Biren, MetaX, Lisuan)
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset domestic-perf --out-dir <YourProjectDir>

# Conservative / Xinchuang GPUs (Jingjia JM9/JM11, Glenfly Arise, Zhaoxin, Huawei Maleoon, Loongson)
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset domestic-safe --out-dir <YourProjectDir>

# Specialized Xinchuang presets (Wave 3)
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset xinchuang-loongson --out-dir <YourProjectDir>
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset xinchuang-arm64 --out-dir <YourProjectDir>
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset xinchuang-harmony --out-dir <YourProjectDir>
```

Audit any staged build for domestic OS/CPU/GPU and air-gapped intranet readiness (`0–100` score, `A–D` grade, 8 checks), and cross-compile `wasmforge-cli` / `wasm-net-gateway` for Linux Xinchuang servers:

```bash
wasmforge-cli xinchuang-audit <StageDir>
wasmforge-cli xinchuang-audit <StageDir> --json
bash Engine/Platforms/Wasm/Programs/build_xinchuang_linux.sh --check-env
```

Full 6-wave roadmap and verification metrics: [DomesticXinchuang24hPlan.md](DomesticXinchuang24hPlan.md).
