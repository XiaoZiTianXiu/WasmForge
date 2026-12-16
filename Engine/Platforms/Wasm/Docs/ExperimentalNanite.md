# WasmForge — Experimental WebGPU Nanite (Wait-Free, Tear-Free 2-Word 32-Bit Atomic VisBuffer Emulation)

Official UE 5.9 disables Nanite on `SP_WEBGPU_SM5` because WebGPU / WGSL lacks 64-bit texture atomics (`ImageInterlockedMaxUInt64`). **WasmForge** adds a clean-room, opt-in experimental WebGPU Nanite rasterization backend built directly on UE 5.9's `COMPILER_WGSL` and core 32-bit storage-buffer atomics.

## Architecture
- **Wait-Free, Tear-Free 2-Word-Per-Pixel Storage Buffer (`OutEmulatedVisBuffer`, 8 bytes/pixel)**:
  - Layout per pixel (`Base = (y * Width + x) * 2`):
    - `[0]`: Exact 32-bit IEEE-754 float depth bits (`InterlockedMax`).
    - `[1]`: Intact 32-bit payload (`(VisibleClusterIndex << 7) | TriIndex`), written via a single indivisible 32-bit `InterlockedExchange` only after winning strict `DepthInt > PrevDepth` and re-verifying `CurDepth == DepthInt` via an atomic load (`InterlockedOr(..., 0u)`).
  - Never splits `Payload` across two words (eliminating bitwise chimera cluster/triangle IDs on overlapping surfaces within narrow depth intervals) and uses **zero spin-locks** (guaranteed SIMD/subgroup deadlock-free).
- **Seed & Resolve Integration (`NaniteWebGPUEmulatedVisBuffer.usf`)**:
  - `InitRasterContext` allocates `Nanite.WebGPU.EmulatedVisBuffer` (`NumPixels * 2` uint32s) and either clears it to zero or seeds it from `VisBuffer64` / `DepthBuffer`.
  - At the end of `AddPass_Rasterize`, `ResolveEmulatedVisBufferCS` writes `(Payload, Depth)` back into UE's standard `PF_R32G32_UINT` `VisBuffer64` (or `PF_R32_UINT` `DepthBuffer`), keeping all downstream Nanite shading, binning, and depth passes unmodified.
  - `FInstanceCull_CS`, `FMicropolyRasterizeCS`, `FHWRasterizeVS`, and `FHWRasterizePS` compile for WebGPU when `UsesWebGPUEmulatedVisBuffer(Platform)` is true.
- **Classic / CSM Shadows**: `DoesPlatformSupportVirtualShadowMaps` explicitly returns `false` on WebGPU shader platforms so WebGPU Nanite cleanly uses CSM/classic shadows without requiring 64-bit VSM page-pool atomics.

## Opt-In Configuration
WebGPU Nanite is **off by default** (`r.Nanite.ProjectEnabled=False` in `BaseWasmEngine.ini`) so standard web builds pay zero cook/shader overhead and keep compact non-Nanite fallback meshes. To opt in for a desktop-tier WebGPU project (`bTargetDesktopTier=True` on adapters with `subgroups` and `>= 8` storage textures per shader stage):

```ini
; <Project>/Config/Wasm/WasmEngine.ini
[/Script/Engine.RendererSettings]
r.Nanite.ProjectEnabled=True
```

## Known WebGPU Runtime Considerations & Limitations
- Requires `SP_WEBGPU_SM5`, browser WebGPU `subgroups` (`GRHISupportsWaveOperations`), and `maxStorageTexturesPerShaderStage >= 8` (for Nanite Compute BasePass GBuffer outputs).
- When `r.WebGPU.AsyncPipelines=1` compiles new Nanite material shading bins on first view, skipped compute dispatches can briefly appear as transient black tiles until compilation completes; use `ShaderHotList` / prewarm passes in Shipping builds.
- Nanite Tessellation (`r.Nanite.Tessellation=0`), Persistent Threads Culling (`r.Nanite.PersistentThreadsCulling=0`), Virtual Shadow Maps, Nanite Debug Visualization, and Hardware Ray Tracing remain disabled on WebGPU.
