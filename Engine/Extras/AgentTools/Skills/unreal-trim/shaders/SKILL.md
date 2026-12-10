---
name: unreal-trim-shaders
description: Cut an Unreal 5.9 game's shader bytes - shader formats per platform, project permutation switches for unused features, unused material quality levels, material usage flags, debug-view shaders, global shader permutation reach, and shader library compression for DXIL or WGSL - with the key diff, log scan and look checks each needs. Use when shader bytes are a top item. Triggers on phrases such as "shader size", "too many shader permutations", "shrink the shader library", "WGSL size".
---

# Shaders

Measure first: shader bytes per library and format, then per material, vertex factory and shader type from the stable keys,
and the split between global shaders (the engine's renderer) and material shaders ([measure 7](../measure/SKILL.md)). On one
desktop game 85 % of shader bytes were global shaders; on a large web game the WGSL in the boot pack was about 14 MB stored.

## 1. Formats

Ship one shader format per platform. Check the targeted formats in the platform's target settings (for Windows,
`D3D12TargetedShaderFormats`, `D3D11TargetedShaderFormats`, `VulkanTargetedShaderFormats`); a second format in the stage (SM5
next to SM6, SM6 next to an ES3.1 proxy) can be the largest single cut. A large game dropped SM5 on PC: 249,000 shaders and
1.1 GB of install.

## 2. Measure the families before switching

Diff the stable keys of two cooks: every key a switch removes must belong to the family you declared for it (a key outside
it means the switch reaches further than you thought), and no key may be added. Then check the Development log for "Default
Material will be used", "missing usage flag", missing or not-found shaders, PSO errors and compile errors (Shipping writes no
log), then the look gate.

## 3. Project switches for features no content uses

Read-only renderer settings (`[/Script/Engine.RendererSettings]` in DefaultEngine.ini; restart the editor, recook). Measured
on one desktop game (download, MB): `r.MegaLights.Supported=0`, `r.PathTracing=0`, `r.Nanite.AllowSplineMeshes=0`,
`r.Nanite.AllowSkinnedMeshes=0` together -34.8; `RayTracingMode=Inline` (Windows target settings: no ray-generation, hit and
miss shaders when only inline tracing is used) -9.6; `r.HairStrands.Enable=0` -5.1; `r.ClusteredDeferredShading.EnableForProject=
False`, `r.SupportLowQualityLightmaps=False`, `r.VirtualTextures=False`, `r.MeshPaintVirtualTexture.Support=False` and the Lumen
translucent refraction switch together -1.4.

Side effects to know before you switch:
- `r.AllowStaticLighting=False` (projects without baked lighting): the materials' AO starts reaching Lumen and the image darkens;
  pair it with `r.Lumen.ScreenProbeGather.MaterialAO=0` to keep today's look (-1.9 MB on one game, 0 shots outside the floor).
- `r.SkinCache.CompileShaders=False` is a start-up Fatal when ray tracing is on (ray tracing requires the skin cache).
- Switches that save 0 bytes but foreclose features: do not set them (on one game the stationary sky light, point-light
  whole-scene shadows and heterogeneous volumes switches saved nothing).
- A spline or skinned mesh, a groom, a path-traced view or MegaLights added later needs its switch back.

## 4. Material quality levels

For each shader format the platform cooks, discard the quality levels the platform never renders:
`[ForwardShadingQuality_<ShaderFormat> ShaderPlatformQualitySettings]` with `bDiscardQualityDuringCook=True` on the unused
levels (order 0 Low, 1 High, 2 Medium, 3 Epic) and the run-time `r.MaterialQualityLevel` pinned to the kept one in the
platform's device profile. Without the block, every quality-switched material compiles up to four shader maps.

## 5. Material usage flags and parent materials

- Materials used only by Niagara or UI should not carry `bUsedWithStaticMesh` (the static-mesh vertex factory permutations)
  or static-lighting usage; turn off "Automatically Set Usage in Editor" on them. A static mesh that draws such a material later
  logs "missing usage flag" and draws the default material (Development log only).
- Remove stray morph target, clothing, mesh deformer and Nanite usage flags on parent materials; consolidate near-duplicate
  parent materials and static-switch permutations (a large game cut 20,000 shaders and 307 MB with usage audits).

## 6. Release cooker extras

- No debug-view-mode shaders in the release cook (`r.ForceDebugViewModes=2` for the release cooker only).
- The flatten materials (`DefaultFlattenMaterialName` and the HLOD and landscape ones) are loaded only in the editor; pointing
  them at an already-cooked material in the release cook was estimated at 0.74 MB on one game and measured at 4 kB (reverted):
  a good example of why every row is measured.
- No hit-proxy shaders and no editor-only vertex factories in client libraries.

## 7. Global shaders: record, then reach (a 5.9 trim feature, when present)

1. Record which global (type, permutation) pairs a project requests: a Development build with `-RecordGlobalShaderRequests`
   over 20-30 runs that cover every map, quality preset and feature.
2. Drop only dimensions gated by read-only project settings that no request site can build under the project's settings
   (`r.Shaders.ProjectReachableGlobalPermutations` bits: hair, Nanite material cache, Lumen hardware ray-traced hit lighting
   and refraction, instanced stereo, screen-probe bent-normal combinations, debug and tuning selectors pinned in cooked
   games, a deferred-light content contract, compute post passes). Proceed only if the record shows the dropped set is never
   requested and is worth it (one game: 1,432 pairs, -10.0 MB download, -4.7 %).
3. A dropped global shader the renderer asks for is fatal (at start-up verification or as a null at first use): dimensions
   that follow run-time scalability cannot be cook-gated. Keep the mask the same for every platform the mask's readers
   serve (a platform-conditional exemption once dropped a temporal AA permutation: the mask is read at a dozen sites).
4. Gate: the stable-key diff shows exactly the declared pairs gone, every kept shader byte-identical, no `MISSING` request in
   the record runs on the new build, smoke and look pass.

## 8. Shader library compression

- **WGSL (web):** text that Brotli compresses about 20:1 (35 MB raw to 1.4-1.9 MB on one game): store shader groups
  uncompressed in the container (`bFilterShaderGroupCompression=True` in the platform's packaging settings) so the transport
  compresses them. Very large unrolled shaders: the web shader format's loop rule recompiles with loops kept when the WGSL is
  over 256 KB (one sky shader went from 1.46 MB to 90 KB and from 5 s to 0.2 s of pipeline compile).
  Minifying WGSL cuts raw bytes and memory, not the wire.
- **DXIL (desktop):** larger shader groups save bytes and cost shader-creation CPU (2 MiB groups +53 %, 4 MiB +173 % on one
  game); the 5.9 lossless library format (DXIL field split with a decoded-group cache, when present) took one library from 12.6 to
  6.6 MB stored. Gate every library change on start-up time (cold and warm, interleaved).
- Shaders are compressed with a fast codec for decode speed; a slower codec at a higher level saves little here.

## 9. After any shader change

`-SkipCook` is invalid when a global shader or `.usf`/`.ush` file changed. Check that the shader format DLLs the editor and the
shader compile workers load are fresh (a stale format DLL keyed the DDC with its old version and shipped old shaders for days
on one project).
