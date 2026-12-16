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

### Dual Texture Compression Sets (x86 BC + ARM/Huawei ASTC)
- x86 domestic GPUs (Moore Threads, Jingjia, Glenfly, Zhaoxin, Innosilicon) typically expose **`texture-compression-bc`**.
- ARM64 domestic GPUs (Huawei Kirin / Maleoon, Phytium + mobile GPUs) often expose **`texture-compression-astc`** without BC.
- Package both sets with UE 5.9 UAT **`-WasmAddTextureSet`** (`bc=texture-compression-bc;astc=texture-compression-astc`)—each browser downloads **only** the format its GPU supports.

---

## 4. OS & Driver Launch Helpers (Solving Hybrid GPU / FXC / Linux Vulkan Traps)

Because browser sandboxes cannot override OS GPU routing or Chromium's Linux Vulkan default, WasmForge ships ready-to-use launcher scripts in `Engine/Platforms/Wasm/Build/Tools/DomesticGPU/`:

### Windows (Moore Threads / Jingjia / Glenfly / Innosilicon)
1. **Prevent Integrated GPU Hijacking**: Chrome on Windows ignores WebGPU `powerPreference` and runs on the OS compositor GPU. On dual-GPU machines, add `chrome.exe` / `msedge.exe` in **Settings → System → Display → Graphics → High performance** and restart the browser.
2. **Avoid 6× Slower FXC Shader Compilation**: If `?compat=1` reports `shader_compiler: "fxc (likely)"`, update your GPU driver (DXC support) or launch via Vulkan using the provided helper:
   ```bat
   Engine\Platforms\Wasm\Build\Tools\DomesticGPU\launch_chromium_windows_domestic.bat http://127.0.0.1:8080/ --vulkan
   ```

### Linux — 统信 UOS / 银河麒麟 Kylin OS (x86_64, ARM64, LoongArch64)
Stock Linux Chromium often disables WebGPU or falls back to SwiftShader CPU software rendering. Use the provided launcher (which also performs a `vulkaninfo` / Vulkan ICD pre-flight check):
```bash
bash Engine/Platforms/Wasm/Build/Tools/DomesticGPU/launch_chromium_uos_kylin.sh http://127.0.0.1:8080/ --prime --ignore-blocklist
```
Or check Vulkan ICD health only without launching a browser:
```bash
bash Engine/Platforms/Wasm/Build/Tools/DomesticGPU/launch_chromium_uos_kylin.sh --check-only
```

---

## 5. One-Command Project Preset Generator

Generate ready-to-drop `WasmEngine.ini` + `WasmDeviceProfiles.ini` + `DefaultGame.ini` presets tailored to your target domestic GPU class:

```bash
# High-VRAM domestic discrete GPUs (Moore Threads MTT S80/S70/S4000, Innosilicon Fenghua, Biren, MetaX, Lisuan)
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset domestic-perf --out-dir <YourProjectDir>

# Conservative / Xinchuang GPUs (Jingjia JM9/JM11, Glenfly Arise, Zhaoxin, Huawei Maleoon, Loongson)
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset domestic-safe --out-dir <YourProjectDir>
```
