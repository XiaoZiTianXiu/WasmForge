# AVBOIT - Adaptive Voxel-Based Order Independent Transparency

Implementation of "Adaptive Voxel-Based Order Independent Transparency" (Michal Drobot,
Advances in Real-Time Rendering, SIGGRAPH 2025) for both Nanite and non-Nanite translucency.
No raster-ordered views (ROVs) are used anywhere - the technique is built entirely on plain
UAV atomics, which is what distinguishes it from the existing `r.OIT.SortedPixels` MLAB path.
`r.OIT.Method` selects the technique at runtime (0 = none, 1 = AVBOIT [default], 2 = MLAB);
each falls back to standard sorted translucency when its project/platform support is missing.

## Algorithm overview

Transparency composition needs, per event i at depth z_i, the transmittance integral of
everything in front of it: prod_{j: z_j < z_i} (1 - a_j). AVBOIT approximates that integral
with a camera-aligned froxel volume:

1. **Adaptive depth curve** - a logarithmic slice distribution over [near, far] is built per
   frame. Occupancy of *virtual* slices (up to `r.AVBOIT.VirtualSlices`) is marked from the
   view-space depth ranges of visible translucent geometry - per-instance GPUScene bounds on
   the GPU by default (`r.AVBOIT.GPUOccupancy`), or per-primitive bounds on the CPU - and a
   prefix sum compacts occupied virtual slices into at most `r.AVBOIT.PhysicalSlices` physical
   slices, producing a 1D **depth-warp LUT**. The GPU build keeps the curve at the finest
   virtual resolution and encodes its halving level as shift bits in each LUT entry
   (`AVBOITDefinitions.h`), so no CPU readback is needed. Empty depth ranges cost neither
   memory nor integration time, and effective slice density adapts to where transparent
   content actually is. The curve is shaped at a 128-slice reference and subdivided
   uniformly for any slice count (`MakeDepthCurve`): `CalculateGridZParams` treats the
   distribution scale as slices per octave and degenerates at thousands of virtual slices.
2. **Extinction splat prepass** - all translucent draws render at reduced resolution
   (`r.AVBOIT.PixelSize`, default 1/8th) with a slim material shader that evaluates opacity
   only and splats extinction (-log(1-a)) into the froxel volume with `InterlockedAdd`:
   - scalar events: 8-bit fixed point, 4 slices packed per uint32 (one atomic per splat,
     linear-filtered across two slices).
   - chromatic events (colored transmittance): 10|10|10 fixed point in a separate, sparser
     RGB volume (splat cost only paid for colored glass).
   - overflow: adds that saturate a word record the slice index via `InterlockedMin` into an
     overflow texture; integration saturates at that depth (paper's "overflow min depth",
     replacing the 2-10x more expensive compare-exchange spinlock).
   - wave merge (`r.AVBOIT.WaveMergeSplat`, SM6): lanes targeting the same froxel word sum
     their contributions and issue a single atomic, cutting contention under stacked
     particle overdraw; the merged add is bit-identical to per-fragment atomics.
   - coverage: a froxel receives a triangle's full extinction when the triangle covers its
     center. The optional `AVBOIT_SPLAT_COVERAGE` compile define (`AVBOITDefinitions.h`, off by
     default) scales extinction by the covered fraction instead - 4x MSAA `SV_Coverage` on the
     hardware paths, conservative rasterization with analytic edge coverage in the Nanite
     software rasterizer - toggled at runtime with `r.AVBOIT.SplatCoverage`.
3. **Integration** - a compute pass walks each froxel column front to back, merging scalar +
   RGB extinction, and writes a 3D **transmittance integral LUT** (RGBA8: rgb = per-channel
   transmittance). Each entry is the integral to the *near side* of its slice, excluding that
   slice's own extinction, so a surface sampling its own slice is not occluded by itself. It
   also emits the slice at which transmittance reaches ~zero.
4. **Zero-transmittance early-out** - a compute pass conservatively reduces the
   zero-transmittance slice per 16x16 screen tile and emits one quad per tile; the quads are
   drawn (depth-write) into scene depth right before translucency (after everything else has
   sampled depth), so HiZ kills every translucent pixel behind fully opaque smoke. Tiles whose
   zero slice is the last slice group are skipped: it also holds every depth clamped past the
   far plane, so it has no real far boundary.
5. **Translucent base pass** - translucent draws render in *any* order at full resolution.
   Each pixel samples the LUT at its depth and outputs to three additive MRTs. The paper
   biases the sample -2 slices to clear the surface's own splat, which also skips the occluders
   a slice or two in front; here the LUT already excludes the sampled slice, so no bias is
   needed and no real occluder is skipped. The weight is floored at the LUT's 1/255 step so a
   pixel whose layers all read 0 still normalizes in the resolve:
   - MRT0: C_i * w_i (premultiplied color, weighted by sampled transmittance w_i = T(z_i))
   - MRT1: a_i * w_i (normalization denominator)
   - MRT2: -log(1 - a_i) (full-resolution accumulated extinction, RGB for colored glass)
6. **Resolve** - a fullscreen pass composites onto scene color:
   `C = Accum * (1 - T) / max(N, eps) + SceneColor * T`, with `T = exp(-AccumExt)` per
   channel. When N ~ 0 (pure additive content) the normalization is skipped and MRT0 is
   added directly - additive events carry their own T(z_i) weight from step 5.
   Inline buckets composite with dual source blending (chromatic T as the
   destination factor); separate-translucency buckets write the resolved color
   plus a per-channel transmittance modulate texture, which the standard
   composition applies as `Scene * modulate.rgb + color.rgb` - chroma preserved
   on both paths.

## Pass placement (FDeferredShadingSceneRenderer)

```
Opaque + Nanite base pass, decals, SSAO
  |
  v
AVBOIT::InitViewResources             (occupancy -> warp LUT: GPU voxelize CS pair, or CPU
                                       bounds when r.AVBOIT.GPUOccupancy=0; async: volume clears)
AVBOIT extinction splat prepass       (low res; EMeshPass::AVBOITExtinction + Nanite SW/HW splat)
AVBOIT integration CS                 (async: froxels -> 3D transmittance LUT + zero-trans slice)
  |
  v
Deferred lighting / reflections / fog (graphics; overlaps the async clears + integration)
  |
  v
AVBOIT early-out depth                (tile quads into scene depth; AFTER all depth samplers)
  |
  v
RenderTranslucency                    (per pass bucket: draws sample LUT, output weighted MRTs)
AVBOIT resolve                        (per pass bucket: composite MRTs onto target)
```

The prepass runs before the deferred lighting block so the volume clears and the
integration (both `r.AVBOIT.AsyncCompute`, default on, requires
`GSupportsEfficientAsyncCompute`) execute on the async queue underneath the
lighting/reflection/fog graphics work; the first consumer of the LUT is the
translucent base pass, so the fence lands well after the async work has finished.
Only the early-out depth write stays immediately before translucency: it makes
fully-extinguished tiles depth-opaque, which must not be visible to lighting,
SSR or fog depth sampling.

Per-bucket resolve keeps `TPT_TranslucencyStandard` / `TPT_TranslucencyAfterDOF` etc.
composition order intact: MRT2 accumulates only the bucket's own extinction so background
attenuation multiplies correctly across buckets, while color weights use the global LUT so
inter-bucket occlusion is still respected.

Buckets with no mesh draws (no parallel mesh pass and no Nanite translucency bins) skip
the accumulation targets, their clears and the resolve entirely; simple/view elements use
conventional blending on the color target and need none of it. Views that composite the
separate color texture straight back to scene color (underwater / downsampled translucency)
resolve directly onto that local target with the same dual-source blend as the inline
path - their composition has no modulate input, so the separate color + modulate pair is
neither needed nor correct there.

## Nanite vs non-Nanite

Both paths share the froxel volume, the LUT, the base-pass MRT layout and the resolve:

- **Non-Nanite splats**: a registered mesh pass (`EMeshPass::AVBOITExtinction`) with a slim
  VS/PS pair (`AVBOITExtinctionPass.usf`) modeled on the FrontLayerTranslucency GBuffer pass.
  The splat must derive the same transmittance the base pass writes, or the volume attenuates
  something the shading never agreed to - thin translucent shares `ThinTranslucentTransmittance.ush`
  with the base pass for exactly that reason.
- **Nanite splats** (`r.AVBOIT.NaniteSWExtinction`):
  - 0: `Nanite::RenderTranslucencyExtinction` replays the main cull's translucency raster bins at
    the reduced viewport with the same slim PS compiled against `FNaniteTranslucencyFactory`
    (vertex-shader cluster path).
  - 2 (default, hybrid): a dedicated cull at froxel-grid resolution
    (`RenderTranslucencyExtinctionSW`). Small clusters splat in the software rasterizer
    (`EXTINCTION_SPLAT` permutation); large ones are hardware-replayed from that cull's own bins.
    The replay rebinds the factory's raster metadata (`ExtinctionPass.NaniteTranslucency`) from
    the cull it replays - the main cull's group metadata does not match the grid cull's bins.
  - 1: the same cull with the size heuristic dropped, so every cluster splats in software except
    those needing near/far plane clipping, which stay on the hardware replay like the standard
    raster (the software rasterizer cannot clip).
- **Sampling/accumulation**: Nanite translucency renders through the standard translucent
  base pass PS with `FNaniteTranslucencyFactory`, and the LUT lives in
  `FTranslucentBasePassUniformParameters` - so a single `TBasePassPS` permutation
  (`FSupportAVBOITDim`) covers both.

### Per-path opt-in and mixed buckets

`r.AVBOIT.Nanite` / `r.AVBOIT.NonNanite` gate each path independently, so a single bucket can
contain one AVBOIT path and one conventional (No-OIT) path. The two paths share the bucket
but bind their own targets: the enabled path accumulates into the MRTs, the disabled path
blends into the shared color target with its normal translucent blend (`GetTranslucentBlendState`,
so it is bit-identical to No-OIT - premultiplied color, transmittance in alpha). Because the
color target clears to `(0,0,0,1)` (alpha = transmittance = 1 where nothing drew), the disabled
path's transmittance lives correctly in RT0.a.

The resolve would otherwise overwrite that conventional content, so when both a disabled and an
enabled path are present in the bucket the target is snapshotted before the resolve and passed
in as `BackgroundColor`. The resolve composites the AVBOIT layer over it (AVBOIT in front):
`RT0.rgb = ResolvedColor + Background.rgb * T_avboit`, and the combined attenuation
`T_conv * T_avboit` is carried so the conventional layer still darkens the background
(`RT0.a = Background.a` with `T_avboit` in the modulate texture; folded into RT0.a in the
monochrome composite-back path). With no disabled path present, `BackgroundColor` is the
`(0,0,0,1)` system dummy and the composite degenerates exactly to the plain resolve, keeping the
pure-AVBOIT path unchanged.

## Resources (per view, transient RDG)

| Resource | Format | Size (example: 1080p, PixelSize 8) |
|---|---|---|
| Scalar extinction | `Texture3D<uint>` 8|8|8|8 | 240 x 135 x Slices/4 |
| RGB extinction | `Texture3D<uint>` 10|10|10 | 240 x 135 x Slices (only when RGB events exist) |
| Overflow slice | `Texture2DArray<uint>` x4 | scalar + R + G + B |
| Transmittance LUT | `Texture3D` RGBA8 | 240 x 135 x Slices |
| Depth warp LUT | `Buffer<uint>` (phys index, occupied bit, shift bits) | VirtualSlices entries |
| Physical -> virtual LUT | `Buffer<uint>` | PhysicalSlices entries |
| Occupancy stats | `Buffer<uint>` x4 | occupied / used / iterations / effective virtual count |
| Zero-trans slice | `Texture2D<uint>` -> quad depth | 240 x 135 |
| Accumulation MRTs | 3x `R11G11B10` full res | per non-empty translucency bucket |

## CVars

| CVar | Default | Meaning |
|---|---|---|
| `r.OIT.Method` | 1 | OIT technique: 0 = none, 1 = AVBOIT, 2 = MLAB sorted pixels (recreates render state on change) |
| `r.AVBOIT.Support` | 1 | Compiles the AVBOIT shader permutations, enabled by default (read-only) |
| `r.AVBOIT.Nanite` | 1 | Apply AVBOIT to Nanite translucency; 0 = conventional blending for Nanite |
| `r.AVBOIT.NonNanite` | 0 | Apply AVBOIT to non-Nanite translucency; 1 = opt in (both paths off = standard translucency) |
| - | - | Each method falls back to standard sorted translucency when its project/platform support is missing. |
| `r.AVBOIT.PixelSize` | 8 | Froxel XY footprint in pixels |
| `r.AVBOIT.PhysicalSlices` | 128 | Physical froxel slice count (multiple of 4) |
| `r.AVBOIT.VirtualSlices` | 2048 | Max virtual slices for the adaptive warp |
| `r.AVBOIT.Adaptive` | 1 | 0 = plain VBOIT log curve, 1 = adaptive depth warp |
| `r.AVBOIT.RGB` | 1 | Chromatic (colored) transmittance volume |
| `r.AVBOIT.ChromaSkew` | 0 | Memory-constrained colored transmittance (Drobot 2025 p.132): drop the RGB volume, recover hue at resolve from accumulated RGB extinction. Overrides `r.AVBOIT.RGB` |
| `r.AVBOIT.MaxDistance` | 20000 | Far plane clamp for the depth curve (cm) |
| `r.AVBOIT.DepthDistributionScale` | 32 | Log curve linearization factor |
| `r.AVBOIT.SampleBias` | 0.0 | Slice bias at LUT sample. The LUT excludes the sampled slice, so 0 is self-occlusion free; negative values skip real occluders |
| `r.AVBOIT.SamplePointZ` | 0 | LUT depth filtering: 0 = linear (keeps occluders sharing the slice), 1 = point (no own-slice contribution, steps at slice boundaries) |
| `r.AVBOIT.EarlyOut` | 1 | Zero-transmittance tile-quad depth population |
| `r.AVBOIT.AsyncCompute` | 1 | Volume clears + integration on the async queue (overlaps deferred lighting) |
| `r.AVBOIT.WaveMergeSplat` | 1 | Wave-merge same-word splat contributions before the atomic (SM6 wave ops) |
| `r.AVBOIT.GPUOccupancy` | 1 | Occupancy + warp LUT built on GPU from per-instance GPUScene bounds; 0 = CPU primitive bounds (A/B) |
| `r.AVBOIT.NaniteSWExtinction` | 2 | Nanite extinction splat: 0 = main-pass bin replay, 1 = grid-resolution cull, software except clipping clusters, 2 = hybrid (see above). `.ShowStats` prints the cull's SW/HW cluster counts |
| `r.AVBOIT.SplatCoverage` | 1 | Coverage-weighted splat on/off; only exists when `AVBOIT_SPLAT_COVERAGE` is compiled in |
| `r.AVBOIT.EarlyOutThreshold` | 0.004 | Transmittance considered "zero" |
| `r.AVBOIT.HighPrecisionLUT` | 0 | FP16 transmittance LUT instead of RGBA8 (banding comparisons) |
| `r.AVBOIT.Visualize` | 0 | Debug overlays (see below). `.Slice` selects the viewed slice; `.ProbeX` / `.ProbeY` pin the curve/readout pixel (-1 = follow the mouse) |
| `r.AVBOIT.DebugWeightOutput` | 0 | Accumulation term output, as the mean over the layers at each pixel: 1 weight, 2 EventAdd, 3 EventMul, 4 slice heat |
| `r.AVBOIT.DumpGather` | command | Logs (`LogAVBOIT`) every translucent primitive the occupancy gather considers in the next frame, with its depth range or skip reason |

## Debug visualization (`r.AVBOIT.Visualize`)

1. Overview HUD: grid dims, virtual/physical slice counts, warp compression, memory,
   occupancy bar, per-frame stats (ShaderPrint).
2. Extinction slice viewer (interactive slice slider, scalar + RGB).
3. Transmittance LUT slice viewer (interactive slice slider).
4. Zero-transmittance depth heatmap + early-out tile overlay.
5. Transmittance curve at the probe pixel: T(z) graph along its froxel column with
   virtual/physical slice markers, plus the numeric resolve inputs (AccumColor / AccumNorm /
   AccumExt / T / Scale / Resolved) - the paper's inspection harness. Follows the mouse unless
   `.ProbeX` / `.ProbeY` pin it; the header prints the sampled pixel either way.
6. Depth-warp LUT: virtual->physical mapping curve and occupied ranges.
7. Base pass weight probe: the LUT sampled at scene depth, full resolution.
8. Accumulation targets side by side (color | normalization | transmittance).
9. Resolve recomputed from the accumulation targets, bypassing the composite blend - isolates
   accumulate/resolve errors from composite errors.
10. Extinction raster mode: software splat vs hardware replay per froxel column.

All overlays composite onto scene color after translucency (before post processing, so they
tonemap like the frame); they are unavailable in Test/Shipping. Translucency rendered to a
separate target (after DOF, downsampled) is composited later in post processing, so while a
per-pixel overlay (2-4, 7-10) is active the AVBOIT resolve outputs nothing (color 0, T = 1) and
cannot cover it. The HUD and graphs (1, 5, 6) draw through ShaderPrint and are unaffected.

`AccumNorm` should equal `1 - T` per channel: the weighted sum telescopes,
`sum_i (1 - a_i) * W_i = sum_i (P_{i-1} - P_i) = 1 - T`, whenever the sampled weights match
the true prefix products. `Scale` therefore reads ~1 on a healthy frame, and `Norm > 1 - T`
means the froxel weights are under-attenuating.

## Content constraints

Translucent materials rendered under AVBOIT must output **their own luminance
only** (surface lighting, specular, emissive). Materials that sample scene
color (refraction-style glass, SceneColor-node transmission) self-composite
the background into their color output; the resolve then adds `Background * T`
again, double counting the background and visually washing out the surface
term. This is inherent to every transmittance-integral OIT (MBOIT/WBOIT/AVBOIT)
and is the reason the paper treats refraction/distortion as a separate
accumulation pass weighted by the transmittance integral (see future work).
Symptom to look for: surfaces degenerate to flat tint filters with no visible
specular. Diagnose with `r.AVBOIT.DebugWeightOutput 2` - if the background is
visible inside the lit color term, the material self-composites.

## Known approximations / future work

- Events overlapping inside one slice degenerate to weighted blending with linear-splat
  weights, and their depth order within the slice is lost (paper fail case; mitigated by the
  adaptive warp maximizing slice density). The linear z filter gives such occluders partial
  credit at the cost of picking up at most `frac*(1-frac)` of the sampling surface's own splat
  (0.25 at worst, and it only darkens); `r.AVBOIT.SamplePointZ 1` drops both in exchange for a
  weight that steps at slice boundaries. Dividing the surface's own share back out would need
  the exact value the splat deposited, which the base pass cannot reconstruct: the splat sees
  no fog and collapses to luminance when the RGB volume is off.
- Occupancy is derived from bounds (instances on the GPU path, primitives on the CPU path)
  rather than a conservative rasterization of the actual geometry, so a large diagonal
  instance still marks its whole depth range. A camera inside large translucent bounds
  (enclosing walls, volumes) saturates occupancy and leaves the plain 128-slice log curve with
  no adaptive gain; marking from visible Nanite cluster bounds would restore it.
- Translucency beyond `r.AVBOIT.MaxDistance` (or drawn outside its bounds) clamps into the last
  slice group, which therefore gets no early-out.
- Weights are sampled at froxel resolution (`r.AVBOIT.PixelSize`), so colour mixing at
  silhouettes between overlapping layers steps at froxel size. `AVBOIT_SPLAT_COVERAGE` only
  softens it (dense layers stay near-binary since T^coverage changes mostly at low coverage);
  smaller pixel sizes or an exact full-resolution front layer are the real fixes.
- The paper's per-word carry-over guard bits (10-bit fields for 8-bit values) are used for
  the RGB volume; the scalar volume accepts rare inter-word carry (saturation makes it
  benign past the overflow slice).
