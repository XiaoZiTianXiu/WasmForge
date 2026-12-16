# WasmForge — Experimental WebGPU Nanite (Wait-Free 32-Bit Atomic VisBuffer Emulation)

Official UE 5.9 disables Nanite on `SP_WEBGPU_SM5` because WebGPU / WGSL lacks 64-bit texture atomics (`ImageInterlockedMaxUInt64`). **WasmForge** adds a clean-room, opt-in experimental WebGPU Nanite rasterization backend built directly on UE 5.9's `COMPILER_WGSL` and core 32-bit storage-buffer atomics.

## Architecture
- **Wait-Free 3-Word-Per-Pixel Storage Buffer (`OutEmulatedVisBuffer`)**:
  - Layout per pixel (`Base = (y * Width + x) * 3`):
    - `[0]`: Exact 32-bit IEEE-754 float depth bits (`InterlockedMax`).
    - `[1]`: `(DepthKey16 << 16) | (Payload & 0xFFFF)` (`InterlockedMax`).
    - `[2]`: `(DepthKey16 << 16) | (Payload >> 16)` (`InterlockedMax`).
  - `DepthKey16 = (DepthInt >> 14) & 0xFFFF` is strictly monotonic over all saturated `[0, 1]` depths (`0x00000000..0x3F800000`), requiring **zero spin-locks** (guaranteed SIMD/subgroup deadlock-free).
- **Seed & Resolve Integration (`NaniteWebGPUEmulatedVisBuffer.usf`)**:
  - `InitRasterContext` allocates `Nanite.WebGPU.EmulatedVisBuffer` and either clears it to zero or seeds it from `VisBuffer64` / `DepthBuffer`.
  - At the end of `AddPass_Rasterize`, `ResolveEmulatedVisBufferCS` writes `(Payload, Depth)` back into UE's standard `PF_R32G32_UINT` `VisBuffer64` (or `PF_R32_UINT` `DepthBuffer`), keeping all downstream Nanite shading, binning, and depth passes unmodified.
- **Classic / CSM Shadows**: `DoesPlatformSupportVirtualShadowMaps` explicitly returns `false` on WebGPU shader platforms so WebGPU Nanite cleanly uses CSM/classic shadows without requiring 64-bit VSM page-pool atomics.

## Opt-In Configuration
WebGPU Nanite is **off by default** (`r.Nanite.ProjectEnabled=False` in `BaseWasmEngine.ini`) so standard web builds pay zero cook/shader overhead. To opt in for a desktop-tier WebGPU project (`bTargetDesktopTier=True` on adapters with `subgroups`):

```ini
; <Project>/Config/Wasm/WasmEngine.ini
[/Script/Engine.RendererSettings]
r.Nanite.ProjectEnabled=True
```

## Current Scope & Limitations
- Requires `SP_WEBGPU_SM5` + browser WebGPU `subgroups` (`GRHISupportsWaveOperations`).
- Nanite Tessellation (`r.Nanite.Tessellation=0`), Persistent Threads Culling (`r.Nanite.PersistentThreadsCulling=0`), Virtual Shadow Maps, Nanite Debug Visualization, and Hardware Ray Tracing remain disabled on WebGPU.
