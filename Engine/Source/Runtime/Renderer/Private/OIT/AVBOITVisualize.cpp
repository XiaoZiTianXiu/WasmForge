// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
	On-screen debug visualization for AVBOIT.

	r.AVBOIT.Visualize modes:

	  1 = Stats HUD (grid config, adaptive warp stats, GPU memory breakdown, legend)
	  2 = Extinction slice viewer (r.AVBOIT.Visualize.Slice, scalar + RGB)
	  3 = Transmittance LUT slice viewer (r.AVBOIT.Visualize.Slice)
	  4 = Zero-transmittance depth heatmap (early-out coverage)
	  5 = Transmittance curve T(z) of the froxel column under the cursor (or r.AVBOIT.Visualize.Probe[XY])
	  6 = Depth-warp LUT (virtual -> physical mapping and occupied ranges)
	  7 = Base pass weight probe: W(Z) sampled at scene depth, full screen
	  8 = Accumulation targets side by side: color | normalization | transmittance
	  9 = Resolve recomputed from the accumulation targets, bypassing the composite blend
	 10 = Extinction raster mode (software splat vs hardware replay per froxel column)

	The overlay composites onto scene color right after translucency; all text and line drawing 
	goes through ShaderPrint and therefore renders crisply at the end of the frame.
*/

#include "AVBOIT.h"
#include "PixelShaderUtils.h"
#include "RenderGraphUtils.h"
#include "SceneRendering.h"
#include "SceneTextures.h"
#include "ScenePrivate.h"
#include "ShaderPrintParameters.h"
#include "SystemTextures.h"

static TAutoConsoleVariable<int32> CVarAVBOITVisualize(
	TEXT("r.AVBOIT.Visualize"),
	0,
	TEXT("AVBOIT debug overlays:\n")
	TEXT(" 0: off\n")
	TEXT(" 1: stats HUD (grid, adaptive warp, GPU memory breakdown)\n")
	TEXT(" 2: extinction slice viewer (r.AVBOIT.Visualize.Slice)\n")
	TEXT(" 3: transmittance LUT slice viewer (r.AVBOIT.Visualize.Slice)\n")
	TEXT(" 4: zero-transmittance depth heatmap\n")
	TEXT(" 5: transmittance curve at mouse cursor\n")
	TEXT(" 6: depth-warp LUT (virtual -> physical)\n")
	TEXT(" 7: base pass weight probe (LUT sampled at scene depth, full res)\n")
	TEXT(" 8: accumulation targets (color | norm | transmittance)\n")
	TEXT(" 9: resolve probe (recomputed, bypasses blend)\n")
	TEXT(" 10: extinction raster mode (green = software splat, red = hardware replay, yellow = both)"),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarAVBOITVisualizeSlice(
	TEXT("r.AVBOIT.Visualize.Slice"),
	-1,
	TEXT("Physical slice shown by the slice viewer modes. -1 sweeps all slices over time."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarAVBOITVisualizeProbeX(
	TEXT("r.AVBOIT.Visualize.ProbeX"),
	-1,
	TEXT("Pixel the transmittance curve / resolve readout samples. -1 follows the mouse. Pins a specific pixel\n")
	TEXT("for a reproducible capture."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarAVBOITVisualizeProbeY(
	TEXT("r.AVBOIT.Visualize.ProbeY"),
	-1,
	TEXT("See r.AVBOIT.Visualize.ProbeX. Both must be >= 0 for the override to apply."),
	ECVF_RenderThreadSafe
);

class FAVBOITVisualizePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FAVBOITVisualizePS);
	SHADER_USE_PARAMETER_STRUCT(FAVBOITVisualizePS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_INCLUDE(ShaderPrint::FShaderParameters, ShaderPrintParameters)
		SHADER_PARAMETER(FIntVector4, GridSize)
		SHADER_PARAMETER(FVector4f, DepthCurve)
		SHADER_PARAMETER(uint32, AVBOITFlagsValue)
		SHADER_PARAMETER(float, SampleBias)
		SHADER_PARAMETER(FVector4f, SVPositionToGridUV)
		SHADER_PARAMETER(FIntVector4, VisualizeParams)		// X = Mode, Y = Slice, Z = Frame Number, W = Pixel Size
		SHADER_PARAMETER(FIntVector4, StatsParams)			// X = Occupied Virtual, Y = Used Physical, Z = Adaptive Iterations, W = RGB volume active
		SHADER_PARAMETER(FUintVector4, VolumeMemoryBytes)	// X = scalar extinction, Y = RGB extinction, Z = transmittance LUT, W = auxiliary (overflow/zero-slice/warp buffers)
		SHADER_PARAMETER(uint32, AccumMemoryBytes)			// one screen-sized accumulation MRT; the resolve uses three
		SHADER_PARAMETER(FVector2f, DepthRange)				// near / far of the froxel curve
		SHADER_PARAMETER(FIntPoint, ViewRectMin)
		SHADER_PARAMETER(FIntPoint, ProbePixel)				// probe in scene texture space, for the grid / texture loads
		SHADER_PARAMETER(FIntPoint, ProbePixelUnscaled)		// same probe in window space, for the ShaderPrint crosshair
		SHADER_PARAMETER(uint32, ProbePinned)				// Probe[XY] set, rather than following the mouse
		SHADER_PARAMETER_RDG_TEXTURE(Texture3D<uint>, ScalarExtinction)
		SHADER_PARAMETER_RDG_TEXTURE(Texture3D<uint>, RGBExtinction)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray<uint>, OverflowSlice)
		SHADER_PARAMETER_RDG_TEXTURE(Texture3D, TransmittanceLUT)
		SHADER_PARAMETER_SAMPLER(SamplerState, TransmittanceSampler)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, ZeroTransmittanceSlice)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneDepthTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, DebugAccumColor)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, DebugAccumNorm)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, DebugAccumExtinction)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, DepthWarpLUT)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, PhysicalToVirtual)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, OccupancyStats)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, RasterModeMarker)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return AVBOIT::IsSupportedForProject(Parameters.Platform) && ShaderPrint::IsSupported(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		ShaderPrint::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	}
};

IMPLEMENT_GLOBAL_SHADER(FAVBOITVisualizePS, "/Engine/Private/AVBOIT/AVBOITVisualize.usf", "VisualizePS", SF_Pixel);

namespace AVBOIT
{

bool IsRasterModeVisualizeActive()
{
	return CVarAVBOITVisualize.GetValueOnRenderThread() == AVBOIT_VIS_RASTERMODE;
}

bool IsPixelOverlayVisualizeActive()
{
	// The stats HUD and the curve / warp graphs go through ShaderPrint, which draws on the final output.
	switch (CVarAVBOITVisualize.GetValueOnRenderThread())
	{
	case AVBOIT_VIS_EXTINCTION:
	case AVBOIT_VIS_LUT:
	case AVBOIT_VIS_ZERODEPTH:
	case AVBOIT_VIS_WEIGHT:
	case AVBOIT_VIS_ACCUM:
	case AVBOIT_VIS_RESOLVE:
	case AVBOIT_VIS_RASTERMODE:
		return true;
	default:
		return false;
	}
}

void AddVisualizationPasses(FRDGBuilder& GraphBuilder, const FViewInfo& View, const FMinimalSceneTextures& SceneTextures, FRDGTextureRef SceneColorTexture)
{
	const int32 Mode = CVarAVBOITVisualize.GetValueOnRenderThread();
	if (Mode <= 0 || !View.AVBOIT.IsValid() || !View.ShouldRenderView())
	{
		return;
	}

	RDG_EVENT_SCOPE(GraphBuilder, "AVBOIT::Visualize");

	ShaderPrint::SetEnabled(true);
	ShaderPrint::RequestSpaceForCharacters(2048);
	ShaderPrint::RequestSpaceForLines(2048);
	ShaderPrint::RequestSpaceForTriangles(2048);

	if (!ShaderPrint::IsEnabled(View.ShaderPrintData))
	{
		return;
	}

	const FAVBOITViewResources& Resources = View.AVBOIT;
	const FRDGSystemTextures& SystemTextures = FRDGSystemTextures::Get(GraphBuilder);

	FAVBOITVisualizePS::FParameters* PassParameters = GraphBuilder.AllocParameters<FAVBOITVisualizePS::FParameters>();
	PassParameters->View = View.ViewUniformBuffer;
	ShaderPrint::SetParameters(GraphBuilder, View.ShaderPrintData, PassParameters->ShaderPrintParameters);
	PassParameters->GridSize = FIntVector4(Resources.GridSizeXY.X, Resources.GridSizeXY.Y, Resources.PhysicalSliceCount, Resources.VirtualSliceCount);
	PassParameters->DepthCurve = Resources.DepthCurve;
	PassParameters->AVBOITFlagsValue = uint32(Resources.Flags);
	PassParameters->SampleBias = Resources.SampleBias;
	PassParameters->SVPositionToGridUV = Resources.SVPositionToGridUV;
	PassParameters->TransmittanceLUT = Resources.TransmittanceLUT;
	PassParameters->TransmittanceSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	PassParameters->SceneDepthTexture = SceneTextures.Depth.Resolve;
	PassParameters->DebugAccumColor = Resources.DebugAccumColor ? Resources.DebugAccumColor : SystemTextures.Black;
	PassParameters->DebugAccumNorm = Resources.DebugAccumNorm ? Resources.DebugAccumNorm : SystemTextures.Black;
	PassParameters->DebugAccumExtinction = Resources.DebugAccumExtinction ? Resources.DebugAccumExtinction : SystemTextures.Black;
	PassParameters->DepthWarpLUT = GraphBuilder.CreateSRV(Resources.DepthWarpLUT, PF_R32_UINT);
	PassParameters->OccupancyStats = GraphBuilder.CreateSRV(Resources.OccupancyStats, PF_R32_UINT);
	PassParameters->VisualizeParams = FIntVector4(
		Mode,
		CVarAVBOITVisualizeSlice.GetValueOnRenderThread(),
		int32(View.Family->FrameNumber & 0xFFFF),
		Resources.PixelSize);
	PassParameters->StatsParams = FIntVector4(
		Resources.OccupiedVirtualSlices,
		Resources.UsedPhysicalSlices,
		Resources.AdaptiveIterations,
		Resources.RGBExtinction != nullptr ? 1 : 0);

	// GPU memory breakdown for the stats HUD, read straight from the live resource
	// descriptors so it always reflects the settings currently in force (RGB volume,
	// high-precision LUT, adaptive virtual-slice count, pixel size, chroma skew, ...).
	auto TextureBytes = [](FRDGTextureRef Texture) -> uint64 { return Texture ? Texture->Desc.CalcMemorySizeEstimate() : 0; };
	auto BufferBytes = [](FRDGBufferRef Buffer) -> uint64 { return Buffer ? uint64(Buffer->Desc.GetSize()) : 0; };
	const uint64 AuxiliaryBytes =
		TextureBytes(Resources.OverflowSlice) +
		TextureBytes(Resources.ZeroTransmittanceSlice) +
		BufferBytes(Resources.DepthWarpLUT) +
		BufferBytes(Resources.PhysicalToVirtual) +
		BufferBytes(Resources.OccupancyStats);

	PassParameters->VolumeMemoryBytes = FUintVector4(
		uint32(TextureBytes(Resources.ScalarExtinction)),
		uint32(TextureBytes(Resources.RGBExtinction)),
		uint32(TextureBytes(Resources.TransmittanceLUT)),
		uint32(AuxiliaryBytes));

	// The accumulation MRTs are transient (per translucency bucket); the retained debug
	// copy mirrors their footprint. Zero until the first bucket resolves this frame.
	PassParameters->AccumMemoryBytes = uint32(TextureBytes(Resources.DebugAccumColor));
	PassParameters->DepthRange = FVector2f(Resources.NearPlane, Resources.FarPlane);
	PassParameters->ViewRectMin = View.ViewRect.Min;

	// The probe is authored and drawn in unscaled (window) pixels, but the froxel grid and the accumulation
	// textures are indexed in scene texture space at the current screen percentage. Carry both so the crosshair
	// and the numbers it labels come from the same place.
	const int32 ProbeX = CVarAVBOITVisualizeProbeX.GetValueOnRenderThread();
	const int32 ProbeY = CVarAVBOITVisualizeProbeY.GetValueOnRenderThread();
	const FIntPoint ProbeUnscaled = (ProbeX >= 0 && ProbeY >= 0) ? FIntPoint(ProbeX, ProbeY) : View.CursorPos;
	const FIntPoint UnscaledSize(FMath::Max(View.UnscaledViewRect.Width(), 1), FMath::Max(View.UnscaledViewRect.Height(), 1));
	const FIntPoint ProbeInViewport = ProbeUnscaled - View.UnscaledViewRect.Min;

	PassParameters->ProbePinned = (ProbeX >= 0 && ProbeY >= 0) ? 1u : 0u;
	PassParameters->ProbePixelUnscaled = ProbeUnscaled;
	PassParameters->ProbePixel = (ProbeUnscaled.X >= 0 && ProbeUnscaled.Y >= 0)
		? View.ViewRect.Min + FIntPoint(
			(ProbeInViewport.X * View.ViewRect.Width()) / UnscaledSize.X,
			(ProbeInViewport.Y * View.ViewRect.Height()) / UnscaledSize.Y)
		: FIntPoint(-1, -1);
	PassParameters->ScalarExtinction = Resources.ScalarExtinction;
	PassParameters->RGBExtinction = Resources.RGBExtinction ? Resources.RGBExtinction : SystemTextures.VolumetricBlackUint;
	PassParameters->OverflowSlice = Resources.OverflowSlice;
	PassParameters->ZeroTransmittanceSlice = Resources.ZeroTransmittanceSlice;
	PassParameters->PhysicalToVirtual = GraphBuilder.CreateSRV(Resources.PhysicalToVirtual, PF_R32_UINT);
	PassParameters->RasterModeMarker = Resources.RasterModeMarker ? Resources.RasterModeMarker : GSystemTextures.GetZeroUIntDummy(GraphBuilder);
	PassParameters->RenderTargets[0] = FRenderTargetBinding(SceneColorTexture, ERenderTargetLoadAction::ELoad);

	TShaderMapRef<FAVBOITVisualizePS> PixelShader(View.ShaderMap);

	// Premultiplied overlay: Target = Overlay.rgb + Target * Overlay.a
	FRHIBlendState* OverlayBlend = TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_SourceAlpha, BO_Add, BF_Zero, BF_One>::GetRHI();

	FPixelShaderUtils::AddFullscreenPass<FAVBOITVisualizePS>(
		GraphBuilder,
		View.ShaderMap,
		RDG_EVENT_NAME("AVBOIT::Visualize(Mode %d)", Mode),
		PixelShader,
		PassParameters,
		View.ViewRect,
		OverlayBlend);
}

} // namespace AVBOIT
