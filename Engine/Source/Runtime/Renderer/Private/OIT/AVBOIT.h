// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AVBOITDefinitions.h"
#include "RenderGraphResources.h"
#include "RenderGraphFwd.h"
#include "ShaderParameterMacros.h"
#include "TranslucentPassResource.h"

class FRHIBlendState;
class FScene;
class FSceneRenderer;
class FViewInfo;
class FRDGBuilder;
struct FMinimalSceneTextures;
enum EShaderPlatform : uint16;

namespace Nanite
{
	struct FRasterResults;
}

// Parameters needed to sample the AVBOIT transmittance integral LUT during translucent shading. Embedded in 
// FTranslucentBasePassUniformParameters (so both the regular translucent base pass and Nanite translucency see it)
// and in the extinction splat pass uniform buffer.
BEGIN_SHADER_PARAMETER_STRUCT(FAVBOITParameters, )
	SHADER_PARAMETER(FIntVector4, GridSize)				// XY = Froxel Grid, Z = Physical Slices, W = Virtual Slices
	SHADER_PARAMETER(FVector4f, DepthCurve)				// XYZ = (B, O, S) of slice = log2(Z*B + O) * S, W = Far Plane
	SHADER_PARAMETER(FVector4f, SVPositionToGridUV)		// XY = Scale, ZW = Bias
	SHADER_PARAMETER(float, SampleBias)					// Physical Slices
	SHADER_PARAMETER(uint32, Flags)						// EAVBOITFlags
	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, DepthWarpLUT)
	SHADER_PARAMETER_RDG_TEXTURE(Texture3D, TransmittanceLUT)
	SHADER_PARAMETER_SAMPLER(SamplerState, TransmittanceSampler)
END_SHADER_PARAMETER_STRUCT()

enum class EAVBOITFlags : uint32
{
	None		= 0,
	Enabled		= AVBOIT_FLAG_ENABLED,
	Adaptive	= AVBOIT_FLAG_ADAPTIVE,
	RGB			= AVBOIT_FLAG_RGB,
	DebugWeight	= AVBOIT_FLAG_DEBUG_WEIGHT,
	DebugAdd	= AVBOIT_FLAG_DEBUG_ADD,
	DebugMul	= AVBOIT_FLAG_DEBUG_MUL,
	DebugSlice	= AVBOIT_FLAG_DEBUG_SLICE,
	WaveMerge	= AVBOIT_FLAG_WAVE_MERGE,
	ChromaSkew	= AVBOIT_FLAG_CHROMA_SKEW,
	SamplePointZ	= AVBOIT_FLAG_SAMPLE_POINT_Z,
#if AVBOIT_SPLAT_COVERAGE
	SplatCoverage	= AVBOIT_FLAG_SPLAT_COVERAGE,
#endif
};
ENUM_CLASS_FLAGS(EAVBOITFlags);

// Per-view AVBOIT frame resources. Built once per view before translucency and stored on FViewInfo.
struct FAVBOITViewResources
{
	bool IsValid() const { return TransmittanceLUT != nullptr; }
	bool HasAccumulationTargets() const { return AccumColor != nullptr; }

	// Grid configuration (CPU mirror of FAVBOITParameters).
	FIntPoint GridSizeXY = FIntPoint::ZeroValue;
	int32 PhysicalSliceCount = 0;
	int32 VirtualSliceCount = 0;
	int32 PixelSize = 8;
	FVector4f DepthCurve = FVector4f(0, 0, 0, 0);
	FVector4f SVPositionToGridUV = FVector4f(0, 0, 0, 0);
	EAVBOITFlags Flags = EAVBOITFlags::None;
	float SampleBias = 0.0f;

	// Debug statistics for the visualization HUD.
	int32 OccupiedVirtualSlices = 0;
	int32 UsedPhysicalSlices = 0;
	int32 AdaptiveIterations = 0;
	float NearPlane = 0.0f;
	float FarPlane = 0.0f;

	// Froxel volumes and derived data (frame lifetime, RDG owned).
	FRDGTextureRef ScalarExtinction = nullptr;		// Texture3D<uint>, Z = PhysicalSliceCount / 4 (8|8|8|8)
	FRDGTextureRef RGBExtinction = nullptr;			// Texture3D<uint>, Z = PhysicalSliceCount (10|10|10)
	FRDGTextureRef OverflowSlice = nullptr;			// Texture2DArray<uint>: [0] scalar, [1..3] RGB
	FRDGTextureRef TransmittanceLUT = nullptr;		// Texture3D, RGB = per-channel transmittance integral
	FRDGTextureRef ZeroTransmittanceSlice = nullptr;// Texture2D<uint>, physical slice where T reached ~0
	FRDGBufferRef DepthWarpLUT = nullptr;			// Buffer<uint>, VirtualSliceCount entries
	FRDGBufferRef PhysicalToVirtual = nullptr;		// Buffer<uint>, PhysicalSliceCount entries
	FRDGBufferRef OccupancyStats = nullptr;			// Buffer<uint> x4: occupied, used physical, iterations, effective virtual count (GPU-written or CPU-uploaded; HUD reads this)

	// Per-froxel-column software/hardware extinction splat marker (debug only, allocated when
	// r.AVBOIT.Visualize selects the raster-mode overlay). Bit 0 = software splat touched the
	// column, bit 1 = hardware replay touched it. Null when the overlay is inactive.
	FRDGTextureRef RasterModeMarker = nullptr;		// Texture2D<uint>, grid resolution

	// Weighted accumulation targets for the current translucency bucket
	// (created by BeginAccumulation, consumed by AddResolvePass).
	FRDGTextureRef AccumColor = nullptr;			// MRT0: sum(Ci * wi), premultiplied
	FRDGTextureRef AccumNorm = nullptr;				// MRT1: sum(ai * wi)
	FRDGTextureRef AccumExtinction = nullptr;		// MRT2: sum(-log(1 - ai)), per channel

	// Kept across the resolve (which consumes the fields above) so the
	// visualizer can inspect the last bucket's accumulation.
	FRDGTextureRef DebugAccumColor = nullptr;
	FRDGTextureRef DebugAccumNorm = nullptr;
	FRDGTextureRef DebugAccumExtinction = nullptr;
};

namespace AVBOIT
{
	// Whether AVBOIT base pass shader permutations compile for this platform (r.AVBOIT.Support, read-only).
	bool IsSupportedForProject(EShaderPlatform Platform);

	// r.AVBOIT.CompositeBackChromatic. When the main translucency pass composites straight back into
	// scene color, this selects the per-channel (true) vs folded-monochrome (false) transmittance path.
	bool ShouldCompositeBackChromatic();

	// r.AVBOIT.ChromaSkew. Memory-constrained mode (Drobot 2025, p.132): drop the RGB froxel volume and
	// recover colored transmittance at resolve from the per-pixel accumulated RGB extinction (luma-
	// normalized chromaticity skew, monochrome background). Mutually exclusive with the RGB volume.
	bool IsChromaSkewEnabled();

	// Runtime global toggle (r.AVBOIT) plus per-view validity.
	bool IsEnabled(const FViewInfo& View);
	bool IsEnabledForView(const FSceneViewFamily& ViewFamily, EShaderPlatform Platform);

	// Per-path opt-in (r.AVBOIT.Nanite / r.AVBOIT.NonNanite): either path can accumulate while the other renders conventionally.
	bool IsNaniteTranslucencyEnabled();
	bool IsNonNaniteTranslucencyEnabled();

	// Buckets AVBOIT takes over. Modulate and holdout buckets keep their stock behavior.
	bool ShouldApplyToTranslucencyPass(ETranslucencyPass::Type TranslucencyPass);

	// Additive weighted accumulation over the three MRTs (color / norm / extinction),
	// replacing per-material translucent blending when AVBOIT is active.
	FRHIBlendState* GetAccumulationBlendState();

	// Builds the adaptive depth curve + warp LUT from visible translucent primitive
	// bounds and allocates/clears the froxel volumes. No-op if disabled or if nothing
	// visible will splat, so the raster results gate the Nanite side exactly as the splat does.
	void InitViewResources(FRDGBuilder& GraphBuilder, const FScene* Scene, FViewInfo& View, const Nanite::FRasterResults* NaniteRasterResults);

	// Low resolution extinction splat (non-Nanite mesh pass + Nanite bin replay)
	// and transmittance integration. Runs before deferred lighting: the volume
	// clears and the integration go to async compute (r.AVBOIT.AsyncCompute) and
	// overlap the lighting work between here and the first LUT consumer.
	void RenderExtinctionPrepass(
		FRDGBuilder& GraphBuilder,
		const FSceneRenderer& SceneRenderer,
		FViewInfo& View,
		int32 ViewIndex,
		const TArrayView<Nanite::FRasterResults>& NaniteRasterResults);

	// Zero-transmittance early-out tile quads written into scene depth. Must run
	// right before translucency: lighting, SSR and fog still sample the depth
	// buffer after the extinction prepass, and must not see translucency-opaque
	// tiles.
	void RenderEarlyOutDepth(
		FRDGBuilder& GraphBuilder,
		const FViewInfo& View,
		const FMinimalSceneTextures& SceneTextures);

	// Fills the LUT sampling parameters for the translucent base pass uniform buffer.
	// Falls back to neutral dummies when AVBOIT is inactive for the view.
	void SetParameters(FRDGBuilder& GraphBuilder, const FViewInfo& View, FAVBOITParameters& OutParameters);

	// Creates the cleared per-bucket accumulation MRTs sized to the translucency
	// target. Callers must skip this (and the resolve) for buckets with no mesh
	// draws - empty buckets pay neither the clears nor the resolve.
	void BeginAccumulation(FRDGBuilder& GraphBuilder, FViewInfo& View, FIntPoint Extent);

	// Composites the accumulated bucket onto scene color (dual source blend:
	// Target = Accum * (1 - T) / N + Target * T). Consumes the accumulation targets.
	void AddResolveToSceneColorPass(FRDGBuilder& GraphBuilder, FViewInfo& View, FRDGTextureRef SceneColorTexture);

	// Writes the resolved bucket into a separate color target (RT0) and per-channel transmittance into a modulate
	// target, keeping chromatic attenuation downstream. BackgroundTexture (optional) is a disabled path's
	// pre-resolve snapshot the AVBOIT layer composites over. Consumes the accumulation targets.
	void AddResolveToSeparateTargetPass(
		FRDGBuilder& GraphBuilder,
		FViewInfo& View,
		FRDGTextureRef TargetTexture,
		FRDGTextureRef ModulateTexture,
		ERenderTargetLoadAction ModulateLoadAction,
		FIntRect ScaledViewRect,
		FRDGTextureRef BackgroundTexture = nullptr);

	// Single-target variant for composite-back-to-scene-color when chromatic compose is disabled: RGB = premult
	// color, A = average (monochrome) T, no modulate texture. BackgroundTexture (optional) as above.
	void AddResolveToSeparateTargetMonochromePass(
		FRDGBuilder& GraphBuilder,
		FViewInfo& View,
		FRDGTextureRef TargetTexture,
		FIntRect ScaledViewRect,
		FRDGTextureRef BackgroundTexture = nullptr);

	// Whether r.AVBOIT.Visualize selects the extinction raster-mode overlay. Read at resource-init time
	// to allocate the per-froxel SW/HW splat marker (RasterModeMarker) that the overlay reads later.
	bool IsRasterModeVisualizeActive();

	// Whether r.AVBOIT.Visualize selects a per-pixel overlay. The resolve is then suppressed so separate translucency,
	// composited later in post processing, cannot cover it.
	bool IsPixelOverlayVisualizeActive();

	// r.AVBOIT.Visualize overlays (slice viewers, transmittance curve at cursor,
	// warp LUT, zero-transmittance heatmap, stats HUD).
	void AddVisualizationPasses(
		FRDGBuilder& GraphBuilder,
		const FViewInfo& View,
		const FMinimalSceneTextures& SceneTextures,
		FRDGTextureRef SceneColorTexture
	);
}
