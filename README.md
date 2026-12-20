# WasmForge

[![Base Engine](https://img.shields.io/badge/Unreal%20Engine-5.9.0--release-0E1128?logo=unrealengine)](https://www.unrealengine.com/)
[![Platform](https://img.shields.io/badge/Target-WebAssembly%20%2B%20WebGPU-654FF0?logo=webassembly)](Engine/Platforms/Wasm/Docs/README.md)
[![WasmNetGateway License](https://img.shields.io/badge/WasmNetGateway-MIT%20%2F%20Apache--2.0-2EA043)](Engine/Platforms/Wasm/Programs/WasmNetGateway/LICENSE-MIT)
[![Hygiene & Gateway CI](https://github.com/XiaoZiTianXiu/WasmForge/actions/workflows/wasmforge-hygiene.yml/badge.svg)](https://github.com/XiaoZiTianXiu/WasmForge/actions/workflows/wasmforge-hygiene.yml)
[![QQ Group](https://img.shields.io/badge/QQ%20Group-597551670-12B7F5?logo=tencentqq&logoColor=white)](#community)
[![Wiki](https://img.shields.io/badge/Docs-GitHub%20Wiki-24292F?logo=github)](https://github.com/XiaoZiTianXiu/WasmForge/wiki)

> [!IMPORTANT]
> **WasmForge is an independently maintained modified fork of Unreal Engine 5.9** for WebAssembly & WebGPU, maintained by **XiaoZiTianXiu** and contributors. WasmForge is **not** affiliated with, endorsed by, or supported by Epic Games, Inc.
>
> All Epic Code and Modified Code in this repository are governed by the **Unreal Engine End User License Agreement** (December 10, 2026), included in [`LICENSE.md`](LICENSE.md) and available at https://www.unrealengine.com/eula. By downloading or using this repository, you agree to the Unreal Engine EULA. See [`FORK_NOTICES.md`](FORK_NOTICES.md) for trademark attributions and standalone tool licenses (`WasmNetGateway` is independently dual-licensed **MIT OR Apache-2.0**).

English | [简体中文](README.zh-CN.md)

---

## Overview

Unreal Engine `5.9.0-release` introduced an official `Engine/Platforms/Wasm` platform (`WebGPURHI`, `ShaderFormatWGSL`, mobile + desktop SM5 tiers, HTTP over `fetch`, WebSockets, Launch On, and Crash Reporting). **WasmForge** builds cleanly on top of official `5.9.0-release` (`3eff67728f3a`) with clean-room, production-focused enhancements for large 3D games, digital twins, and browser multiplayer:

| Capability | Official UE 5.9.0-release Wasm | WasmForge (UE 5.9 Enhanced Fork) |
|---|---|---|
| **Base WebAssembly + WebGPU Platform** | `Engine/Platforms/Wasm`, ES3.1 Forward/Deferred, SM5 Desktop, HTTP (`fetch`), WebSockets, Launch On, Oodle, VolumetricFog | **100% preserved from official `5.9.0-release`** |
| **Lumen Reflections (SM5 Desktop)** | Disabled (`r.Lumen.Reflections.Allow=0`) | **Enabled** via uniform WGSL wave-prefix tile classification & `PF_FloatRGBA` UAV promotion |
| **Large-World Lumen, GlobalSDF & SM5 Parity** | 1D compose overflow (>8,191 pages), `R11G11B10` radiosity non-accumulating, stepped `R16Unorm` heightfields, SM5 `UB_UNIFORM_BLOCK_DECL` depth-SRV collision on `bDirectTables` | **2D/chunked GlobalSDF compose** (`<=65,535` workgroups/dim), **`PF_FloatRGBA` Radiosity temporal accumulation**, manual 2×2 **Heightfield depth gather**, zero-copy 16-storage-buffer directional shadows, and **SM5 `SRT.UniformBlockMap` + type-safe `StageResource` binding parity** (fixes SM5 below-horizon fog blackout) |
| **Experimental WebGPU Nanite, VSM, Substrate, OIT & HairStrands** | Disabled / unsupported (`bSupportsNanite=false`, `bSupportsOIT=false`, no texture atomics) | **Opt-in WebGPU Nanite + Tessellation** (tear-free 2-word 32-bit storage-buffer VisBuffer + packed `Texture2D<uint>` tessellation table + subgroup `WorkDistribution` + active-bin direct dispatch), **Buffer-Atomic VSM** (`PhysicalPagePoolLinear`), **Substrate Adaptive GBuffer**, **OIT** (Sorted Triangles + Buffer-Atomic PPLL with Late-Z), **HairStrands Buffer-Atomic PPLL & Voxelization**, **SVT/RVT Virtual Textures**, **4-slot async HZB occlusion**, **NNERuntimeRDG** (3-pass Blelloch CumSum anti-TDR + `bSupportsNNEShaders=true`), and **NiagaraFluids** buffer-atomic IntRenderTarget2D / RasterizationGrid3D |
| **Opt-In SoftwareRT, MegaLights & Software Path Tracing** | Unsupported (`bSupportsRayTracing=false`) | **Opt-in Compute BVH2 `SoftwareRT`** (`r.WebGPU.SoftwareRT=1`, 4-buffer pooled BLAS + GPU LBVH TLAS), **Software MegaLights** (`r.MegaLights.SoftwareRayTracing.UseComputeBVH=1` + 2-pass `StochasticLighting` <= 8 storage textures), and **Compute Software Path Tracing** (`r.WebGPU.SoftwarePathTracing=1`, progressive RGBA32F accumulation + Lumen Surface Cache) |
| **Browser Multiplayer, P2P, Voice & Online Ecosystem** | Dev-only Python WebSocket (`ws_relay.py`) | **HTTP/3 WebTransport unreliable datagrams + WS/WSS fallback** (`SocketSubsystemWasm`) + standalone Rust **`WasmNetGateway`** (MIT/Apache-2.0, including `/v1/trace` Unreal Insights WS→TCP relay), **`WasmWebRTCNet`** (unreliable `RTCDataChannel` + Browser P2P Listen Server), **`OnlineSubsystemWasm`** (OAuth2 PKCE + REST/WS Sessions + OPFS UserCloud), **`AudioCaptureWasm`** (Blob-URL `AudioWorklet` SPSC mic), and **`VoiceChatWasm`** (WebRTC + HRTF 3D spatial voice) |
| **Browser Media, 3D/2D WebBrowser, WebCodecs MRQ, WebXR & NNE** | Commercial Bink Media only; no XR/NNE/WebBrowser/video export | **`WasmBrowserMedia`** (`<video>` → `UMediaTexture`), **`WasmMovieCapture`** (zero-readback WebCodecs `VideoEncoder` offline MP4/WebM export), **3D/2D `WebBrowserWidget_Wasm`** (2D DOM `<iframe>` + 3D same-origin `VideoFrame` → `UWasmWebBrowserTexture2D`), **`WebXR`** (`WebXRHMD` dual-view split stereo + `OpenXR_Wasm` guard), and **`NNERuntimeWasm`** (Host Win64/Mac/Linux Cooker + ORT-Web WASM/WebGPU zero-copy RDG) |
| **UE5 Plugin Ecosystem Parity** | Core + GeoReferencing / CommonUI / Bink | **`Water`** GPU QuadTree, **`PCG`** StaticMesh DI, **`Niagara`** StaticMesh & Buffer-Atomic Fluid Grid2D/3D, **`ChaosFlesh`**, **`Interchange`** runtime import, **`GLTFExporter`**, **`MikkTSpace`**, **`ACLPlugin`**, **`RigLogic`**, **`CommonUI`** Wasm cursor fixes |
| **World Partition Spatial Chunking, Multi-Tab OPFS & Rust CLI** | Manual `DefaultPakFileRules.ini`; single-tab OPFS lock; Python-only tools | One-click **`InstantPlayPreset`** (`Balanced`/`Lossless`), **OPFS content-addressed cache + `SharedWorker` multi-tab lease isolation (`wasm-opfs-broker.js`) + `WFDP` binary delta hot updates**, **File System Access API & Multi-Window `popup.html` (`OffscreenCanvas`)**, **one-click PSO prewarm capture (`naga` WGSL minifier + `wgsl-lint`)**, standalone zero-Python Rust **`wasmforge-cli`** (MIT/Apache-2.0: COOP/COEP server + `--log-json`, UAT parallel Brotli-11 `3.91s`, `verify`, `diff`/`patch`, IoStore `relayout`, and offline **`symbolicate`**), **`WasmSpatialChunks.py`**, and **`WasmStageAnalyzer.py`** |
| **Web Frontend Bridge, Editor Preview, CJK IME & VRAM Guard** | No built-in JS/TS bridge; no Desktop SM5 viewport preview; no CJK IME; fixed pool size until tab OOM | Clean-room **`WasmWebBridge`** (`UWasmWebBridgeSubsystem`) + **`@wasmforge/sdk`** (`<wasmforge-viewport>`, React 18, Vue 3, `window.wasmforge`), **Editor `WebGPU Desktop SM5` viewport preview + Companion WebGPU Preview with 20 Hz camera sync**, **full CJK IME & mobile keyboard** (`FWasmTextInputMethodSystem` + `wasm-ime.js`), plus **`WebGPUMemoryGuard`** & **localized OOM/device-lost recovery actions** |
| **Windows Build, Dual-Arch, Diagnostics, Zero-Black-Frame & Full Xinchuang Stack** | Standard UBT / single arch / WinINET proxy breaks `[::1]` ZenServer / Chrome 133+ only / 120s render-fence kill | Windows UTF-8 (`chcp 65001`), **automatic loopback/`[::1]` ZenServer proxy bypass**, opt-in **`-WasmDualArch`** (auto-routing Safari/iOS/HarmonyOS/LoongArch64 `<M134` to lowered `wasm32`), **`-WasmRelaxedSimd`**, **`-WasmLLM`**, **16 GiB** Memory64, **`r.WebGPU.ZeroBlackFrame=1`**, **WebGPU Compatibility Mode (spec-compliant `WGPUTextureBindingViewDimension` / `WGPUCompatibilityModeLimits` / `dpdxFine` rewrite / `CubeArray` downgrade)**, **Chromium 124–132 `unorm8x4` `.zyxw` BGRA→RGBA vertex swizzle**, **standalone C11 `VK_LAYER_WASMFORGE_domestic` Vulkan implicit layer**, **enterprise CEF/Electron/Nginx/systemd kit**, **domestic CPU worker/pool caps & `3072 MB` memory ladder**, **`wasmforge-cli` (`xinchuang-audit`, `inspect-wasm`, `wgsl-lint --compat-mode`)**, and live Chromium-verified `PackagedLyraV2` (`83/100 Grade B`, 0 validation errors) |

---

## Architecture at a Glance

```mermaid
flowchart LR
  subgraph Browser["Browser Tab (WebAssembly Memory64 + WebGPU)"]
    UE["WasmForge Runtime\n(UE 5.9 Wasm + WebGPURHI)"]
    Render["SM5 Desktop / ES3.1\nLumen GI & Reflections\nLarge-World GlobalSDF\nOpt-in WebGPU Nanite"]
    Media["WasmBrowserMedia\nHTML5 <video> -> UMediaTexture"]
    Net["SocketSubsystemWasm\nWebTransport Datagrams + WS Fallback"]
    UE --> Render
    UE --> Media
    UE --> Net
  end

  subgraph Infra["Deployment & Server Infrastructure"]
    CDN["Static CDN\nCOOP/COEP + Spatial Chunks\n(WasmSpatialChunks.py)"]
    GW["WasmNetGateway (Rust)\nMIT / Apache-2.0\nHTTP/3 QUIC + TLS + CIDR Policy"]
    DS["Unreal Dedicated Server\n(Standard UDP)"]
  end

  CDN -- "Streaming Paks / IoStore" --> UE
  Net -- "HTTP/3 Datagrams / WSS" --> GW
  GW -- "UDP Packets" --> DS
```

---

## Quick Start (Windows Host)

1. **Prerequisites**:
   - Visual Studio 2022 (Desktop C++ + .NET SDK)
   - [Emscripten SDK `6.0.10`](https://emscripten.org/) (set environment variable `WASM_EMSDK_ROOT` to your `emsdk` directory)
   - Optional: [Rust / Cargo](https://rustup.rs/) (for building `WasmNetGateway`)
2. **Sync Engine Binary Dependencies**:
   ```bat
   Setup.bat
   ```
3. **Validate the Wasm Toolchain**:
   ```bat
   Engine\Build\BatchFiles\RunUBT.bat -Mode=ValidatePlatforms -Platforms=Wasm
   ```
4. **Optional WasmForge Third-Party Static Libraries** (built locally into gitignored `Intermediate/`):
   ```bat
   :: Unlock GeometryProcessing / GeometryScripting / Cesium runtime tangents
   python Engine\Platforms\Wasm\Build\BuildThirdParty.py MikkTSpace

   :: Only needed if enabling opt-in -WasmExceptions
   python Engine\Platforms\Wasm\Build\BuildThirdParty.py FreeType2WasmEH libPNGWasmEH
   ```
5. **Build Editor & Package a Wasm Project**:
   - In the Unreal Editor, open **Project Settings → Platforms → Wasm → WasmForge** to visually toggle **Zero-Black-Frame Pipelines**, **Domestic GPU Mode** (`Auto` / `Performance` / `Conservative` / `Off`), **Optimize Wasm Binary For Size**, **Wasm LTO**, **Strip Link Debug Info**, **Post-Package Stage Size Report**, and **Archive Domestic GPU Launchers**, then click **Platforms → Wasm → Package Project**.
   - Or package via CLI:
   ```bat
   Engine\Build\BatchFiles\RunUBT.bat UnrealEditor Win64 Development
   Engine\Build\BatchFiles\RunUBT.bat UnrealGame Wasm Development
   Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<MyGame>.uproject -platform=Wasm -clientconfig=Development -build -cook -stage -pak -iostore -package -archive -archivedirectory=<OutDir> -unattended -utf8output
   ```

---

## Real-World Showcase & Verification Status

### Live Chromium WebGPU — Official Epic Lyra Starter Game (`desktop SM5`)

End-to-end verified from Unreal Editor build/cook/package through live Chromium WebGPU execution (Desktop `SP_WEBGPU_SM5`, Lumen GI + Lumen Reflections + Shadows + Exponential Height Fog + TAA, **0 console errors**, default submission levers enabled):

| Metric (Lyra `L_LyraFrontEnd` + `L_Expanse`, Development) | Measured Value |
|---|---|
| `LyraGame.wasm` binary size (raw → Brotli `.br`) | **`214.78 MiB` → `43.13 MiB`** (`-79.9%` wire) |
| Full 3-tier staged package (`4,044` cooked packages, raw → `.br`) | **`550.68 MiB` → `370.45 MiB`** (`239.28 MiB` first-paint wire) |
| Cold load to interactive 3D lobby (`L_LyraFrontEnd`) | **`4.7 s`** (`1.0 s` engine boot) |
| Live gameplay (`L_Expanse` Elimination + AI bots) | **Full-screen SM5 Lumen GI, Reflections, Fog, HUD — `0` errors** |

<table>
  <tr>
    <td width="50%" align="center">
      <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-lyra-webgpu-expanse.png" alt="Lyra Starter Game L_Expanse running live in Chrome WebGPU Desktop SM5" />
      <br />
      <sub><b>Live Chrome WebGPU (Desktop SM5)</b> — Lyra <code>L_Expanse</code> Elimination match with Lumen GI, floor reflections, shadows, height fog, AI bots &amp; full HUD.</sub>
    </td>
    <td width="50%" align="center">
      <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-lyra-webgpu-lobby.png" alt="Lyra Starter Game FrontEnd Lobby running live in Chrome WebGPU Desktop SM5" />
      <br />
      <sub><b>Live Chrome WebGPU (Desktop SM5)</b> — Lyra FrontEnd 3D lobby (<code>4.7 s</code> to interactive 3D, zero console errors).</sub>
    </td>
  </tr>
</table>

### Unreal Editor One-Click Wasm Packaging & WasmForge Settings

<table>
  <tr>
    <td width="50%" align="center">
      <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-editor-package.png" alt="WasmForge Editor Platforms -> Package Project -> Wasm menu" />
      <br />
      <sub><b>One-Click Editor Packaging</b> — <code>Platforms → Package Project → Wasm</code> directly beside <code>Windows</code>.</sub>
    </td>
    <td width="50%" align="center">
      <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-editor-settings.png" alt="WasmForge Project Settings -> Platforms -> Wasm (Web) -> WasmForge" />
      <br />
      <sub><b>Project Settings → Platforms → Wasm (Web) → WasmForge</b> — visual controls for Zero-Black-Frame, Domestic GPU Mode, SizeOpt, ThinLTO, Stage Analyzer &amp; Launchers.</sub>
    </td>
  </tr>
</table>

- **Verified**: All WasmForge C++ engine & plugin changes (`WebGPURHI`, `Renderer` Substrate/VSM/OIT/Nanite/HairStrands/SoftwareRT/MegaLights/PathTracing, `WebGPUMemoryGuard`, `WasmWebBridge`, `WasmTargetPlatform`, `WebXR`, `OpenXR_Wasm`, `NNERuntimeWasm`, `NNERuntimeRDG`, `AudioCaptureWasm`, `VoiceChatWasm`, `WasmWebRTCNet`, `OnlineSubsystemWasm`, `WasmMovieCapture`, `WebBrowserWidget_Wasm`, UBT/UAT) compile and link cleanly under Wasm Clang 24 + Emscripten, Win64 MSVC, and .NET 10; end-to-end Lyra Starter Game Wasm WebGPU build/cook/package/live Chromium SM5 gameplay, live `[::1]` ZenServer proxy-bypass UAT staging, `WasmPrewarmCapture.py` / `WasmSpatialChunks.py` / `WasmStageAnalyzer.py` self-tests, `wasmforge-cli` & `WasmNetGateway` Cargo tests (including `/v1/trace` and `symbolicate`), fMP4/WebM muxer & JS bridge smoke tests, and `WasmForgeAudit.py` clean-room hygiene checks pass.

<p align="center">
  <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-compat-report.png" alt="WasmForge Live WebGPU Compatibility & Domestic GPU Diagnostic Report (?compat=1)" width="510" />
  <br />
  <sub>Real Chromium WebGPU <code>?compat=1</code> live probe &amp; diagnostic export (<code>gpu_bench</code>, shader compiler detection, and one-click JSON export).</sub>
</p>

- **Experimental / In Progress**:
  - Opt-in WebGPU Nanite (`r.Nanite.ProjectEnabled=True`) requires browser WebGPU `subgroups` and is intended for desktop Chrome/Edge testing.
  - Community performance & compatibility reports across domestic GPUs (Moore Threads, Jingjia, Glenfly, Zhaoxin, Innosilicon, Huawei Maleoon, Loongson), `WasmBrowserMedia`, and `WasmNetGateway` multiplayer are welcome via Issues & PRs.

---

## Documentation Index

- **[WasmForge GitHub Wiki (Bilingual Knowledge Base)](https://github.com/XiaoZiTianXiu/WasmForge/wiki)**
- [Independent Fork Notice & License Boundaries](FORK_NOTICES.md)
- [Official UE 5.9 Wasm Guide](Engine/Platforms/Wasm/Docs/README.md)
- [Plugin Ecosystem Compatibility](Engine/Platforms/Wasm/Docs/PluginCompatibility.md)
- [Browser Native `<video>` Media (`WasmBrowserMedia`)](Engine/Platforms/Wasm/Docs/BrowserMedia.md)
- [Multiplayer WebTransport + WebSocket Gateway (`WasmNetGateway`)](Engine/Platforms/Wasm/Docs/MultiplayerGateway.md)
- [Experimental WebGPU Nanite (Opt-In)](Engine/Platforms/Wasm/Docs/ExperimentalNanite.md)
- [Web Package Lightweighting Guide (Instant-Play, OPFS & Prewarm Capture)](Engine/Platforms/Wasm/Docs/WebLightweighting.md)
- [Web Frontend Bridge (`WasmWebBridge`) & WebGPU Memory Guard](Engine/Platforms/Wasm/Docs/WebBridge.md)
- [Zero-Python Rust Toolchain (`wasmforge-cli`, MIT/Apache-2.0)](Engine/Platforms/Wasm/Programs/wasmforge-cli/README.md)
- [Zero-Black-Frame & Domestic GPU Compatibility](Engine/Platforms/Wasm/Docs/DomesticGPUCompatibility.md) & [24-Hour Xinchuang Upgrade Plan](Engine/Platforms/Wasm/Docs/DomesticXinchuang24hPlan.md)
- [Contributing Guide](CONTRIBUTING.md) & [Security Policy](SECURITY.md)

---

## Community

- **QQ Group**: **`597551670`** (Technical discussion, troubleshooting, and showcases)
- **GitHub Discussions**: https://github.com/XiaoZiTianXiu/WasmForge/discussions
- **Issue Tracker**: https://github.com/XiaoZiTianXiu/WasmForge/issues

---

## License

- **Unreal Engine & Engine Modifications**: Licensed under the **Unreal Engine End User License Agreement** ([`LICENSE.md`](LICENSE.md)).
- **`WasmNetGateway`** (`Engine/Platforms/Wasm/Programs/WasmNetGateway/`), **`wasmforge-cli`** (`Engine/Platforms/Wasm/Programs/wasmforge-cli/`), & **`wasmforge-delta-wasm`** (`Engine/Platforms/Wasm/Programs/wasmforge-delta-wasm/`): Independently dual-licensed under **MIT OR Apache-2.0**.
