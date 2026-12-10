// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LumenPT.h"
#include "LumenPTInternal.h"
#include "LumenPTWorldCache.h"
#include "LumenPTVisualize.h"
#include "CanvasTypes.h"
#include "DeferredShadingRenderer.h"
#include "BasePassRendering.h"
#include "SceneTextures.h"
#include "ScreenSpaceDenoise.h"
#include "Nanite/NaniteRayTracing.h"
#include "Lumen/LumenSceneData.h"
#include "Lumen/LumenTracingUtils.h"
#include "RenderUtils.h"
#include "Lumen/LumenHardwareRayTracingCommon.h"
#include "ScenePrivate.h"
#include "SceneViewState.h"
#include "PostProcess/PostProcessEyeAdaptation.h"
#include "Quantization.h"

static TAutoConsoleVariable<bool> CVarLumenPTSupported(
	TEXT("r.LumenPT.Supported"),
	false,
	TEXT("Whether LumenPT is supported at all for the project, regardless of platform. This can be used to avoid compiling LumenPT shaders.\n")
	TEXT("LumenPT is an experimental reference mode for direct and indirect lighting.")
	TEXT(""),
	ECVF_ReadOnly | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTAllowed(
	TEXT("r.LumenPT.Allowed"),
	true,
	TEXT("Whether the LumenPT allowed by scalability and device profiles."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTDirectLighting(
	TEXT("r.LumenPT.DirectLighting"),
	true,
	TEXT("Whether LumenPT should handle direct lighting."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTIndirectLighting(
	TEXT("r.LumenPT.IndirectLighting"),
	true,
	TEXT("Whether LumenPT should handle indirect lighting."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTAsyncCompute(
	TEXT("r.LumenPT.AsyncCompute"),
	false,
	TEXT("Whether to run LumenPT passes on the async compute pipe."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenPTMaxBounces(
	TEXT("r.LumenPT.MaxBounces"),
	2,
	TEXT("Max number of bounces before path is terminated."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenPTMaxLocalLightCandidateSamples(
	TEXT("r.LumenPT.MaxLocalLightCandidateSamples"),
	16,
	TEXT("Maximum number of local lights from the light grid cell evaluated per sample when selecting a light to sample. Higher values increase quality, but reduce performance."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTMaxTraceDistance(
	TEXT("r.LumenPT.MaxTraceDistance"),
	1e5f,
	TEXT("Max distance of world space traces."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTMaxRayIntensity(
	TEXT("r.LumenPT.MaxRayIntensity"),
	40.0f,
	TEXT("Clamps the maximum ray lighting intensity (PreExposure relative). Lower values reduce fireflies, but remove interesting bright features."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTHeightFog(
	TEXT("r.LumenPT.HeightFog"),
	true,
	TEXT("Whether to apply height fog."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTGBufferRayBias(
	TEXT("r.LumenPT.GBufferRayBias"),
	0.5f,
	TEXT("Constant bias for rays traced from the GBuffer (rasterized geometry). Increasing it reduces self-shadowing artifacts but can increase leaking."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTGBufferRayNormalBias(
	TEXT("r.LumenPT.GBufferRayNormalBias"),
	0.25f,
	TEXT("Normal bias for rays traced from the GBuffer (rasterized geometry). Increasing it reduces self-shadowing artifacts but can increase leaking."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTRayHitRayBias(
	TEXT("r.LumenPT.RayHitRayBias"),
	0.1f,
	TEXT("Constant bias for rays traced from the RT geometry hit. Increasing it reduces self-shadowing artifacts but can increase leaking."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTRayHitRayNormalBias(
	TEXT("r.LumenPT.RayHitRayNormalBias"),
	0.05f,
	TEXT("Normal bias for rays traced from the RT geometry hit. Increasing it reduces self-shadowing artifacts but can increase leaking."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTScreenTraces(
	TEXT("r.LumenPT.ScreenTraces"),
	true,
	TEXT("Whether to trace screen space to fix mismatches between GBuffer and RT scene representation."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTScreenTracesPullbackBias(
	TEXT("r.LumenPT.ScreenTraces.PullbackBias"),
	10.0f,
	TEXT("How far to pull back before continuing a ray using hardware ray tracing. This helps with mismatches between raster and RT representation where screen trace moved ray into the RT representation."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTScreenTracesPullbackTMin(
	TEXT("r.LumenPT.ScreenTraces.PullbackTMin"),
	1.0f,
	TEXT("Distance from the ray origin which the pullback is never allowed to re-enter. This avoids self-intersection artifacts when pullback bias pushes a short ray back into the surface."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTScreenTracesMaxDistance(
	TEXT("r.LumenPT.ScreenTraces.MaxDistance"),
	100.0f,
	TEXT("Max distance in world space for screen space tracing."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTScreenTraceRelativeDepthThreshold(
	TEXT("r.LumenPT.ScreenTraces.RelativeDepthThickness"),
	0.005f,
	TEXT("Determines depth thickness of objects hit by screen tracing, as a relative depth threshold."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenPTScreenTracesMaxIterations(
	TEXT("r.LumenPT.ScreenTraces.MaxIterations"),
	50,
	TEXT("Max iterations for screen tracing."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenPTLightingDataFormat(
	TEXT("r.LumenPT.LightingDataFormat"),
	0,
	TEXT("Data format for surfaces storing lighting information (e.g. radiance, irradiance).\n")
	TEXT("0 - Float_R11G11B10 (fast default)\n")
	TEXT("1 - Float16_RGBA (slow but higher precision, mostly for testing)\n")
	TEXT("2 - Float32_RGBA (reference for testing)"),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenPTFixedFrameIndex(
	TEXT("r.LumenPT.FixedFrameIndex"),
	-1,
	TEXT("Whether to override View.StateFrameIndex for debugging."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenPTDebug(
	TEXT("r.LumenPT.Debug"),
	0,
	TEXT("Whether to enabled debug mode, which prints various extra debug information from shaders\n")
	TEXT("0 - Disabled\n")
	TEXT("1 - Direct lighting\n")
	TEXT("2 - Indirect lighting opaque\n")
	TEXT("3 - World cache"),
	ECVF_RenderThreadSafe
);

namespace LumenPT
{
	void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment)
	{
		FForwardLightingParameters::ModifyCompilationEnvironment(Platform, OutEnvironment);
		ShaderPrint::ModifyCompilationEnvironment(Platform, OutEnvironment);

		OutEnvironment.SetDefine(TEXT("USE_LIGHT_FUNCTION_ATLAS"), 1);
		OutEnvironment.SetDefine(TEXT("USE_IES_PROFILE"), 1);

		// Enable precomputed error-diffusion texture for FRandomSequence API
		OutEnvironment.SetDefine(TEXT("RANDSEQ_SFC_TEXTURE"), 1);

		// Enable HitObjects
		OutEnvironment.SetDefine(TEXT("RAY_TRACING_USE_SER"), 1);

		// Enable extracting geometry normal from HitObjects without running a CHS
		OutEnvironment.SetDefine(TEXT("LUMEN_HARDWARE_INLINE_RAYTRACING"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_InlineRayTracing);

		OutEnvironment.CompilerFlags.Add(CFLAG_WarningsAsErrors);
	}

	bool ShouldCompileShaders(EShaderPlatform ShaderPlatform)
	{
		// Update LumenPT::WriteWarnings() when changing conditions here
		return CVarLumenPTSupported.GetValueOnAnyThread()
			&& IsFeatureLevelSupported(ShaderPlatform, ERHIFeatureLevel::SM6)
			&& RHISupportsWaveOperations(ShaderPlatform)
			&& RHISupportsRayTracing(ShaderPlatform)
			&& ShouldCompileRayTracingShadersForProject(ShaderPlatform)
			&& FDataDrivenShaderPlatformInfo::GetSupportsShaderExecutionReordering(ShaderPlatform);
	}

	bool IsEnabledInProject(EShaderPlatform ShaderPlatform)
	{
		// Update LumenPT::WriteWarnings() when changing conditions here
		return ShouldCompileShaders(ShaderPlatform)
			&& CVarLumenPTAllowed.GetValueOnRenderThread()
			&& IsRayTracingEnabled()
			&& GRHIGlobals.RayTracing.SupportsShaders
			&& GRHIGlobals.SupportsShaderExecutionReordering;
	}

	bool IsEnabled(const FSceneViewFamily& ViewFamily)
	{
		return IsEnabledInProject(ViewFamily.GetShaderPlatform())
			&& ViewFamily.Views[0]->IsRayTracingAllowedForView();
	}

	bool IsEnabledForDirectLighting(const FSceneViewFamily& ViewFamily)
	{
		return IsEnabled(ViewFamily) && CVarLumenPTDirectLighting.GetValueOnRenderThread();
	}

	bool IsEnabledForIndirectLighting(const FSceneViewFamily& ViewFamily)
	{
		return IsEnabled(ViewFamily) && CVarLumenPTIndirectLighting.GetValueOnRenderThread();
	}

	bool UseAsyncCompute(const FViewFamilyInfo& ViewFamily)
	{
		// LumenPT issues both direct and indirect (world cache) ray dispatches on the async pipe
		return GRHIGlobals.RayTracing.SupportsAsyncRayTraceDispatchIndirect // Indirect implies SupportsAsyncRayTraceDispatch
			&& GSupportsEfficientAsyncCompute
			&& CVarLumenPTAsyncCompute.GetValueOnRenderThread();
	}

	bool IsUsingRayTracingLightingGrid(const FViewInfo& View)
	{
		return IsEnabled(*View.Family);
	}

	uint32 GetStateFrameIndex(FSceneViewState* ViewState)
	{
		uint32 StateFrameIndex = ViewState ? ViewState->GetFrameIndex() : 0;

		if (CVarLumenPTFixedFrameIndex.GetValueOnRenderThread() >= 0)
		{
			StateFrameIndex = CVarLumenPTFixedFrameIndex.GetValueOnRenderThread();
		}

		if (StochasticLighting::IsStateFrameIndexOverridden())
		{
			StateFrameIndex = StochasticLighting::GetStateFrameIndex(ViewState);
		}

		return StateFrameIndex;
	}

	EPixelFormat GetLightingDataFormat()
	{
		if (CVarLumenPTLightingDataFormat.GetValueOnRenderThread() == 2)
		{
			return PF_A32B32G32R32F;
		}
		else if (CVarLumenPTLightingDataFormat.GetValueOnRenderThread() == 1)
		{
			return PF_FloatRGBA;
		}
		else
		{
			return PF_FloatR11G11B10;
		}
	}

	bool UseScreenTraces()
	{
		return 
			CVarLumenPTScreenTraces.GetValueOnRenderThread() 
			&& CVarLumenPTScreenTracesMaxDistance.GetValueOnRenderThread() > 0.0f;
	}

	bool IsUsingClosestHZB(const FSceneViewFamily& ViewFamily)
	{
		if (!IsEnabled(ViewFamily))
		{
			return false;
		}

		return UseScreenTraces();
	}

	bool IsDebugEnabled()
	{
		const int32 DebugMode = CVarLumenPTDebug.GetValueOnRenderThread();
		return DebugMode >= 1 && DebugMode <= 3;
	}

	bool WriteWarnings(const FSceneViewFamily& ViewFamily, FScreenMessageWriter* Writer)
	{
		const bool bVisualizeButDisabled = GetVisualizeMode() > 0 && !IsEnabled(ViewFamily);

		if (bVisualizeButDisabled && Writer)
		{
			static const FText MainMessage = NSLOCTEXT("Renderer", "LumenPTCantVisualize", "LumenPT visualization is enabled but cannot render, because LumenPT is disabled.");
			Writer->DrawLine(MainMessage);

			const EShaderPlatform ShaderPlatform = ViewFamily.GetShaderPlatform();

			if (!CVarLumenPTSupported.GetValueOnAnyThread())
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToSupported", "- Enable 'r.LumenPT.Supported' in a project config file (read-only console variable).");
				Writer->DrawLine(Message);
			}

			if (!IsFeatureLevelSupported(ShaderPlatform, ERHIFeatureLevel::SM6))
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToSM6", "- Shader platform doesn't support Shader Model 6.");
				Writer->DrawLine(Message);
			}

			if (!RHISupportsWaveOperations(ShaderPlatform))
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToWaveOps", "- Shader platform doesn't support wave operations.");
				Writer->DrawLine(Message);
			}

			if (!RHISupportsRayTracing(ShaderPlatform))
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToPlatformRayTracing", "- Shader platform doesn't support ray tracing.");
				Writer->DrawLine(Message);
			}

			if (!ShouldCompileRayTracingShadersForProject(ShaderPlatform))
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToRayTracingMode", "- Set the target platform 'RayTracingMode' to 'Full'.");
				Writer->DrawLine(Message);
			}

			if (!FDataDrivenShaderPlatformInfo::GetSupportsShaderExecutionReordering(ShaderPlatform))
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToPlatformSER", "- Shader platform doesn't support Shader Execution Reordering.");
				Writer->DrawLine(Message);
			}

			if (!CVarLumenPTAllowed.GetValueOnRenderThread())
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToAllowed", "- Enable 'r.LumenPT.Allowed'.");
				Writer->DrawLine(Message);
			}

			if (!IsRayTracingAllowed())
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToHWRTNotAllowed", "- Hardware Ray Tracing is not allowed. Check log for more info.");
				Writer->DrawLine(Message);
			}
			else if (!IsRayTracingEnabled())
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToHWRTDisabled", "- Enable 'r.RayTracing.Enable'.");
				Writer->DrawLine(Message);
			}

			if (!GRHIGlobals.RayTracing.SupportsShaders)
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToRayTracingShaders", "- Current RHI doesn't support ray tracing shaders. Enable Full Ray Tracing in platform settings.");
				Writer->DrawLine(Message);
			}

			if (!GRHIGlobals.SupportsShaderExecutionReordering)
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToSER", "- Current RHI doesn't support Shader Execution Reordering.");
				Writer->DrawLine(Message);
			}

			if (!ViewFamily.Views[0]->IsRayTracingAllowedForView())
			{
				static const FText Message = NSLOCTEXT("Renderer", "LumenPTCantVisualizeDueToView", "- Ray Tracing not allowed on the View.");
				Writer->DrawLine(Message);
			}
		}

		return bVisualizeButDisabled;
	}
}

class FLumenPTPathResolveCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FLumenPTPathResolveCS)
	SHADER_USE_PARAMETER_STRUCT(FLumenPTPathResolveCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTParameters, LumenPTParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTWorldCacheParameters, LumenPTWorldCacheParameters)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWLumenPTWorldCacheHashTable)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWLumenPTWorldCacheHeader)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint4>, RWLumenPTWorldCacheData)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float3>, LumenPTWorldCacheLighting)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float3>, PathRadiance)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float3>, PathThroughput)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, PathWorldCacheEntryIndexAndFlags)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, RWSceneColor)
	END_SHADER_PARAMETER_STRUCT()

	class FDebugMode : SHADER_PERMUTATION_BOOL("DEBUG_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FDebugMode>;

	static constexpr uint32 ThreadGroupSize = 8;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return LumenPT::ShouldCompileShaders(Parameters.Platform);
	}

	static EShaderPermutationPrecacheRequest ShouldPrecachePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);

		if (PermutationVector.Get<FDebugMode>())
		{
			return EShaderPermutationPrecacheRequest::NotPrecached;
		}

		return FGlobalShader::ShouldPrecachePermutation(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), ThreadGroupSize);
	}
};

IMPLEMENT_GLOBAL_SHADER(FLumenPTPathResolveCS, "/Engine/Private/LumenPT/LumenPTPathResolve.usf", "LumenPTPathResolveCS", SF_Compute);

#if RHI_RAYTRACING

class FLumenPTInitialSampling : public FLumenHardwareRayTracingShaderBase
{
	DECLARE_LUMEN_RAYTRACING_SHADER(FLumenPTInitialSampling)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTParameters, LumenPTParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTRayTracingParameters, RayTracingParameters)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float3>, RWPathRadiance)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float3>, RWPathThroughput)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint>, RWPathWorldCacheEntryIndexAndFlags)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTWorldCacheParameters, LumenPTWorldCacheParameters)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWLumenPTWorldCacheHashTable)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWLumenPTWorldCacheHeader)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint4>, RWLumenPTWorldCacheData)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint4>, RWLumenPTWorldCacheDebugData)
		SHADER_PARAMETER_STRUCT_INCLUDE(FHZBParameters, HZBParameters)
		SHADER_PARAMETER(float, ScreenTraceMaxIterations)
		SHADER_PARAMETER(float, ScreenTraceRelativeDepthThickness)
		SHADER_PARAMETER(float, ScreenTraceMaxTraceDistance)
		SHADER_PARAMETER(float, ScreenTracePullbackBias)
		SHADER_PARAMETER(float, ScreenTracePullbackTMin)
	END_SHADER_PARAMETER_STRUCT()

	class FDebugMode : SHADER_PERMUTATION_BOOL("DEBUG_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FLumenHardwareRayTracingShaderBase::FBasePermutationDomain, FDebugMode>;

	static Lumen::EThreadGroupShape GetThreadGroupShape()
	{
		return Lumen::EThreadGroupShape::Tile2D;
	}

	static FPermutationDomain RemapPermutation(FPermutationDomain PermutationVector)
	{
		return PermutationVector;
	}

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);
		if (RemapPermutation(PermutationVector) != PermutationVector)
		{
			return false;
		}

		return LumenPT::ShouldCompileShaders(Parameters.Platform)
			&& FLumenHardwareRayTracingShaderBase::ShouldCompilePermutation(Parameters, ShaderDispatchType);
	}

	static EShaderPermutationPrecacheRequest ShouldPrecachePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);

		if (PermutationVector.Get<FDebugMode>())
		{
			return EShaderPermutationPrecacheRequest::NotPrecached;
		}

		return FLumenHardwareRayTracingShaderBase::ShouldPrecachePermutation(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType, FShaderCompilerEnvironment& OutEnvironment)
	{
		FLumenHardwareRayTracingShaderBase::ModifyCompilationEnvironment(Parameters, ShaderDispatchType, Lumen::ESurfaceCacheSampling::AlwaysResidentPagesWithoutFeedback, OutEnvironment);
		LumenPT::ModifyCompilationEnvironment(Parameters.Platform, OutEnvironment);
	}

	static ERayTracingPayloadType GetRayTracingPayloadType(const int32 PermutationId)
	{
		return ERayTracingPayloadType::RayTracingMaterial;
	}
};

IMPLEMENT_LUMEN_PT_RAYGEN_RAYTRACING_SHADER(FLumenPTInitialSampling);

IMPLEMENT_GLOBAL_SHADER(FLumenPTInitialSamplingRGS, "/Engine/Private/LumenPT/LumenPTInitialSampling.usf", "LumenPTInitialSamplingRGS", SF_RayGen);

class FLumenPTDirectLighting : public FLumenHardwareRayTracingShaderBase
{
	DECLARE_LUMEN_RAYTRACING_SHADER(FLumenPTDirectLighting)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTParameters, LumenPTParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTRayTracingParameters, RayTracingParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FHZBParameters, HZBParameters)
		SHADER_PARAMETER(float, ScreenTraceMaxIterations)
		SHADER_PARAMETER(float, ScreenTraceRelativeDepthThickness)
		SHADER_PARAMETER(float, ScreenTraceMaxTraceDistance)
		SHADER_PARAMETER(float, ScreenTracePullbackBias)
		SHADER_PARAMETER(float, ScreenTracePullbackTMin)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, RWSceneColor)
	END_SHADER_PARAMETER_STRUCT()

	class FDebugMode : SHADER_PERMUTATION_BOOL("DEBUG_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FLumenHardwareRayTracingShaderBase::FBasePermutationDomain, FDebugMode>;

	static Lumen::EThreadGroupShape GetThreadGroupShape()
	{
		return Lumen::EThreadGroupShape::Tile2D;
	}

	static FPermutationDomain RemapPermutation(FPermutationDomain PermutationVector)
	{
		return PermutationVector;
	}

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);
		if (RemapPermutation(PermutationVector) != PermutationVector)
		{
			return false;
		}

		return LumenPT::ShouldCompileShaders(Parameters.Platform)
			&& FLumenHardwareRayTracingShaderBase::ShouldCompilePermutation(Parameters, ShaderDispatchType);
	}

	static EShaderPermutationPrecacheRequest ShouldPrecachePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);

		if (PermutationVector.Get<FDebugMode>())
		{
			return EShaderPermutationPrecacheRequest::NotPrecached;
		}

		return FLumenHardwareRayTracingShaderBase::ShouldPrecachePermutation(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType, FShaderCompilerEnvironment& OutEnvironment)
	{
		FLumenHardwareRayTracingShaderBase::ModifyCompilationEnvironment(Parameters, ShaderDispatchType, Lumen::ESurfaceCacheSampling::AlwaysResidentPagesWithoutFeedback, OutEnvironment);
		LumenPT::ModifyCompilationEnvironment(Parameters.Platform, OutEnvironment);
	}
};

IMPLEMENT_LUMEN_PT_COMPUTE_RAYTRACING_SHADER(FLumenPTDirectLighting);

IMPLEMENT_GLOBAL_SHADER(FLumenPTDirectLightingCS, "/Engine/Private/LumenPT/LumenPTDirectLighting.usf", "LumenPTDirectLightingCS", SF_Compute);

void LumenPT::PrepareHardwareRayTracing(const FViewInfo& View, TArray<FRHIRayTracingShader*>& OutRayGenShaders)
{
	if (LumenPT::IsEnabledForIndirectLighting(*View.Family))
	{
		FLumenPTInitialSamplingRGS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FLumenPTInitialSamplingRGS::FDebugMode>(LumenPT::IsDebugEnabled());
		PermutationVector = FLumenPTInitialSamplingRGS::MakePermutationVector(PermutationVector, View);
		PermutationVector = FLumenPTInitialSamplingRGS::RemapPermutation(PermutationVector);

		TShaderRef<FLumenPTInitialSamplingRGS> RayGenerationShader = View.ShaderMap->GetShader<FLumenPTInitialSamplingRGS>(PermutationVector);

		OutRayGenShaders.Add(RayGenerationShader.GetRayTracingShader());
	}
}

#endif // RHI_RAYTRACING

TSharedPtr<FLumenPTFrameTemporaries> LumenPT::InitFrameTemporaries(FRDGBuilder& GraphBuilder, TArrayView<FViewInfo> Views, const FSceneTextures& SceneTextures)
{
	bool bEnabledForAnyView = false;

	for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
	{
		const FViewInfo& View = Views[ViewIndex];
		if (IsEnabled(*View.Family))
		{
			bEnabledForAnyView = true;
			break;
		}
	}

	TSharedPtr<FLumenPTFrameTemporaries> FrameTemporaries(new FLumenPTFrameTemporaries);

	if (bEnabledForAnyView)
	{
		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
		{
			FLumenPTViewContext& ViewContext = FrameTemporaries->ViewContexts.AddDefaulted_GetRef();

			const FViewInfo& View = Views[ViewIndex];
			if (IsEnabled(*View.Family))
			{
				FLumenPTParameters& LumenPTParameters = ViewContext.LumenPTParameters;
				{
					LumenPTParameters.ViewUniformBuffer = View.ViewUniformBuffer;
					LumenPTParameters.Scene = View.GetSceneUniforms().GetBuffer(GraphBuilder);
					LumenPTParameters.SceneTextures = GetSceneTextureParameters(GraphBuilder, SceneTextures.UniformBuffer);
					LumenPTParameters.SceneTexturesStruct = CreateSceneTextureUniformBuffer(
						GraphBuilder,
						&SceneTextures,
						View.GetFeatureLevel(),
						ESceneTextureSetupMode::SceneDepth | ESceneTextureSetupMode::GBuffers);
					LumenPTParameters.Substrate = Substrate::BindSubstrateGlobalUniformParameters(View);
					LumenPTParameters.RandomSequenceSpaceFillingCurve = GSystemTextures.GetSpaceFillingCurveTexture(GraphBuilder);
					LumenPTParameters.LumenPTFrameIndex = LumenPT::GetStateFrameIndex(View.ViewState);
					LumenPTParameters.LumenPTScreenTraces = LumenPT::UseScreenTraces() ? 1 : 0;
					LumenPTParameters.LumenPTMaxBounces = FMath::Clamp(CVarLumenPTMaxBounces.GetValueOnRenderThread(), 0, 32);
					LumenPTParameters.LumenPTMaxTraceDistance = CVarLumenPTMaxTraceDistance.GetValueOnRenderThread();
					LumenPTParameters.MaxRayIntensity = CVarLumenPTMaxRayIntensity.GetValueOnRenderThread();
					LumenPTParameters.MaxLocalLightCandidateSamples = FMath::Max(CVarLumenPTMaxLocalLightCandidateSamples.GetValueOnRenderThread(), 0);
					LumenPTParameters.LumenPTCachedLightingPreExposure = EyeAdaptation::GetCachedLightingPreExposure();
					LumenPTParameters.LumenPTOneOverCachedLightingPreExposure = 1.0f / LumenPTParameters.LumenPTCachedLightingPreExposure;
					LumenPTParameters.LumenPTLightingQuantizationError = ComputePixelFormatQuantizationError(LumenPT::GetLightingDataFormat());

					LumenPTParameters.FogUniformParameters = CreateFogUniformBuffer(GraphBuilder, View);
					LumenPTParameters.SampleHeightFog = CVarLumenPTHeightFog.GetValueOnRenderThread() ? 1u : 0u;

					LumenPTParameters.ReflectionStruct = CreateReflectionUniformBuffer(GraphBuilder, View);
					LumenPTParameters.ForwardLightStruct = View.ForwardLightingResources.ForwardLightUniformBuffer;
					LumenPTParameters.LightFunctionAtlas = LightFunctionAtlas::BindGlobalParameters(GraphBuilder, View);

					if (View.ForwardLightingResources.SelectedForwardDirectionalLightProxy
						&& View.ForwardLightingResources.SelectedForwardDirectionalLightIndex >= 0
						&& View.ForwardLightingResources.ForwardLightUniformParameters
						&& View.ForwardLightingResources.ForwardLightUniformParameters->DirectionalLightStochasticLighting != 0)
					{
						const FScene* Scene = (FScene*)View.Family->Scene;
						const FLightSceneInfo* LightSceneInfo = View.ForwardLightingResources.SelectedForwardDirectionalLightProxy->GetLightSceneInfo();
						LumenPTParameters.bCloudShadowEnabled = SetupLightCloudTransmittanceParameters(GraphBuilder, Scene, View, LightSceneInfo, LumenPTParameters.CloudShadow);
						LumenPTParameters.SelectedForwardDirectionalLightIndex = View.ForwardLightingResources.SelectedForwardDirectionalLightIndex;
						LumenPTParameters.bDirectionalLightPerPixelTransmittanceEnabled = View.ForwardLightingResources.SelectedForwardDirectionalLightProxy->GetPerPixelTransmittanceEnabled() ? 1 : 0;
					}
					else
					{
						LumenPTParameters.bCloudShadowEnabled = SetupLightCloudTransmittanceParameters(GraphBuilder, nullptr, View, nullptr, LumenPTParameters.CloudShadow);
						LumenPTParameters.SelectedForwardDirectionalLightIndex = INDEX_NONE;
						LumenPTParameters.bDirectionalLightPerPixelTransmittanceEnabled = 0;
					}

					if (LumenPT::IsDebugEnabled())
					{
						ShaderPrint::SetEnabled(true);
						ShaderPrint::RequestSpaceForLines(1024u);
						ShaderPrint::RequestSpaceForTriangles(1024u);
						ShaderPrint::SetParameters(GraphBuilder, View.ShaderPrintData, LumenPTParameters.ShaderPrintUniformBuffer);
					}

					LumenPTParameters.DebugMode = CVarLumenPTDebug.GetValueOnRenderThread();
				}
			}
		}
	}

	return FrameTemporaries;
}

void LumenPT::SetRayTracingParameters(FRDGBuilder& GraphBuilder, const FViewInfo& View, FLumenPTRayTracingParameters& RayTracingParameters)
{
#if RHI_RAYTRACING
	checkf(View.HasRayTracingScene(), TEXT("TLAS does not exist. Verify that LumenPT is handled in AnyRayTracingPassEnabled()"));
	RayTracingParameters.TLAS = View.GetRayTracingSceneLayerViewChecked(ERayTracingSceneLayer::Base);
	RayTracingParameters.FarFieldTLAS = View.GetRayTracingSceneLayerViewChecked(ERayTracingSceneLayer::FarField);
	RayTracingParameters.HitGroupData = View.LumenHardwareRayTracingHitDataBuffer ? GraphBuilder.CreateSRV(View.LumenHardwareRayTracingHitDataBuffer) : nullptr;
	RayTracingParameters.LumenHardwareRayTracingUniformBuffer = View.LumenHardwareRayTracingUniformBuffer;
	RayTracingParameters.RayTracingSceneMetadata = View.InlineRayTracingBindingDataBuffer ? GraphBuilder.CreateSRV(View.InlineRayTracingBindingDataBuffer) : nullptr;
	RayTracingParameters.NaniteRayTracing = Nanite::GetRayTracingUniformBuffer(GraphBuilder);
	RayTracingParameters.RWInstanceHitCountBuffer = View.GetRayTracingInstanceHitCountUAV(GraphBuilder);
	RayTracingParameters.GBufferRayBias.X = CVarLumenPTGBufferRayBias.GetValueOnRenderThread();
	RayTracingParameters.GBufferRayBias.Y = CVarLumenPTGBufferRayNormalBias.GetValueOnRenderThread();
	RayTracingParameters.RayHitRayBias.X = CVarLumenPTRayHitRayBias.GetValueOnRenderThread();
	RayTracingParameters.RayHitRayBias.Y = CVarLumenPTRayHitRayNormalBias.GetValueOnRenderThread();
#endif
}

DECLARE_GPU_STAT(LumenPT);

void FDeferredShadingSceneRenderer::RenderLumenPTDirectLighting(
	FRDGBuilder& GraphBuilder,
	const FSceneTextures& SceneTextures,
	const TSharedPtr<FLumenPTFrameTemporaries>& LumenPTFrameTemporaries)
{
	if (!LumenPT::IsEnabledForDirectLighting(ViewFamily))
	{
		return;
	}

	RDG_EVENT_SCOPE_STAT(GraphBuilder, LumenPT, "LumenPT");

	#if RHI_RAYTRACING
	for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
	{
		FViewInfo& View = Views[ViewIndex];
		const FLumenPTViewContext& ViewContext = LumenPTFrameTemporaries->ViewContexts[ViewIndex];

		RDG_GPU_MASK_SCOPE(GraphBuilder, View.GPUMask);
		RDG_EVENT_SCOPE_CONDITIONAL(GraphBuilder, Views.Num() > 1, "View%d", ViewIndex);

		FLumenPTDirectLighting::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTDirectLighting::FParameters>();

		LumenPT::SetRayTracingParameters(GraphBuilder, View, PassParameters->RayTracingParameters);
		PassParameters->LumenPTParameters = ViewContext.LumenPTParameters;
		PassParameters->RWSceneColor = GraphBuilder.CreateUAV(SceneTextures.Color.Target);

		// Screen tracing
		const float RelativeDepthThickness = CVarLumenPTScreenTraceRelativeDepthThreshold.GetValueOnRenderThread() * View.ViewMatrices.GetPerProjectionDepthThicknessScale();
		PassParameters->ScreenTraceMaxIterations = CVarLumenPTScreenTracesMaxIterations.GetValueOnRenderThread();
		PassParameters->ScreenTraceRelativeDepthThickness = RelativeDepthThickness;
		PassParameters->ScreenTracePullbackBias = FMath::Max(CVarLumenPTScreenTracesPullbackBias.GetValueOnRenderThread(), 0.0f);
		PassParameters->ScreenTracePullbackTMin = FMath::Max(CVarLumenPTScreenTracesPullbackTMin.GetValueOnRenderThread(), 0.0f);
		PassParameters->ScreenTraceMaxTraceDistance = CVarLumenPTScreenTracesMaxDistance.GetValueOnRenderThread();
		PassParameters->HZBParameters = GetHZBParameters(GraphBuilder, View, EHZBType::ClosestHZB);

		FLumenPTDirectLighting::FPermutationDomain PermutationVector;
		PermutationVector.Set<FLumenPTDirectLighting::FDebugMode>(LumenPT::IsDebugEnabled());
		PermutationVector = FLumenPTDirectLighting::RemapPermutation(PermutationVector);

		const FIntPoint ThreadGroupSize = FLumenPTDirectLightingCS::GetThreadGroupSize(View.GetShaderPlatform());
		const FIntVector GroupCount(
			FMath::DivideAndRoundUp(View.ViewRect.Width(), ThreadGroupSize.X),
			FMath::DivideAndRoundUp(View.ViewRect.Height(), ThreadGroupSize.Y),
			1);

		FLumenPTDirectLightingCS::AddLumenPTRayTracingDispatch(
			GraphBuilder,
			RDG_EVENT_NAME("DirectLighting"),
			View,
			PermutationVector,
			PassParameters,
			GroupCount,
			ERDGPassFlags::Compute);
	}
	#endif
}

void FDeferredShadingSceneRenderer::RenderLumenPT(
	FRDGBuilder& GraphBuilder,
	FViewInfo& View,
	int32 ViewIndex,
	const FSceneTextures& SceneTextures,
	const TSharedPtr<FLumenPTFrameTemporaries>& LumenPTFrameTemporaries,
	ERDGPassFlags ComputePassFlags)
{
	if (!LumenPT::IsEnabledForIndirectLighting(*View.Family))
	{
		return;
	}

	RDG_EVENT_SCOPE_STAT(GraphBuilder, LumenPT, "LumenPT");

	FLumenPTViewContext& ViewContext = LumenPTFrameTemporaries->ViewContexts[ViewIndex];

	#if RHI_RAYTRACING
	{
		LumenPTWorldCache::InitFrameTemporaries(GraphBuilder, View, ViewContext, ComputePassFlags);

		const EPixelFormat LightingDataFormat = LumenPT::GetLightingDataFormat();
		FRDGTextureRef PathRadiance = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(SceneTextures.Config.Extent, LightingDataFormat, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("LumenPT.PathRadiance"));

		FRDGTextureRef PathThroughput = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(SceneTextures.Config.Extent, LightingDataFormat, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("LumenPT.PathThroughput"));

		FRDGTextureRef PathWorldCacheEntryIndexAndFlags = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(SceneTextures.Config.Extent, PF_R32_UINT, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("LumenPT.PathWorldCacheEntryIndexAndFlags"));

		{
			FLumenPTInitialSampling::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTInitialSampling::FParameters>();

			PassParameters->RWPathRadiance = GraphBuilder.CreateUAV(PathRadiance);
			PassParameters->RWPathThroughput = GraphBuilder.CreateUAV(PathThroughput);
			PassParameters->RWPathWorldCacheEntryIndexAndFlags = GraphBuilder.CreateUAV(PathWorldCacheEntryIndexAndFlags);
			LumenPT::SetRayTracingParameters(GraphBuilder, View, PassParameters->RayTracingParameters);
			PassParameters->LumenPTParameters = ViewContext.LumenPTParameters;

			// World Cache
			PassParameters->LumenPTWorldCacheParameters = ViewContext.WorldCacheParameters;
			PassParameters->RWLumenPTWorldCacheHashTable = GraphBuilder.CreateUAV(ViewContext.WorldCacheHashTable);
			PassParameters->RWLumenPTWorldCacheHeader = GraphBuilder.CreateUAV(ViewContext.WorldCacheHeader);
			PassParameters->RWLumenPTWorldCacheData = GraphBuilder.CreateUAV(ViewContext.WorldCacheData);
			PassParameters->RWLumenPTWorldCacheDebugData = GraphBuilder.CreateUAV(ViewContext.WorldCacheDebugData);

			// Screen tracing
			const float RelativeDepthThickness = CVarLumenPTScreenTraceRelativeDepthThreshold.GetValueOnRenderThread() * View.ViewMatrices.GetPerProjectionDepthThicknessScale();
			PassParameters->ScreenTraceMaxIterations = CVarLumenPTScreenTracesMaxIterations.GetValueOnRenderThread();
			PassParameters->ScreenTraceRelativeDepthThickness = RelativeDepthThickness;
			PassParameters->ScreenTracePullbackBias = FMath::Max(CVarLumenPTScreenTracesPullbackBias.GetValueOnRenderThread(), 0.0f);
			PassParameters->ScreenTracePullbackTMin = FMath::Max(CVarLumenPTScreenTracesPullbackTMin.GetValueOnRenderThread(), 0.0f);
			PassParameters->ScreenTraceMaxTraceDistance = CVarLumenPTScreenTracesMaxDistance.GetValueOnRenderThread();
			PassParameters->HZBParameters = GetHZBParameters(GraphBuilder, View, EHZBType::ClosestHZB);

			FLumenPTInitialSampling::FPermutationDomain PermutationVector;
			PermutationVector.Set<FLumenPTInitialSampling::FDebugMode>(LumenPT::IsDebugEnabled());
			PermutationVector = FLumenPTInitialSampling::RemapPermutation(PermutationVector);

			const FIntPoint DispatchResolution = View.ViewRect.Size();

			FLumenPTInitialSamplingRGS::AddLumenPTRayTracingDispatch(
				GraphBuilder,
				RDG_EVENT_NAME("InitialSampling"),
				View,
				PermutationVector,
				PassParameters,
				DispatchResolution,
				ComputePassFlags);
		}

		LumenPTWorldCache::Update(GraphBuilder, View, ViewContext, ComputePassFlags);

		{
			FLumenPTPathResolveCS::FParameters* ResolvePassParameters = GraphBuilder.AllocParameters<FLumenPTPathResolveCS::FParameters>();

			ResolvePassParameters->LumenPTParameters = ViewContext.LumenPTParameters;
			ResolvePassParameters->LumenPTWorldCacheParameters = ViewContext.WorldCacheParameters;
			ResolvePassParameters->RWLumenPTWorldCacheHashTable = GraphBuilder.CreateUAV(ViewContext.WorldCacheHashTable);
			ResolvePassParameters->RWLumenPTWorldCacheHeader = GraphBuilder.CreateUAV(ViewContext.WorldCacheHeader);
			ResolvePassParameters->RWLumenPTWorldCacheData = GraphBuilder.CreateUAV(ViewContext.WorldCacheData);
			ResolvePassParameters->LumenPTWorldCacheLighting = GraphBuilder.CreateSRV(ViewContext.WorldCacheLighting, ViewContext.WorldCacheLightingFormat);
			ResolvePassParameters->PathRadiance = PathRadiance;
			ResolvePassParameters->PathThroughput = PathThroughput;
			ResolvePassParameters->PathWorldCacheEntryIndexAndFlags = PathWorldCacheEntryIndexAndFlags;
			ResolvePassParameters->RWSceneColor = GraphBuilder.CreateUAV(SceneTextures.Color.Target);

			FLumenPTPathResolveCS::FPermutationDomain PermutationVector;
			PermutationVector.Set<FLumenPTPathResolveCS::FDebugMode>(LumenPT::IsDebugEnabled());

			TShaderMapRef<FLumenPTPathResolveCS> ComputeShader(View.ShaderMap, PermutationVector);

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("Resolve"),
				ComputePassFlags,
				ComputeShader,
				ResolvePassParameters,
				FComputeShaderUtils::GetGroupCount(View.ViewRect.Size(), FLumenPTPathResolveCS::ThreadGroupSize));
		}
	}
	#endif
}

