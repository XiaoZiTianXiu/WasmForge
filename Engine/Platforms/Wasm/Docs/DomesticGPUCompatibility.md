# Zero-Black-Frame & Domestic GPU Compatibility Guide (零黑块与国产显卡适配指南)

WasmForge provides first-class **Zero-Black-Frame** rendering and conservative **Chinese Domestic GPU** compatibility (Moore Threads 摩尔线程 MTT, Jingjia Micro 景嘉微 JM, Glenfly 格兰菲 Arise, Zhaoxin 兆芯, Huawei Maleoon 华为马良, Innosilicon 芯动风华, Loongson 龙芯, Biren / MetaX / Lisuan) on both Windows and Linux (统信 UOS / 银河麒麟 Kylin OS).

---

## 1. Eliminating Transient Black Mosaic / Silhouette Blocks (100% Zero-Black-Frame)

Transient black silhouettes or mosaic blocks on first view come from four sources:

1. **Async Render Pipeline Draw Skipping (`r.WebGPU.AsyncPipelines=1`)**:
   - Even with `r.WebGPU.SyncDepthWrites=1`, depth-equal base pass / translucency / post-process draws still skip while compiling asynchronously—leaving depth populated and color black (`0,0,0`) for several frames.
   - **WasmForge Fix**: Enable **`r.WebGPU.ZeroBlackFrame=1`** (or pass `-WebGPUZeroBlackFrame`). Unlike disabling async pipelines globally, **`r.WebGPU.ZeroBlackFrame=1` keeps loading-cover prewarm asynchronous and fast**, while guaranteeing **live frame draws NEVER skip** (even if a prewarm async compile is still in flight, live draws synchronously materialize the PSO immediately).
   - Pair with UE 5.9's **`prewarm_pack.py`** / `ShaderHotList` so 99%+ of PSOs compile behind the loading cover before gameplay appears.
2. **Experimental Nanite Shading Bins**:
   - Keep WasmForge's default **`r.Nanite.ProjectEnabled=False`** for maximum browser stability and zero bin-culling black tiles.
3. **SSR Temporal History & `R11G11B10` NaN Propagation**:
   - Set **`r.SSR.Quality=0`** on conservative/domestic profiles (rely on SkyLight + Reflection Captures + Lumen GI).

---

## 2. Domestic GPU Compatibility Architecture

### Automatic Conservative Safe Mode (`WebGPUDevice.cpp`)
When WasmForge detects a domestic GPU by PCI Vendor ID (`0x1ED5` Moore Threads, `0x0731` Jingjia Micro, `0x6766` Glenfly, `0x1D17` Zhaoxin, `0x1FDE` Innosilicon, `0x19E5` Huawei Maleoon, `0x0014` Loongson) or adapter string:
- **Subgroups disabled automatically** (unless `-WebGPUForceSubgroups` is passed), avoiding driver subgroup codegen bugs while keeping full rendering via UE 5.9's non-wave shader permutations.
- **Zero-Black-Frame sync pipelines enabled automatically** (`GWebGPU.bZeroBlackFrame = true`).
- You can also force or override safe mode on any GPU via `-WebGPUDomesticSafeMode` / `-NoWebGPUDomesticSafeMode` / `-WebGPUNoSubgroups`.

### 3-Tier Automatic Hardware Fallback Pyramid
Keep `bTargetMobileDeferredTier=True` when targeting mixed domestic GPUs:
- **Tier 3 — `SP_WEBGPU_SM5` (Desktop Deferred + Lumen)**: High-end NVIDIA / AMD / Intel Arc / full-extension Moore Threads.
- **Tier 2 — `SP_WEBGPU_ES3_1_DEFERRED` (Mobile Deferred — Golden Sweet Spot for Domestic GPUs!)**: Full PBR deferred shading, dynamic lights, and CSM shadows **without requiring `texture-formats-tier2`, `clip-distances`, `subgroups`, or 16 storage buffers**!
- **Tier 1 — `SP_WEBGPU_ES3_1` (Forward Fallback)**: Runs on the widest baseline of integrated and legacy domestic GPUs.

### Dual Texture Compression Sets (x86 BC + ARM/Huawei ASTC)
- x86 domestic GPUs (Moore Threads, Jingjia, Glenfly, Zhaoxin, Innosilicon) typically expose **`texture-compression-bc`**.
- ARM64 domestic GPUs (Huawei Kirin / Maleoon, Phytium + mobile GPUs) often expose **`texture-compression-astc`** without BC.
- Package both sets with UE 5.9 UAT **`-WasmAddTextureSet`** (`bc=texture-compression-bc;astc=texture-compression-astc`)—each browser downloads **only** the format its GPU supports!

### UOS / Kylin Linux Chromium WebGPU Flags
On Linux / 统信 UOS / 银河麒麟 Kylin Chromium-based browsers, launch with:
```bash
chromium --enable-unsafe-webgpu --enable-features=Vulkan --use-angle=vulkan
```
Or enable `#enable-unsafe-webgpu`, `#enable-vulkan`, and `#use-angle` (`Vulkan`) in `chrome://flags`.

---

## 3. One-Command Preset Generator

Emit the complete **Zero-Black-Frame + Domestic GPU Safe + Near-Lossless Lightweighting** preset into your project:

```bash
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset domestic-safe --out-dir <YourProjectDir>
```
