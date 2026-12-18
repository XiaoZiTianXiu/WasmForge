# WasmForge Web Bridge (`WasmWebBridge`) & WebGPU Memory Guard

WasmForge ships two production-grade runtime systems built directly into the engine so web apps (Vue, React, Next.js, digital twin consoles, and browser games) integrate cleanly with Unreal Engine 5.9 and stay resilient under long-session browser memory pressure:

1. **`WasmWebBridge` Plugin + `window.wasmforge` JS/TS SDK** — thread-safe, Memory64-safe bidirectional JSON and binary (`Uint8Array` / `Float32Array`) messaging between Unreal Engine (Blueprints & C++) and the host web page.
2. **`WebGPUMemoryGuard` (`WebGPURHI`)** — 1 Hz live WebGPU VRAM + Wasm linear heap watermark monitor with 3-tier hysteresis (`Normal` → `Pressure` → `Critical`) that smoothly scales texture streaming pool & screen percentage and trims stale caches before the browser tab hits OOM.

---

## 1. `WasmWebBridge` Plugin & `window.wasmforge` SDK

### Architecture

- **Engine Plugin**: `Engine/Platforms/Wasm/Plugins/Runtime/WasmWebBridge/` (`EnabledByDefault: true`, compiles cleanly on both native Editor Win64/Linux/Mac and Wasm).
- **Subsystem**: `UWasmWebBridgeSubsystem` (`UGameInstanceSubsystem`) — available immediately in Blueprints (`Get Game Instance` → `Get Subsystem (WasmWebBridgeSubsystem)`) and C++ (`GetGameInstance()->GetSubsystem<UWasmWebBridgeSubsystem>()`).
- **Browser SDK**: `Engine/Platforms/Wasm/Build/Template/wasmforge-bridge.js` (auto-staged and loaded by `index.html`, exposing `window.wasmforge`).
- **TypeScript Types**: `Engine/Platforms/Wasm/Plugins/Runtime/WasmWebBridge/WebSDK/wasmforge-bridge.d.ts`.

#### Thread & Memory64 Safety
- **Browser → UE**: `window.wasmforge.send()` / `sendBinary()` queues messages while UE boots (zero boot-race bugs!). Once `UWasmWebBridgeSubsystem::Initialize()` attaches, all queued messages flush into lock-free MPSC `TQueue`s and dispatch on the **GameThread** each tick.
- **UE → Browser**: `SendMessageToWeb()` / `SendBinaryToWeb()` / `NotifyWebReady()` / `SetCanvasTransparent()` copy payload bytes and proxy asynchronously to the browser main thread via `emscripten_proxy_async`.
- **Memory64-Safe ABI**: Heap addresses cross `EM_JS` / `EMSCRIPTEN_KEEPALIVE` as `double` (`UPTRINT`), working identically under both lowered Memory64 (`-WasmLowerMemory64`) and native 64-bit Memory64 (`-NoWasmLowerMemory64`).
- **Editor / Native Safety**: On Win64/Linux/Mac Editor and PIE, calls safely no-op and `IsRunningInBrowser()` returns `false`.

---

### Frontend Usage (Vue / React / TypeScript)

```ts
/// <reference path="path/to/wasmforge-bridge.d.ts" />

const bridge = window.wasmforge!;

// 1. Subscribe to JSON messages from UE Blueprint/C++
const unsub = bridge.on<{ fps: number; selectedId: string }>('telemetry', (data) => {
  console.log('Selected actor:', data.selectedId, 'FPS:', data.fps);
});

// 2. Subscribe to high-frequency binary payloads (e.g., Float32Array sensor stream)
bridge.onBinary('poseStream', (bytes) => {
  const floats = new Float32Array(bytes.buffer, bytes.byteOffset, bytes.byteLength / 4);
  console.log('Camera XYZ:', floats[0], floats[1], floats[2]);
});

// 3. Send messages anytime (safe even before UE finishes loading — auto-queued!)
bridge.send('camera.flyTo', { target: 'Tower_A', duration: 1.5 });
bridge.sendFloats('control.axes', [0.25, -0.5, 1.0]);

// 4. Wait until UE signals readiness
bridge.whenReady().then((meta) => {
  console.log('UE scene ready:', meta);
});

// Clean up inside React useEffect / Vue onUnmounted:
// unsub();
```

### Unreal Engine C++ Usage

```cpp
#include "WasmWebBridgeSubsystem.h"

void AMyPlayerController::BeginPlay()
{
    Super::BeginPlay();

    if (UWasmWebBridgeSubsystem* Bridge = GetGameInstance()->GetSubsystem<UWasmWebBridgeSubsystem>())
    {
        Bridge->OnMessageReceivedNative.AddWeakLambda(this, [this](const FString& Channel, const FString& PayloadJson)
        {
            if (Channel == TEXT("camera.flyTo"))
            {
                HandleFlyToJson(PayloadJson);
            }
        });

        Bridge->SendMessageToWeb(TEXT("telemetry"), TEXT("{\"status\":\"connected\"}"));
        Bridge->NotifyWebReady(TEXT("{\"map\":\"MainLevel\"}"));
    }
}
```

### Blueprint API (`UWasmWebBridgeSubsystem`)

| Node / Function | Description |
|---|---|
| `OnMessageReceived (Channel, PayloadJson)` | Blueprint assignable delegate fired on the GameThread for `window.wasmforge.send()` |
| `OnBinaryReceived (Channel, Data)` | Blueprint assignable delegate fired on the GameThread for `window.wasmforge.sendBinary()` / `sendFloats()` |
| `SendMessageToWeb(Channel, PayloadJson)` | Sends JSON or plain UTF-8 text to `window.wasmforge.on(Channel, fn)` |
| `SendBinaryToWeb(Channel, Data)` | Sends `TArray<uint8>` as a detached `Uint8Array` to `window.wasmforge.onBinary(Channel, fn)` |
| `NotifyWebReady(MetadataJson)` | Resolves `window.wasmforge.whenReady()` and dispatches `'wasmforge-ready'` |
| `IsRunningInBrowser()` | Pure node: `true` in Wasm browser runtime, `false` in Editor/desktop |
| `SetCanvasTransparent(bTransparent)` | Toggles transparent CSS background on `html`/`body`/`#canvas` for HTML overlay scenes |

---

## 2. Embeddable `<wasmforge-viewport>` Web Component, React 18 & Vue 3 SDK

For single-page applications (SPAs) such as React, Vue 3, or Next.js digital-twin consoles, mounting Unreal Engine directly in the host document makes it impossible to cleanly reclaim multi-gigabyte WebAssembly linear memory, WebGPU devices, and Emscripten pthread Web Workers on route navigation.

WasmForge provides a zero-dependency `@wasmforge/sdk` package in [`Engine/Platforms/Wasm/Plugins/Runtime/WasmWebBridge/WebSDK/`](../Plugins/Runtime/WasmWebBridge/WebSDK/):

- **Framework-agnostic Custom Element (`wasmforge-viewport.js`)**: mounts the UE stage inside a sandboxed same-origin `<iframe>` with a customizable `<slot name="loading">` splash shell and an automatic `postMessage` relay built directly into `wasmforge-bridge.js`.
- **100% Safe Unmount (`unmount()`)**: requests clean UE teardown via `wasmforge:unmount`, resets the iframe to `about:blank`, and detaches it — forcing the browser to immediately reclaim all Wasm linear memory, pthread Workers, and WebGPU GPU resources when a React component or Vue route unmounts.
- **Typed Framework Bindings**:
  - **React 18+ (`@wasmforge/sdk/react`)**: `<WasmForgeViewport />` component + `useWasmForge()` hook (`ready`, `status`, `memoryGuard`, `opfs`, `send`, `sendBinary`, `sendFloats`, `on`, `onBinary`, `unmount`).
  - **Vue 3 (`@wasmforge/sdk/vue`)**: `useWasmForge()` reactive composable (`ref`s + automatic `onUnmounted` teardown).

```html
<!-- Plain HTML / Custom Element -->
<script type="module" src="./WebSDK/wasmforge-viewport.js"></script>
<wasmforge-viewport id="vp" src="/ue-build/index.html" compat="auto" transparent>
  <div slot="loading">Loading 3D Scene...</div>
</wasmforge-viewport>
<script type="module">
  const vp = document.getElementById('vp');
  vp.addEventListener('wasmforge-ready', () => vp.send('camera.flyTo', { target: 'Tower_A' }));
  vp.on('telemetry', (data) => console.log('Telemetry:', data));
</script>
```

See [`WebSDK/README.md`](../Plugins/Runtime/WasmWebBridge/WebSDK/README.md) for full React 18 and Vue 3 examples.

### Editor Companion WebGPU Preview & 20 Hz Live Camera Sync (`WasmPlatformEditor`)

To inspect a true packaged WebGPU build side-by-side while editing lighting, materials, or level layout in Unreal Editor:

- **In-Editor Viewport Preview (no packaging required)**: open **Settings → Preview Platform → Wasm** and select **`WebGPU Desktop SM5`** (`SP_WEBGPU_SM5` + `Wasm_Desktop` DeviceProfile, enabled when `bTargetDesktopTier=True`), **`WebGPU Deferred`**, or **`WebGPU Forward`**.
- **Side-by-Side True WebGPU Companion Preview**: open **Tools → WasmForge → WasmForge WebGPU Preview** (or run console command `Wasm.Preview [desktop|deferred|forward|compat]`).
  - Automatically starts `wasmforge-cli serve` (falling back to `serve.py`) on `Saved/StagedBuilds/Wasm` and opens a borderless Chrome/Edge `--app` window (`?tier=desktop&wf-sync=1`).
  - Streams the active Editor perspective viewport location, rotation, and FOV at **20 Hz** over loopback `POST /__wasmforge/editor-camera` → SSE `/__wasmforge/editor-camera/stream` → `wasmforge-bridge.js` → `UWasmWebBridgeSubsystem` (automatically driving a transient `ACameraActor` view target, with zero Blueprint setup required; toggle off via menu or `Wasm.CameraSync 0` to restore gameplay camera control immediately).

---

## 3. Native CJK IME & Mobile Virtual Keyboard (`FWasmTextInputMethodSystem` + `wasm-ime.js`)

Stock Emscripten canvas key handlers drop non-ASCII input and cannot trigger Chinese/Japanese/Korean IME candidate windows or mobile soft keyboards. WasmForge implements a full UE `ITextInputMethodSystem` (`WasmTextInputMethodSystem.h/.cpp` inside `ApplicationCore`) paired with `wasm-ime.js`:

- **Hidden Anchored `<input>` Overlay**: automatically activates whenever any Slate `SEditableText` / UMG `EditableTextBox` gains focus, tracks the Slate caret rect (`NotifyLayoutChanged`) so the OS IME candidate popup floats directly beside the in-engine text box, and blurs cleanly on deactivate.
- **Full Composition Lifecycle**: bridges `compositionstart`, `compositionupdate` (live pre-edit underline inside Slate), `compositionend` (UTF-8 commit), and direct mobile virtual keyboard `input` events — while suppressing duplicate browser `keyCode == 229` / `"Process"` keydowns in `WasmApplication.cpp`.
- **Memory64 & Thread Safe**: crosses `EM_JS` / `EMSCRIPTEN_KEEPALIVE` with `double` pointer ABI into a lock-free MPSC queue drained on the GameThread in `FWasmApplication::PumpMessages`.

---

## 4. `WebGPUMemoryGuard` (`WebGPURHI`)

Long-running browser sessions (large open worlds, digital twins, rapid level switching) can hit browser tab memory limits before users notice. `WebGPUMemoryGuard` continuously tracks live WebGPU allocations (`FWebGPUTexture` + `FWebGPUBuffer` lock-free atomic counters) alongside the WebAssembly linear heap (`emscripten_get_heap_size()` vs `emscripten_get_heap_max()`).

### 3-Tier Hysteresis State Machine

Evaluated once per second on frame present (`WebGPUViewport.cpp`):

| State | Trigger Condition | Automatic Mitigation (GameThread-safe) |
|---|---|---|
| **`Normal`** | Below recovery threshold (`< 60%`) for `>= 5 s` | Restores original baseline `r.Streaming.PoolSize` and `r.ScreenPercentage` |
| **`Pressure`** | VRAM or Heap ratio `>= 75%` | Scales `r.Streaming.PoolSize` to `75%` of baseline (floor `128 MB`) and `r.ScreenPercentage` to `85%` (floor `70%`) |
| **`Critical`** | VRAM or Heap ratio `>= 85%` | Scales `r.Streaming.PoolSize` to `50%` (floor `96 MB`), `r.ScreenPercentage` to `72%` (floor `60%`), aggressively trims stale WebGPU bind-group cache entries (`>= 15` frames old), and broadcasts `FCoreDelegates::GetMemoryTrimDelegate()` (10 s cooldown) |

### Console Variables & Runtime Telemetry

| Control | Default | Purpose |
|---|---|---|
| `r.WebGPU.MemoryGuard` | `1` | Enable (`1`) or disable (`0`) MemoryGuard (`-NoWebGPUMemoryGuard` or `?memguard=0` disables at boot) |
| `r.WebGPU.MemoryGuard.VramBudgetMB` | `0` | Explicit VRAM budget in MB (`0` = auto: `512 MB` conservative/<=4 GB RAM, `1024 MB` 8 GB / Domestic Perf, `1536 MB` 16+ GB) |
| `r.WebGPU.MemoryGuard.HeapWarnRatio` | `0.75` | Utilization ratio entering `Pressure` |
| `r.WebGPU.MemoryGuard.HeapCriticalRatio` | `0.85` | Utilization ratio entering `Critical` |
| `r.WebGPU.MemoryGuard.RecoveryRatio` | `0.60` | Utilization ratio required to recover toward `Normal` |
| `r.WebGPU.MemoryGuard.RecoverySeconds` | `5.0` | Hysteresis hold time before stepping down pressure |
| `webgpu.MemoryGuardStatus` | Console command | Logs current VRAM/Heap ratios, state, pool size, screen percentage, and trim count |
| `window.ueMemoryGuard` | Live JS object | Updated every 1 Hz in the browser for React/Vue HUDs and telemetry dashboards |

Editor toggle: **Project Settings → Platforms → Wasm → WasmForge → Enable WebGPU VRAM & Heap Watermark Guard** (`bEnableMemoryGuard=True`).
