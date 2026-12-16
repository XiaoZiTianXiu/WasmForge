# WasmForge — UE 5.9 Plugin Ecosystem Compatibility on Wasm / WebGPU

WasmForge extends official UE 5.9 `Engine/Platforms/Wasm` with targeted WebGPU (`COMPILER_WGSL`) and WebAssembly (`wasm64` + pthreads + SIMD128) adaptations across major rendering, FX, geometry, import/export, and animation plugins.

## Built-In Official UE 5.9 Wasm Plugins (Preserved Unchanged)
- `GeoReferencing` (`PROJ_Wasm`), `CommonUI`, `OodleNetwork`, `PlatformCrypto`, `BinkMedia`, `WasmDeviceProfileSelector`, `HTTP` (`fetch()`), `WebSockets` (`IWebSocket`).

## WasmForge Plugin Extensions & WebGPU Parity Adaptations

| Plugin / Library | Files | Summary |
|---|---|---|
| **Water** | `Engine/Plugins/Experimental/Water/Source/Runtime/Private/WaterQuadTreeGPU.cpp` | Clamps WebGPU MSAA to `1x`/`4x`, selects safe serial bucket prefix sum on WebGPU, and attaches a matching `PF_R8` dummy color target on depth-only occlusion raster passes. |
| **PCG** | `Engine/Plugins/PCG/Shaders/Private/PCGStaticMeshDataInterface.ush`, `PCGStaticMeshDataInterface.cpp` | Unpacks packed typed mesh buffers (`IndexBuffer` 16/32-bit, `TangentBuffer` SNORM8/16, `UVBuffer` half2/float2, `ColorBuffer` UNORM8x4) under `#if COMPILER_WGSL`. |
| **Niagara** | `NiagaraDataInterfaceStaticMesh.*`, `NiagaraDataInterfaceStaticMeshTemplate.ush`, `NiagaraDataInterfaceGrid2DCollection.cpp`, `NiagaraDataInterfaceGrid3DCollection.cpp` | Adds `#if COMPILER_WGSL` packed mesh buffer unpacking for StaticMesh GPU emitters and promotes unsupported 3-channel UAV storage formats (`PF_FloatR11G11B10`, `PF_FloatRGB`, `PF_R9G9B9EXP5`) to `PF_FloatRGBA` on WebGPU. |
| **ChaosFlesh** | `ChaosFleshEngine.Build.cs`, `DIFleshDeformer.ush` | Skips host-only USD SDK initialization for `UnrealTargetPlatform.Wasm` and unpacks `PF_R16F` half buffers via `StructuredBuffer<uint>` + `f16tof32()` under `#if COMPILER_WGSL`. |
| **Interchange** | `Engine/Platforms/Wasm/Plugins/Interchange/Runtime/Interchange_Wasm.uplugin`, `InterchangeWorkerHandler.cpp` | Enables runtime in-process glTF/OBJ/image import on `Wasm` without attempting child process spawning (`#if PLATFORM_WASM`). |
| **GLTFExporter** | `Engine/Platforms/Wasm/Plugins/Enterprise/GLTFExporter/` | Enables `GLTF_EXPORT_ENABLE=1` for runtime glTF 2.0 export on `Wasm`. |
| **MikkTSpace** | `Engine/Platforms/Wasm/Source/ThirdParty/MikkTSpace/MikkTSpace_Wasm.Build.cs`, `BuildThirdParty.py MikkTSpace` | Compiles `libMikkTSpace.a` from engine sources into gitignored `Intermediate/ThirdParty/MikkTSpace/wasm64/`, unlocking `GeometryProcessing`, `GeometryScripting`, `MeshModelingToolset`, and `CesiumForUnreal`. |
| **ACLPlugin & RigLogic** | `Engine/Platforms/Wasm/Plugins/Animation/{ACLPlugin,RigLogic}/` | Enables Wasm SIMD128 SSE emulation and disables x86/ARM runtime CPU feature probing for animation compression and MetaHuman DNA. |
| **World Partition Spatial Chunks** | `Engine/Platforms/Wasm/Build/Tools/WasmSpatialChunks.py` | Groups World Partition cells along a 2D Morton Z-order curve into bounded `Platforms=Wasm` pakchunk rules (`DefaultPakFileRules.ini`) + JSON summary reports. |

## Verification Guidelines for Plugin Authors
1. **Typed Buffers (`Buffer<T>`)**: Under `#if COMPILER_WGSL`, 8-bit/16-bit/SNORM/UNORM/half typed views have no hardware format conversion; declare `StructuredBuffer<uint>` and unpack explicitly.
2. **Storage Textures (`RWTexture*`)**: Avoid 3-channel UAV formats on WebGPU; promote to `PF_FloatRGBA`.
3. **Raster Passes**: Attach a `PF_R8` dummy render target on depth-only passes declaring `SV_Target0`, and clamp MSAA to `1` or `4`.
4. **Plugin Extensions**: Place Wasm-only plugin descriptors under `Engine/Platforms/Wasm/Plugins/...` with `"bIsPluginExtension": true`.
