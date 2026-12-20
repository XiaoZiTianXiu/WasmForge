# WasmForge

[![基础引擎](https://img.shields.io/badge/Unreal%20Engine-5.9.0--release-0E1128?logo=unrealengine)](https://www.unrealengine.com/)
[![目标平台](https://img.shields.io/badge/Target-WebAssembly%20%2B%20WebGPU-654FF0?logo=webassembly)](Engine/Platforms/Wasm/Docs/README.md)
[![WasmNetGateway 协议](https://img.shields.io/badge/WasmNetGateway-MIT%20%2F%20Apache--2.0-2EA043)](Engine/Platforms/Wasm/Programs/WasmNetGateway/LICENSE-MIT)
[![CI 状态](https://github.com/XiaoZiTianXiu/WasmForge/actions/workflows/wasmforge-hygiene.yml/badge.svg)](https://github.com/XiaoZiTianXiu/WasmForge/actions/workflows/wasmforge-hygiene.yml)
[![QQ 交流群](https://img.shields.io/badge/QQ%20%E4%BA%A4%E6%B5%81%E7%BE%A4-597551670-12B7F5?logo=tencentqq&logoColor=white)](#社区交流)
[![Wiki 文档](https://img.shields.io/badge/%E6%96%87%E6%A1%A3-GitHub%20Wiki-24292F?logo=github)](https://github.com/XiaoZiTianXiu/WasmForge/wiki)

> [!IMPORTANT]
> **WasmForge 是一个独立维护的 Unreal Engine 5.9 修改版分支（Independently Maintained Modified Fork of Unreal Engine）**，专注 WebAssembly 与 WebGPU 浏览器端生产级增强，由 **XiaoZiTianXiu** 及社区贡献者独立维护。WasmForge 与 Epic Games, Inc. 无官方隶属、背书或支持关系。
>
> 本仓库中的所有 Epic 代码与引擎修改代码均受 **2026 年 12 月 10 日版 Unreal Engine 最终用户许可协议（EULA）** 约束，完整协议见 [`LICENSE.md`](LICENSE.md)（https://www.unrealengine.com/eula）。独立非派生工具 [`WasmNetGateway`](Engine/Platforms/Wasm/Programs/WasmNetGateway/) 采用 **MIT OR Apache-2.0** 双许可，详见 [`FORK_NOTICES.md`](FORK_NOTICES.md)。

[English](README.md) | 简体中文

---

## 核心定位与增量能力

Epic Games 在 `UE 5.9.0-release` 中正式引入了官方 `Engine/Platforms/Wasm` 平台。**WasmForge** 以纯净的官方 `5.9.0-release`（`3eff67728f3a`）为基线，通过 Clean-Room 独立重构与生态扩展，面向大型 3D 游戏、数字孪生和多人 Web 应用提供以下核心增强：

| 能力维度 | 官方 UE 5.9.0-release Wasm | WasmForge 增强版 |
|---|---|---|
| **官方 Wasm 底座** | `Engine/Platforms/Wasm`、ES3.1 Forward/Deferred、SM5 Desktop、HTTP (`fetch`)、WebSockets、Launch On、Oodle、VolumetricFog | **100% 完整保留官方 5.9.0 底座** |
| **Lumen Reflections（SM5 桌面档）** | 默认关闭（`r.Lumen.Reflections.Allow=0`） | **默认开启**：修复 WGSL Subgroup 发散前缀偏移并提升反射 UAV 格式至 `PF_FloatRGBA` |
| **大世界 Lumen、GlobalSDF 与 SM5 修复** | 大图 GlobalSDF 1D 派发超 `65535`、Radiosity 无跨帧累积、`R16Unorm` 地形阶梯伪影、SM5 `UB_UNIFORM_BLOCK_DECL` 深度槽位冲突导致地平线以下黑幕 | **2D/自动分片 GlobalSDF 合成**、**`PF_FloatRGBA` Radiosity 跨帧累积**、**Heightfield 2×2 Gather 手工双线性插值**、定向离屏阴影 16-Storage-Buffer 精简，以及 **SM5 `SRT.UniformBlockMap` 与按资源类型过滤的 `StageResource` 修复**（根治 SM5 桌面档雾效地平线以下黑屏） |
| **实验性 WebGPU Nanite、VSM、Substrate、OIT 与 HairStrands** | 均未开启 / 受限于 WebGPU 无纹理原子 | **Opt-in WebGPU Nanite + Tessellation**（无锁防撕裂 2-Word 32 位存储缓冲 VisBuffer + `Texture2D<uint>` 细分表 + Subgroup `WorkDistribution` + 活跃 Bin 直派）、**Buffer-Atomic VSM**（`PhysicalPagePoolLinear`）、**Substrate Adaptive GBuffer**、**OIT**（Sorted Triangles + 含 Late-Z 的 Buffer-Atomic PPLL）、**HairStrands Buffer-Atomic PPLL 与体素化**、**SVT/RVT 虚拟纹理**、**4-Slot 异步 HZB 遮挡**、**NNERuntimeRDG**（防 TDR 3-Pass Blelloch CumSum + `bSupportsNNEShaders=true`）与 **NiagaraFluids** Buffer 原子 2D/3D 网格 |
| **Opt-In 软件光追（SoftwareRT）、MegaLights 与路径追踪** | 不支持（`bSupportsRayTracing=false`） | **Opt-in Compute BVH2 `SoftwareRT`**（`r.WebGPU.SoftwareRT=1`，4 缓冲 BLAS 池 + GPU LBVH TLAS）、**Software MegaLights**（`r.MegaLights.SoftwareRayTracing.UseComputeBVH=1` + 2-Pass `StochasticLighting` `<= 8` 存储纹理拆分）与 **Compute Software Path Tracing**（`r.WebGPU.SoftwarePathTracing=1`，渐进 `RGBA32F` 累积 + Lumen Surface Cache） |
| **浏览器多人联机、P2P、3D 语音与在线生态** | 仅含开发用 Python WebSocket 脚本（`ws_relay.py`） | **`SocketSubsystemWasm` HTTP/3 WebTransport 不可靠数据报 + WS/WSS 自动回退**、独立 Rust **`WasmNetGateway`**（MIT/Apache-2.0，新增 `/v1/trace` Unreal Insights WS→TCP 中继）、**`WasmWebRTCNet`**（不可靠 `RTCDataChannel` + 浏览器 P2P Listen Server）、**`OnlineSubsystemWasm`**（OAuth2 PKCE + REST/WS 房间 + OPFS 云存档）、**`AudioCaptureWasm`**（Blob-URL `AudioWorklet` SPSC 麦克风采集）与 **`VoiceChatWasm`**（WebRTC + HRTF 3D 空间语音） |
| **浏览器媒体、3D/2D 网页材质、WebCodecs 导出、WebXR 与 NNE** | 仅 Bink Media；缺 XR/NNE/WebBrowser/视频导出 | **`WasmBrowserMedia`**（`<video>` → `UMediaTexture`）、**`WasmMovieCapture`**（零回读 WebCodecs `VideoEncoder` 离线固定步长导出 MP4/WebM）、**3D/2D `WebBrowserWidget_Wasm`**（2D DOM `<iframe>` + 3D 同源 `VideoFrame` 直出 `UWasmWebBrowserTexture2D`）、**`WebXR`**（`WebXRHMD` 双目分屏立体渲染 + `OpenXR_Wasm` 屏蔽）与 **`NNERuntimeWasm`**（Win64/Mac/Linux 宿主 Cooker + ORT-Web WASM/WebGPU 零拷贝 RDG） |
| **UE5 插件大生态兼容** | 核心插件 + GeoReferencing / CommonUI / Bink | 扩展 **`Water`** GPU QuadTree、**`PCG`** StaticMesh DI、**`Niagara`** StaticMesh 与 Buffer 原子 2D/3D 流体网格、**`ChaosFlesh`**、**`Interchange`** 运行时导入、**`GLTFExporter`**、**`MikkTSpace`**、**`ACLPlugin`**、**`RigLogic`**、**`CommonUI`** Wasm 光标修复 |
| **秒开预设、多标签 OPFS 隔离与 Rust 单文件工具链** | 需手工分包 / 单标签 OPFS 锁 / 强依赖 Python | 编辑器一键 **`InstantPlayPreset`**（Balanced/Lossless）、**OPFS 内容寻址缓存 + `SharedWorker` 多标签槽位隔离（`wasm-opfs-broker.js`）+ `WFDP` 二进制差分热更**、**File System Access API 文件选择与多窗口 `popup.html`（`OffscreenCanvas`）**、**一键 PSO 预热抓包（`naga` WGSL 压缩 + `wgsl-lint`）**，以及独立 Rust **`wasmforge-cli`**（MIT/Apache-2.0：UAT 多核并行 Brotli `3.91s`、零 Python 服务 + `--log-json`、`verify`、`diff`/`patch`、IoStore `relayout` 与离线 **`symbolicate`** 崩溃符号化） |
| **Web 前端组件、编辑器真机伴随预览、中文 IME 与显存守卫** | 无内置 JS/TS 桥 / 编辑器缺桌面 SM5 预览 / 无法输入中文 / 显存易 OOM | Clean-Room **`WasmWebBridge`**（`UWasmWebBridgeSubsystem`）+ **`@wasmforge/sdk`**（`<wasmforge-viewport>`、React 18、Vue 3）、**编辑器视口 `WebGPU Desktop SM5` 预览 + 20 Hz 伴随 WebGPU 浏览器预览**、**原生中日韩 IME 与软键盘**（`FWasmTextInputMethodSystem` + `wasm-ime.js`），以及 **`WebGPUMemoryGuard`** 与 **中文 OOM / 设备丢失恢复操作横幅** |
| **Windows 构建、双架构自动路由、诊断与国产信创全栈适配** | 标准 UBT / 单架构 / WinINET 代理拦截 `[::1]` ZenServer / 仅限 Chrome 133+ / 后台 120s 崩溃 | UTF-8 构建（`chcp 65001`）、**`[::1]` ZenServer 自动绕过代理**、可选 **`-WasmDualArch`**（Safari/iOS/鸿蒙/龙芯 `<M134` 自动路由至 lowered `wasm32`）、可选 **`-WasmRelaxedSimd`** 与 **`-WasmLLM`**、**16 GiB** Memory64、**`r.WebGPU.ZeroBlackFrame=1` 零黑块**、**WebGPU Compatibility Mode 全规范闭环（`WGPUTextureBindingViewDimension` / `WGPUCompatibilityModeLimits` / `dpdxFine` 改写 / `CubeArray` 降级）**、**Chromium 124–132 `unorm8x4` `.zyxw` BGRA→RGBA 顶点 Swizzle**、**零 SDK 独立 C11 `VK_LAYER_WASMFORGE_domestic` Vulkan 隐式层**、**企业 CEF/Electron/Nginx/systemd 部署套件**、**国产多核线程帽与 `3072 MB` 内存阶梯**、**`wasmforge-cli`（`xinchuang-audit`、`inspect-wasm`、`wgsl-lint --compat-mode`）**，并通过真机 Chromium `PackagedLyraV2` 实测（**`83/100 Grade B`**，0 校验错误） |

---

## 整体架构

```mermaid
flowchart LR
  subgraph Browser["浏览器标签页（WebAssembly Memory64 + WebGPU）"]
    UE["WasmForge 运行时\n(UE 5.9 Wasm + WebGPURHI)"]
    Render["SM5 桌面 / ES3.1 移动渲染\nLumen GI & Reflections\n大世界 GlobalSDF\nOpt-in WebGPU Nanite"]
    Media["WasmBrowserMedia\nHTML5 <video> -> UMediaTexture"]
    Net["SocketSubsystemWasm\nWebTransport 数据报 + WS 回退"]
    UE --> Render
    UE --> Media
    UE --> Net
  end

  subgraph Infra["部署与联机基础设施"]
    CDN["静态资源 CDN\nCOOP/COEP + 空间分块\n(WasmSpatialChunks.py)"]
    GW["WasmNetGateway (Rust)\nMIT / Apache-2.0\nHTTP/3 QUIC + TLS + CIDR 策略"]
    DS["Unreal 独立服务器\n(标准 UDP)"]
  end

  CDN -- "流式 Pak / IoStore" --> UE
  Net -- "HTTP/3 Datagrams / WSS" --> GW
  GW -- "UDP 转发" --> DS
```

---

## 快速开始（Windows）

1. **前置依赖**：
   - Visual Studio 2022（桌面 C++ 工作负载）
   - Emscripten SDK **`6.0.10`**，设置环境变量 `WASM_EMSDK_ROOT` 指向 `emsdk` 根目录
   - 可选：Rust / Cargo（仅编译 `WasmNetGateway` 需要）
2. **同步官方二进制依赖**：
   ```bat
   Setup.bat
   ```
3. **校验 Wasm SDK**：
   ```bat
   Engine\Build\BatchFiles\RunUBT.bat -Mode=ValidatePlatforms -Platforms=Wasm
   ```
4. **按需本地编译扩展静态库**（输出到已忽略的 `Intermediate/` 目录，不污染 Git）：
   ```bat
   :: 解锁 GeometryProcessing / GeometryScripting / Cesium 运行时切线计算
   python Engine\Platforms\Wasm\Build\BuildThirdParty.py MikkTSpace

   :: 仅当启用 -WasmExceptions 时需要
   python Engine\Platforms\Wasm\Build\BuildThirdParty.py FreeType2WasmEH libPNGWasmEH
   ```
5. **编译与一键打包**：
   - 编辑器内直接打开 **项目设置（Project Settings）→ Platforms → Wasm → WasmForge**，可视化勾选 **零黑块（Zero-Black-Frame）**、**国产显卡模式（Auto / Performance / Conservative / Off）**、**SizeOpt / ThinLTO / 链接期剥离调试信息**、**打包后体积分析报告** 与 **归档国产显卡一键启动脚本**，随后点击顶部 **Platforms → Wasm → Package Project** 即可一站式出包。
   - 命令行打包方式：
   ```bat
   Engine\Build\BatchFiles\RunUBT.bat UnrealEditor Win64 Development
   Engine\Build\BatchFiles\RunUBT.bat UnrealGame Wasm Development
   Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<项目>.uproject -platform=Wasm -clientconfig=Development -build -cook -stage -pak -iostore -package -archive -archivedirectory=<输出目录> -unattended -utf8output
   ```

---

## 实机运行效果与当前验证状态

### Chromium WebGPU 真机实跑 —— 官方 Epic Lyra Starter Game（`desktop SM5`）

已基于 Epic 官方 **Lyra Starter Game** 完整走通「编辑器配置 → Wasm 编链 → 三档着色器 Cook → IoStore/Brotli 打包 → Chromium WebGPU 桌面 SM5 实机对战」全链路（开启默认全部 16 项 WebGPU 提交优化、Lumen GI、Lumen Reflections、阴影、指数高度雾与 TAA，**0 控制台错误**）：

| 实测指标（Lyra `L_LyraFrontEnd` + `L_Expanse`，Development 配置） | 实测数据 |
|---|---|
| `LyraGame.wasm` 体积（原始 → Brotli `.br` 传输） | **`214.78 MiB` → `43.13 MiB`**（传输体积缩减 **`79.9%`**） |
| 全量三档打包产物（`4,044` 个 Cook 资源包，原始 → `.br`） | **`550.68 MiB` → `370.45 MiB`**（首屏传输 **`239.28 MiB`**） |
| 浏览器首次加载至 3D 大厅可交互（`L_LyraFrontEnd`） | **`4.7 s`**（引擎启动 **`1.0 s`**） |
| 实机对战地图（`L_Expanse` Elimination + AI Bot） | **全屏 SM5 Lumen GI / 镜面反射 / 高度雾 / 完整 HUD，0 报错** |

<table>
  <tr>
    <td width="50%" align="center">
      <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-lyra-webgpu-expanse.png" alt="Lyra Starter Game L_Expanse 在 Chrome WebGPU Desktop SM5 中实机运行截图" />
      <br />
      <sub><b>Chrome WebGPU 实机（Desktop SM5）</b> —— Lyra <code>L_Expanse</code> 实机对战画面（Lumen GI、地面镜面反射、阴影、高度雾、AI Bot 与完整 HUD）。</sub>
    </td>
    <td width="50%" align="center">
      <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-lyra-webgpu-lobby.png" alt="Lyra Starter Game 3D 大厅在 Chrome WebGPU Desktop SM5 中实机运行截图" />
      <br />
      <sub><b>Chrome WebGPU 实机（Desktop SM5）</b> —— Lyra 3D 启动大厅（<code>4.7 s</code> 进入可交互画面，零控制台报错）。</sub>
    </td>
  </tr>
</table>

### Unreal 编辑器一键打包与 WasmForge 可视化设置面板

<table>
  <tr>
    <td width="50%" align="center">
      <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-editor-package.png" alt="WasmForge 编辑器 Platforms -> Package Project -> Wasm 打包入口" />
      <br />
      <sub><b>编辑器一键出包入口</b> —— 顶部菜单 <code>Platforms → Package Project → Wasm</code> 与 <code>Windows</code> 并列。</sub>
    </td>
    <td width="50%" align="center">
      <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-editor-settings.png" alt="WasmForge Project Settings -> Platforms -> Wasm (Web) -> WasmForge 设置面板" />
      <br />
      <sub><b>Project Settings → Platforms → Wasm (Web) → WasmForge</b> —— 一键开关零黑块、国产显卡模式、SizeOpt、ThinLTO、体积报告与多平台启动脚本。</sub>
    </td>
  </tr>
</table>

- **已验证**：全部引擎、Editor 设置与插件 C++ 改动（`WebGPURHI`、`Renderer` Substrate/VSM/OIT/Nanite/HairStrands/SoftwareRT/MegaLights/PathTracing、`WebGPUMemoryGuard`、`WasmWebBridge`、`WasmTargetPlatform`、`WebXR`、`OpenXR_Wasm`、`NNERuntimeWasm`、`NNERuntimeRDG`、`AudioCaptureWasm`、`VoiceChatWasm`、`WasmWebRTCNet`、`OnlineSubsystemWasm`、`WasmMovieCapture`、`WebBrowserWidget_Wasm` 与 UBT/UAT）均已在 Wasm Clang 24 + Emscripten、Win64 MSVC 与 .NET 10 下完成全量编译与链接验证；官方 Lyra Starter Game 全链路实机运行、`WasmPrewarmCapture.py` / `WasmSpatialChunks.py` / `WasmStageAnalyzer.py` 自测、`wasmforge-cli`（含 `symbolicate`）与 `WasmNetGateway`（含 `/v1/trace`）Cargo 测试、fMP4/WebM 混流与 JS 桥烟测及 `WasmForgeAudit.py` 洁净室审计全部通过。

<p align="center">
  <img src="Engine/Platforms/Wasm/Docs/images/wasmforge-compat-report.png" alt="WasmForge 真机 Chromium WebGPU 诊断页截图（?compat=1）" width="510" />
  <br />
  <sub>真机 Chromium WebGPU <code>?compat=1</code> 实时探测与诊断导出界面（实时 <code>gpu_bench</code> 吞吐、DXC/FXC 检测、11 项运行环境校验与一键导出 JSON）。</sub>
</p>

- **实验性与后续计划**：
  - 实验性 WebGPU Nanite（`r.Nanite.ProjectEnabled=True`）需浏览器支持 WebGPU `subgroups`，推荐桌面端 Chrome / Edge 测试。
  - 欢迎在 Issues 与 QQ 群提交国产显卡（摩尔线程、景嘉微、格兰菲、兆芯、芯动风华、华为马良、龙芯等）、`WasmBrowserMedia` 与 `WasmNetGateway` 实机测试报告与 PR。

---

## 专题文档
- **[WasmForge GitHub Wiki（完整中英知识库）](https://github.com/XiaoZiTianXiu/WasmForge/wiki)**
- [独立 Fork 声明与协议边界](FORK_NOTICES.md)
- [官方 UE 5.9 Wasm 文档](Engine/Platforms/Wasm/Docs/README.md)
- [插件生态兼容指南](Engine/Platforms/Wasm/Docs/PluginCompatibility.md)
- [浏览器原生视频材质 (`WasmBrowserMedia`)](Engine/Platforms/Wasm/Docs/BrowserMedia.md)
- [多人联机网关 (`WasmNetGateway`)](Engine/Platforms/Wasm/Docs/MultiplayerGateway.md)
- [实验性 WebGPU Nanite 指南](Engine/Platforms/Wasm/Docs/ExperimentalNanite.md)
- [网页包体无损/近无损轻量化指南（秒开预设、OPFS 与一键预热）](Engine/Platforms/Wasm/Docs/WebLightweighting.md)
- [Web 前端双向通信桥 (`WasmWebBridge`) 与显存水位守卫 (`WebGPUMemoryGuard`)](Engine/Platforms/Wasm/Docs/WebBridge.md)
- [零 Python 纯 Rust 工具链 (`wasmforge-cli`, MIT/Apache-2.0)](Engine/Platforms/Wasm/Programs/wasmforge-cli/README.md)
- [零黑块与国产显卡适配指南](Engine/Platforms/Wasm/Docs/DomesticGPUCompatibility.md) · [24 小时信创适配升级计划与验证记录](Engine/Platforms/Wasm/Docs/DomesticXinchuang24hPlan.md)
- [贡献指南](CONTRIBUTING.md) · [安全策略](SECURITY.md)

---

## 社区交流

- **QQ 交流群**：**`597551670`**（欢迎加入交流 UE5 WebAssembly / WebGPU 移植、渲染优化、国产显卡适配与项目落地经验）
- **GitHub Discussions**：https://github.com/XiaoZiTianXiu/WasmForge/discussions
- **问题反馈（Issues）**：https://github.com/XiaoZiTianXiu/WasmForge/issues

---

## 开源许可说明
- **Unreal Engine 引擎本体与修改代码**：遵循 **Unreal Engine End User License Agreement**（[`LICENSE.md`](LICENSE.md)）。
- **`WasmNetGateway`**（`Engine/Platforms/Wasm/Programs/WasmNetGateway/`）、**`wasmforge-cli`**（`Engine/Platforms/Wasm/Programs/wasmforge-cli/`）与 **`wasmforge-delta-wasm`**（`Engine/Platforms/Wasm/Programs/wasmforge-delta-wasm/`）：独立采用 **MIT OR Apache-2.0** 双许可。
