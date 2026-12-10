// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LumenWorldCache.h"
#include "BlueNoise.h"
#include "ComponentRecreateRenderStateContext.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "DeferredShadingRenderer.h"
#include "Lumen.h"
#include "LumenDefinitions.h"
#include "LumenHardwareRayTracingCommon.h"
#include "LumenReflections.h"
#include "LumenSceneData.h"
#include "LumenTracingUtils.h"
#include "LumenViewState.h"
#include "Nanite/NaniteRayTracing.h"
#include "Quantization.h"
#include "RenderGraphUtils.h"
#include "RenderUtils.h"
#include "ScenePrivate.h"
#include "SceneRendering.h"
#include "SceneTextureParameters.h"
#include "SceneTextures.h"
#include "SceneViewState.h"
#include "ShaderPrintParameters.h"
#include "StochasticLighting/StochasticLighting.h"

static TAutoConsoleVariable<bool> CVarLumenWorldCacheSupported(
	TEXT("r.Lumen.WorldCache.Supported"),
	false,
	TEXT("Whether the Lumen World Cache is supported at all for the project, regardless of platform. This can be used to avoid compiling world cache shaders.\n")
	TEXT("Lumen World Cache replaced Lumen Surface Cache using automatic cache filled using hit-lighting."),
	ECVF_ReadOnly | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenWorldCacheAllowed(
	TEXT("r.Lumen.WorldCache.Allowed"),
	true,
	TEXT("Whether the Lumen world cache is allowed by scalability and device profiles. When enabled Lumen hardware ray tracing samples the world cache instead of the surface cache."),
	FConsoleVariableDelegate::CreateLambda([](IConsoleVariable* InVariable)
	{
		FGlobalComponentRecreateRenderStateContext Context;
	}),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenWorldCacheMaxEntriesLog2(
	TEXT("r.Lumen.WorldCache.MaxEntriesLog2"),
	20,
	TEXT("Log2 of the max number of entries. 20 means 2^20 = 1M entries."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenWorldCacheCellDensity(
	TEXT("r.Lumen.WorldCache.CellDensity"),
	20.0f,
	TEXT("Number of cells per unit of distance from the camera.\n")
	TEXT("Cell size at camera distance D is 2^floor(log2(D)) / CellDensity. E.g. 20 means that cells at 10m are 25.6cm wide.\n")
	TEXT("Higher values reduce world cache artifacts like leaking but require more memory and make it slower to update. Clamped to [1, 63]."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenWorldCachePathDownsampleFactor(
	TEXT("r.Lumen.WorldCache.PathDownsampleFactor"),
	8,
	TEXT("Downsample factor for the screen tiles which seed world cache paths. One random pixel per NxN tile traces a path every frame in order to discover and fill world cache entries.\n")
	TEXT("Lower values improve cache quality, but also make it more expensive to update."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenWorldCacheMaxBounces(
	TEXT("r.Lumen.WorldCache.MaxBounces"),
	3,
	TEXT("Max number of bounces for the paths which fill the world cache. Higher values add more bounce lighting, but also make cache more expensive."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenWorldCacheRussianRoulette(
	TEXT("r.Lumen.WorldCache.RussianRoulette"),
	true,
	TEXT("Whether to stochastically terminate paths based on their throughput."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenWorldCacheGBufferRayBias(
	TEXT("r.Lumen.WorldCache.GBufferRayBias"),
	0.5f,
	TEXT("Constant bias for world cache path rays traced from the GBuffer (rasterized geometry). Increasing it reduces self-shadowing artifacts but can increase leaking."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenWorldCacheGBufferRayNormalBias(
	TEXT("r.Lumen.WorldCache.GBufferRayNormalBias"),
	0.25f,
	TEXT("Normal bias for world cache path rays traced from the GBuffer (rasterized geometry). Increasing it reduces self-shadowing artifacts but can increase leaking."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenWorldCacheRayHitRayBias(
	TEXT("r.Lumen.WorldCache.RayHitRayBias"),
	0.1f,
	TEXT("Constant bias for world cache path rays traced from the RT geometry hit. Increasing it reduces self-shadowing artifacts but can increase leaking."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenWorldCacheRayHitRayNormalBias(
	TEXT("r.Lumen.WorldCache.RayHitRayNormalBias"),
	0.05f,
	TEXT("Normal bias for world cache path rays traced from the RT geometry hit. Increasing it reduces self-shadowing artifacts but can increase leaking."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenWorldCacheMaxRayIntensity(
	TEXT("r.Lumen.WorldCache.MaxRayIntensity"),
	40.0f,
	TEXT("Clamps the maximum ray intensity (with PreExposure) accumulated into the world cache to reduce fireflies."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenWorldCacheMaxFramesAccumulated(
	TEXT("r.Lumen.WorldCache.MaxFramesAccumulated"),
	16.0f,
	TEXT("Max history length when accumulating world cache lighting. Lower values have less temporal lag, but exhibit more noise."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenWorldCacheMaxFramesUnused(
	TEXT("r.Lumen.WorldCache.MaxFramesUnused"),
	64,
	TEXT("Number of frames an entry can stay unmarked before it gets evicted."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenWorldCacheFilterLookup(
	TEXT("r.Lumen.WorldCache.FilterLookup"),
	true,
	TEXT("Whether to filter world cache lookups."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenWorldCacheMaxLocalLightCandidateSamples(
	TEXT("r.Lumen.WorldCache.MaxLocalLightCandidateSamples"),
	16,
	TEXT("Maximum number of local lights from the light grid cell evaluated per entry when selecting a light to sample. Higher values increase quality, but reduce performance."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenWorldCacheAsyncCompute(
	TEXT("r.Lumen.WorldCache.AsyncCompute"),
	true,
	TEXT("Whether to run world cache passes on async compute. Requires async ray trace dispatch support."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenWorldCacheFreeze(
	TEXT("r.Lumen.WorldCache.Freeze"),
	false,
	TEXT("Whether to freeze the world cache. Frozen cache keeps being sampled, but its entries and their lighting aren't updated anymore. Useful for debugging."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenWorldCacheDebug(
	TEXT("r.Lumen.WorldCache.Debug"),
	false,
	TEXT("Whether to use world cache debug permutations, which draw the paths traced from the screen tile under the mouse cursor (screen center when there is no cursor) and print cache utilization statistics."),
	ECVF_RenderThreadSafe
);

int32 GLumenWorldCacheReset = 0;
static FAutoConsoleVariableRef CVarLumenWorldCacheReset(
	TEXT("r.Lumen.WorldCache.Reset"),
	GLumenWorldCacheReset,
	TEXT("Whether to reset the world cache. Useful for debugging."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenWorldCacheResetEveryNthFrame(
	TEXT("r.Lumen.WorldCache.ResetEveryNthFrame"),
	0,
	TEXT("Continuously reset the world cache every N-th frame. Useful for debugging."),
	ECVF_RenderThreadSafe
);

namespace LumenWorldCache
{
	static_assert(LUMEN_WORLD_CACHE_KEY_MAX_CLIPMAP - LUMEN_WORLD_CACHE_KEY_MIN_CLIPMAP <= 24, "Snapping to finest grid coordinates requires enough int32 precision to work");

	bool ShouldCompileShaders(EShaderPlatform ShaderPlatform)
	{
		return CVarLumenWorldCacheSupported.GetValueOnAnyThread()
			&& DoesPlatformSupportLumenGI(ShaderPlatform)
			&& RHISupportsWaveOperations(ShaderPlatform)
			&& ShouldCompileRayTracingShadersForProject(ShaderPlatform, /*bSupportsSimplifiedMaterial*/ true)
			&& RHISupportsInlineRayTracing(ShaderPlatform);
	}

	bool IsEnabled(const FSceneViewFamily& ViewFamily)
	{
		return ShouldCompileShaders(ViewFamily.GetShaderPlatform())
			&& CVarLumenWorldCacheAllowed.GetValueOnRenderThread()
			&& Lumen::UseHardwareRayTracing(ViewFamily)
			&& LumenHardwareRayTracing::IsRayGenSupported(ViewFamily.GetShaderPlatform(), /*bSupportsSimplifiedMaterialMode*/ true)
			&& LumenHardwareRayTracing::IsInlineSupported(ViewFamily.GetShaderPlatform());
	}

	static bool IsDebugEnabled(const FViewInfo& View)
	{
		return CVarLumenWorldCacheDebug.GetValueOnRenderThread()
			&& ShaderPrint::IsSupported(View.GetShaderPlatform())
			&& ShaderPrint::IsValid(View.ShaderPrintData);
	}

	static bool UseAsyncCompute(const FViewFamilyInfo& ViewFamily)
	{
		return Lumen::UseAsyncCompute(ViewFamily)
			&& GRHIGlobals.RayTracing.SupportsAsyncRayTraceDispatch
			&& CVarLumenWorldCacheAsyncCompute.GetValueOnRenderThread();
	}

	static EPixelFormat GetHeaderFormat()
	{
		return PF_R16_UINT;
	}

	static void SetCommonParameters(const FLumenWorldCacheViewContext* ViewContext, FLumenWorldCacheParameters& OutParameters)
	{
		OutParameters.LumenWorldCacheMaxEntries = ViewContext ? ViewContext->MaxEntries : 0;
		OutParameters.LumenWorldCacheHashToIndexShift = ViewContext ? 32 - ViewContext->MaxEntriesLog2 : 0;
		OutParameters.LumenWorldCacheCellSize = ViewContext ? ViewContext->CellSize : 1.0f;
		OutParameters.LumenWorldCachePreExposure = Lumen::GetCachedLightingPreExposure();
		OutParameters.LumenWorldCacheOneOverPreExposure = 1.0f / Lumen::GetCachedLightingPreExposure();
		OutParameters.LumenWorldCacheQuantizationError = Lumen::GetLightingQuantizationError();
		OutParameters.LumenWorldCacheOriginOffset = ViewContext ? FVector3f(-ViewContext->View->ViewMatrices.GetPreViewTranslation() - ViewContext->CacheOrigin) : FVector3f::ZeroVector;
		OutParameters.LumenWorldCacheSnappedCameraCellCoord = ViewContext ? ViewContext->SnappedCameraCellCoord : FIntVector::ZeroValue;
		OutParameters.LumenWorldCacheSnappedCameraTranslatedWorldPosition = ViewContext ? FVector3f(ViewContext->SnappedCameraPosition + ViewContext->View->ViewMatrices.GetPreViewTranslation()) : FVector3f::ZeroVector;
		OutParameters.LumenWorldCacheFilterLookup = CVarLumenWorldCacheFilterLookup.GetValueOnRenderThread() ? 1 : 0;
	}

	void SetSamplingParameters(
		FRDGBuilder& GraphBuilder,
		const FViewInfo& View,
		int32 ViewIndex,
		const FLumenSceneFrameTemporaries& FrameTemporaries,
		FLumenWorldCacheParameters& OutParameters)
	{
		const FLumenWorldCacheViewContext* ViewContext = nullptr;
		if (FrameTemporaries.WorldCacheViewContexts.IsValidIndex(ViewIndex) && FrameTemporaries.WorldCacheViewContexts[ViewIndex].View)
		{
			ViewContext = &FrameTemporaries.WorldCacheViewContexts[ViewIndex];
		}

		SetCommonParameters(ViewContext, OutParameters);

		const EPixelFormat HeaderFormat = GetHeaderFormat();
		const EPixelFormat LightingDataFormat = Lumen::GetLightingDataFormat();

		if (ViewContext)
		{
			OutParameters.LumenWorldCacheHashTable = GraphBuilder.CreateSRV(ViewContext->HashTable);
			OutParameters.LumenWorldCacheHeader = GraphBuilder.CreateSRV(ViewContext->Header, HeaderFormat);
			OutParameters.LumenWorldCacheLighting = GraphBuilder.CreateSRV(ViewContext->Lighting, LightingDataFormat);
		}
		else
		{
			FRDGBufferRef DummyHeader = GSystemTextures.GetDefaultBuffer(GraphBuilder, GPixelFormats[HeaderFormat].BlockBytes);
			FRDGBufferRef DummyLighting = GSystemTextures.GetDefaultBuffer(GraphBuilder, GPixelFormats[LightingDataFormat].BlockBytes);

			OutParameters.LumenWorldCacheHashTable = GraphBuilder.CreateSRV(GSystemTextures.GetDefaultStructuredBuffer(GraphBuilder, sizeof(uint32)));
			OutParameters.LumenWorldCacheHeader = GraphBuilder.CreateSRV(DummyHeader, HeaderFormat);
			OutParameters.LumenWorldCacheLighting = GraphBuilder.CreateSRV(DummyLighting, LightingDataFormat);
		}
	}
}

void FLumenWorldCacheState::SafeRelease()
{
	HashTable.SafeRelease();
	Header.SafeRelease();
	Lighting.SafeRelease();
	Accumulation.SafeRelease();

	MaxEntries = 0;
	LightingFormat = PF_Unknown;
	CellSize = 0.0f;
}

BEGIN_SHADER_PARAMETER_STRUCT(FLumenWorldCacheUpdateParameters, )
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWLumenWorldCacheHashTable)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWLumenWorldCacheHeader)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float3>, RWLumenWorldCacheLighting)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint4>, RWLumenWorldCacheAccumulation)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint4>, RWPathStateRay)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint>, RWPathStateVertex)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, RWPathStateThroughput)
	SHADER_PARAMETER(uint32, LumenWorldCacheFrameIndex)
	SHADER_PARAMETER(float, LumenWorldCacheMaxRayIntensity)
	SHADER_PARAMETER(uint32, PathDownsampleFactor)
	SHADER_PARAMETER(FIntPoint, NumPathTiles)
	SHADER_PARAMETER(float, LumenWorldCacheMaxTraceDistance)
	SHADER_PARAMETER(FVector2f, GBufferRayBias)
	SHADER_PARAMETER(FVector2f, RayHitRayBias)
	SHADER_PARAMETER_STRUCT_INCLUDE(ShaderPrint::FShaderParameters, ShaderPrintUniformBuffer)
END_SHADER_PARAMETER_STRUCT()

class FLumenWorldCacheUpdateCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FLumenWorldCacheUpdateCS)
	SHADER_USE_PARAMETER_STRUCT(FLumenWorldCacheUpdateCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenWorldCacheUpdateParameters, UpdateParameters)
		SHADER_PARAMETER(uint32, LumenWorldCacheMaxEntries)
		SHADER_PARAMETER(uint32, LumenWorldCacheHashToIndexShift)
		SHADER_PARAMETER(uint32, MaxFramesUnused)
		SHADER_PARAMETER(float, LumenWorldCacheMaxFramesAccumulated)
		SHADER_PARAMETER(float, LumenWorldCacheCellSize)
		SHADER_PARAMETER(FIntVector, LumenWorldCacheSnappedCameraCellCoord)
		SHADER_PARAMETER(FVector3f, LumenWorldCacheSnappedCameraTranslatedWorldPosition)
		SHADER_PARAMETER(FVector3f, LumenWorldCacheSnappedCameraRelativePosition)
		SHADER_PARAMETER(FVector3f, LumenWorldCacheSnappedCameraRelativePrevPosition)
		SHADER_PARAMETER(float, LumenWorldCachePreExposure)
		SHADER_PARAMETER(float, LumenWorldCacheOneOverPreExposure)
		SHADER_PARAMETER(FVector3f, LumenWorldCacheQuantizationError)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWDebugStats)
	END_SHADER_PARAMETER_STRUCT()

	class FDebugMode : SHADER_PERMUTATION_BOOL("DEBUG_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FDebugMode>;

	static constexpr uint32 ThreadGroupSize = 64;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);

		if (PermutationVector.Get<FDebugMode>() && !ShaderPrint::IsSupported(Parameters.Platform))
		{
			return false;
		}

		return LumenWorldCache::ShouldCompileShaders(Parameters.Platform);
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

		FPermutationDomain PermutationVector(Parameters.PermutationId);
		if (PermutationVector.Get<FDebugMode>())
		{
			ShaderPrint::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		}
	}
};

IMPLEMENT_GLOBAL_SHADER(FLumenWorldCacheUpdateCS, "/Engine/Private/Lumen/LumenWorldCacheUpdate.usf", "LumenWorldCacheUpdateCS", SF_Compute);

class FLumenWorldCacheDebugStatsCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FLumenWorldCacheDebugStatsCS)
	SHADER_USE_PARAMETER_STRUCT(FLumenWorldCacheDebugStatsCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(ShaderPrint::FShaderParameters, ShaderPrintUniformBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, DebugStats)
		SHADER_PARAMETER(uint32, LumenWorldCacheMaxEntries)
		SHADER_PARAMETER(uint32, NumPaths)
		SHADER_PARAMETER(uint32, LumenWorldCacheMaxBounces)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return LumenWorldCache::ShouldCompileShaders(Parameters.Platform)
			&& ShaderPrint::IsSupported(Parameters.Platform);
	}

	static EShaderPermutationPrecacheRequest ShouldPrecachePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return EShaderPermutationPrecacheRequest::NotPrecached;
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		ShaderPrint::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("DEBUG_MODE"), 1);
	}
};

IMPLEMENT_GLOBAL_SHADER(FLumenWorldCacheDebugStatsCS, "/Engine/Private/Lumen/LumenWorldCacheUpdate.usf", "LumenWorldCacheDebugStatsCS", SF_Compute);

#if RHI_RAYTRACING

// Material bounces are RayGen only and need Nanite ray tracing permutations in order to extract geometry normals from inline shadow ray hits
#define IMPLEMENT_LUMEN_WORLD_CACHE_RAYGEN_RAYTRACING_SHADER(ShaderClass) \
	class ShaderClass##RGS : public ShaderClass \
	{ \
		DECLARE_STOCHASTIC_LIGHTING_RAYGEN_RAYTRACING_SHADER(ShaderClass, /*bNaniteRayTracing*/ true) \
		static void AddLumenWorldCacheRayTracingDispatch(FRDGBuilder& GraphBuilder, FRDGEventName&& EventName, const FViewInfo& View, ShaderClass::FPermutationDomain PermutationVector, \
			ShaderClass::FParameters* PassParameters, FIntPoint DispatchResolution, ERDGPassFlags ComputePassFlags) \
		{ \
			TShaderRef<ShaderClass##RGS> RayGenerationShader = View.ShaderMap->GetShader<ShaderClass##RGS>(MakePermutationVector(PermutationVector, View)); \
			AddStochasticLightingRayTraceDispatchPass(GraphBuilder, std::move(EventName), RayGenerationShader, PassParameters, PassParameters->SharedParameters.TracingParameters.Scene, PassParameters->SharedParameters.NaniteRayTracing, DispatchResolution, View, ComputePassFlags); \
		} \
	};

class FLumenWorldCacheTracePaths : public FLumenHardwareRayTracingShaderBase
{
	DECLARE_LUMEN_RAYTRACING_SHADER(FLumenWorldCacheTracePaths)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenHardwareRayTracingShaderBase::FSharedParameters, SharedParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenWorldCacheUpdateParameters, UpdateParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(LumenReflections::FCompositeParameters, ReflectionsCompositeParameters)
		SHADER_PARAMETER_STRUCT_REF(FBlueNoise, BlueNoise)
		SHADER_PARAMETER(uint32, BounceIndex)
		SHADER_PARAMETER(uint32, LumenWorldCacheMaxBounces)
		SHADER_PARAMETER(uint32, RussianRoulette)
		SHADER_PARAMETER(uint32, TraceReflectionRays)
		SHADER_PARAMETER(uint32, MaxLocalLightCandidateSamples)
	END_SHADER_PARAMETER_STRUCT()

	class FDebugMode : SHADER_PERMUTATION_BOOL("DEBUG_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FLumenHardwareRayTracingShaderBase::FBasePermutationDomain, FDebugMode>;

	static Lumen::EThreadGroupShape GetThreadGroupShape()
	{
		return Lumen::EThreadGroupShape::Tile2D;
	}

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);

		if (PermutationVector.Get<FDebugMode>() && !ShaderPrint::IsSupported(Parameters.Platform))
		{
			return false;
		}

		return LumenWorldCache::ShouldCompileShaders(Parameters.Platform)
			&& FLumenHardwareRayTracingShaderBase::ShouldCompilePermutation(Parameters, ShaderDispatchType, /*bSupportsSimplifiedMaterialMode*/ true);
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

		// Shadow rays and the last path segment are traced inline from the RayGen shader
		OutEnvironment.SetDefine(TEXT("LUMEN_HARDWARE_INLINE_RAYTRACING"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_InlineRayTracing);

		FPermutationDomain PermutationVector(Parameters.PermutationId);
		if (PermutationVector.Get<FDebugMode>())
		{
			ShaderPrint::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		}
	}

	static ERayTracingPayloadType GetRayTracingPayloadType(const int32 PermutationId)
	{
		return ERayTracingPayloadType::RayTracingMaterial;
	}
};

IMPLEMENT_LUMEN_WORLD_CACHE_RAYGEN_RAYTRACING_SHADER(FLumenWorldCacheTracePaths)

IMPLEMENT_GLOBAL_SHADER(FLumenWorldCacheTracePathsRGS, "/Engine/Private/Lumen/LumenWorldCacheTracePaths.usf", "LumenWorldCacheTracePathsRGS", SF_RayGen);

class FLumenWorldCacheTraceLastBounce : public FLumenHardwareRayTracingShaderBase
{
	DECLARE_LUMEN_RAYTRACING_SHADER(FLumenWorldCacheTraceLastBounce)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenHardwareRayTracingShaderBase::FSharedParameters, SharedParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenWorldCacheUpdateParameters, UpdateParameters)
	END_SHADER_PARAMETER_STRUCT()

	class FDebugMode : SHADER_PERMUTATION_BOOL("DEBUG_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FLumenHardwareRayTracingShaderBase::FBasePermutationDomain, FDebugMode>;

	static Lumen::EThreadGroupShape GetThreadGroupShape()
	{
		return Lumen::EThreadGroupShape::Tile2D;
	}

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);

		if (PermutationVector.Get<FDebugMode>() && !ShaderPrint::IsSupported(Parameters.Platform))
		{
			return false;
		}

		return LumenWorldCache::ShouldCompileShaders(Parameters.Platform)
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

		FPermutationDomain PermutationVector(Parameters.PermutationId);
		if (PermutationVector.Get<FDebugMode>())
		{
			ShaderPrint::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		}
	}
};

IMPLEMENT_LUMEN_COMPUTE_RAYTRACING_SHADER(FLumenWorldCacheTraceLastBounce)

IMPLEMENT_GLOBAL_SHADER(FLumenWorldCacheTraceLastBounceCS, "/Engine/Private/Lumen/LumenWorldCacheTracePaths.usf", "LumenWorldCacheTraceLastBounceCS", SF_Compute);

void LumenWorldCache::PrepareHardwareRayTracing(const FViewInfo& View, TArray<FRHIRayTracingShader*>& OutRayGenShaders)
{
	if (LumenWorldCache::IsEnabled(*View.Family))
	{
		FLumenWorldCacheTracePathsRGS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FLumenWorldCacheTracePathsRGS::FDebugMode>(LumenWorldCache::IsDebugEnabled(View));
		TShaderRef<FLumenWorldCacheTracePathsRGS> RayGenerationShader = View.ShaderMap->GetShader<FLumenWorldCacheTracePathsRGS>(FLumenWorldCacheTracePathsRGS::MakePermutationVector(PermutationVector, View));
		OutRayGenShaders.Add(RayGenerationShader.GetRayTracingShader());
	}
}

#endif // RHI_RAYTRACING

static void InitLumenWorldCacheViewContext(FRDGBuilder& GraphBuilder, FViewInfo& View, ERDGPassFlags ComputePassFlags, FLumenWorldCacheViewContext& ViewContext)
{
	// Has to be pow2 as shader replaces modulo with a shift
	const uint32 MaxEntriesLog2 = FMath::Clamp(CVarLumenWorldCacheMaxEntriesLog2.GetValueOnRenderThread(), 1, 28);
	const uint32 MaxEntries = 1u << MaxEntriesLog2;
	const EPixelFormat HeaderFormat = LumenWorldCache::GetHeaderFormat();
	const EPixelFormat LightingDataFormat = Lumen::GetLightingDataFormat();

	ViewContext.View = &View;
	ViewContext.MaxEntries = MaxEntries;
	ViewContext.MaxEntriesLog2 = MaxEntriesLog2;
	// Clipmap spans 4 * CellDensity + 1 cells and is stored in 8 bits
	ViewContext.CellSize = 1.0f / FMath::Clamp(CVarLumenWorldCacheCellDensity.GetValueOnRenderThread(), 1.0f, 63.0f);
	ViewContext.CacheOrigin = -View.ViewMatrices.GetPreViewTranslation();
	ViewContext.LastUpdateCacheOrigin = ViewContext.CacheOrigin;

	// Snap camera position to the finest (LUMEN_WORLD_CACHE_KEY_MIN_CLIPMAP) grid coordinates
	{
		const double MinClipmapCellSize = double(1u << LUMEN_WORLD_CACHE_KEY_MIN_CLIPMAP) * ViewContext.CellSize;
		const FVector CameraPosition = -View.ViewMatrices.GetPreViewTranslation();

		const FVector CameraCellCoord(
			FMath::FloorToDouble(CameraPosition.X / MinClipmapCellSize),
			FMath::FloorToDouble(CameraPosition.Y / MinClipmapCellSize),
			FMath::FloorToDouble(CameraPosition.Z / MinClipmapCellSize));

		ViewContext.SnappedCameraPosition = CameraCellCoord * MinClipmapCellSize;
		ViewContext.SnappedCameraCellCoord = FIntVector(
			static_cast<int32>(static_cast<uint32>(static_cast<int64>(CameraCellCoord.X))),
			static_cast<int32>(static_cast<uint32>(static_cast<int64>(CameraCellCoord.Y))),
			static_cast<int32>(static_cast<uint32>(static_cast<int64>(CameraCellCoord.Z))));
	}

	if (View.ViewState
		&& !View.bCameraCut
		&& !View.bPrevTransformsReset)
	{
		const FLumenWorldCacheState& WorldCacheState = View.ViewState->Lumen.WorldCache;

		if (WorldCacheState.MaxEntries == MaxEntries
			&& WorldCacheState.LightingFormat == LightingDataFormat
			&& WorldCacheState.CellSize == ViewContext.CellSize
			&& WorldCacheState.HashTable
			&& WorldCacheState.Header
			&& WorldCacheState.Lighting
			&& WorldCacheState.Accumulation)
		{
			ViewContext.HashTable = GraphBuilder.RegisterExternalBuffer(WorldCacheState.HashTable);
			ViewContext.Header = GraphBuilder.RegisterExternalBuffer(WorldCacheState.Header);
			ViewContext.Lighting = GraphBuilder.RegisterExternalBuffer(WorldCacheState.Lighting);
			ViewContext.Accumulation = GraphBuilder.RegisterExternalBuffer(WorldCacheState.Accumulation);
			ViewContext.LastUpdateCacheOrigin = WorldCacheState.LastUpdateCacheOrigin;
			ViewContext.bFrozen = CVarLumenWorldCacheFreeze.GetValueOnRenderThread();
		}
	}

	bool bClear = false;

	// #lumen_todo: make it work with multiple views. Now only the first view will get a reset
	const int32 ResetEveryNthFrame = CVarLumenWorldCacheResetEveryNthFrame.GetValueOnRenderThread();
	if (GLumenWorldCacheReset != 0
		|| (ResetEveryNthFrame > 0 && (View.Family->FrameNumber % (uint32)ResetEveryNthFrame == 0)))
	{
		bClear = true;
		GLumenWorldCacheReset = 0;
	}

	if (!ViewContext.HashTable)
	{
		ViewContext.HashTable = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), MaxEntries), TEXT("Lumen.WorldCache.HashTable"));
		ViewContext.Header = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(GPixelFormats[HeaderFormat].BlockBytes, MaxEntries), TEXT("Lumen.WorldCache.Header"));
		ViewContext.Lighting = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(GPixelFormats[LightingDataFormat].BlockBytes, MaxEntries), TEXT("Lumen.WorldCache.Lighting"));
		ViewContext.Accumulation = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FUintVector4), MaxEntries), TEXT("Lumen.WorldCache.Accumulation"));
		bClear = true;
	}

	if (bClear)
	{
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(ViewContext.HashTable), 0, ComputePassFlags);
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(ViewContext.Header, HeaderFormat), 0, ComputePassFlags);
		AddClearUAVFloatPass(GraphBuilder, GraphBuilder.CreateUAV(ViewContext.Lighting, LightingDataFormat), 0.0f, ComputePassFlags);
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(ViewContext.Accumulation), 0, ComputePassFlags);

		// Empty cache gets refilled for one frame before freezing again
		ViewContext.bFrozen = false;
	}

	if (ViewContext.bFrozen)
	{
		// Keep clipmaps centered around the position where the cache was frozen, so that the camera can move around without changing entry keys
		ViewContext.CacheOrigin = ViewContext.LastUpdateCacheOrigin;
	}

	if (View.ViewState && !View.bStatePrevViewInfoIsReadOnly)
	{
		FLumenWorldCacheState& WorldCacheState = View.ViewState->Lumen.WorldCache;

		GraphBuilder.QueueBufferExtraction(ViewContext.HashTable, &WorldCacheState.HashTable);
		GraphBuilder.QueueBufferExtraction(ViewContext.Header, &WorldCacheState.Header);
		GraphBuilder.QueueBufferExtraction(ViewContext.Lighting, &WorldCacheState.Lighting);
		GraphBuilder.QueueBufferExtraction(ViewContext.Accumulation, &WorldCacheState.Accumulation);

		WorldCacheState.MaxEntries = MaxEntries;
		WorldCacheState.LightingFormat = LightingDataFormat;
		WorldCacheState.CellSize = ViewContext.CellSize;
		WorldCacheState.LastUpdateCacheOrigin = ViewContext.CacheOrigin;
	}
}

DECLARE_GPU_STAT(LumenWorldCache);

void FDeferredShadingSceneRenderer::RenderLumenWorldCache(
	FRDGBuilder& GraphBuilder,
	const FSceneTextures& SceneTextures,
	FLumenSceneFrameTemporaries& FrameTemporaries)
{
#if RHI_RAYTRACING
	if (!LumenWorldCache::IsEnabled(ViewFamily))
	{
		return;
	}

	const ERDGPassFlags ComputePassFlags = LumenWorldCache::UseAsyncCompute(ViewFamily) ? ERDGPassFlags::AsyncCompute : ERDGPassFlags::Compute;

	if (CVarLumenWorldCacheDebug.GetValueOnRenderThread())
	{
		// Takes effect from the next frame, as ShaderPrint resources are allocated at the start of the frame
		ShaderPrint::SetEnabled(true);
		ShaderPrint::RequestSpaceForLines(1024u);
	}

	RDG_EVENT_SCOPE_STAT(GraphBuilder, LumenWorldCache, "LumenWorldCache");

	check(FrameTemporaries.WorldCacheViewContexts.IsEmpty());
	FrameTemporaries.WorldCacheViewContexts.SetNum(Views.Num());

	for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
	{
		FViewInfo& View = Views[ViewIndex];
		if (GetViewPipelineState(View).DiffuseIndirectMethod != EDiffuseIndirectMethod::Lumen)
		{
			continue;
		}

		RDG_GPU_MASK_SCOPE(GraphBuilder, View.GPUMask);
		RDG_EVENT_SCOPE_CONDITIONAL(GraphBuilder, Views.Num() > 1, "View%d", ViewIndex);

		FLumenWorldCacheViewContext& ViewContext = FrameTemporaries.WorldCacheViewContexts[ViewIndex];
		InitLumenWorldCacheViewContext(GraphBuilder, View, ComputePassFlags, ViewContext);

		if (ViewContext.bFrozen)
		{
			continue;
		}

		const bool bDebug = LumenWorldCache::IsDebugEnabled(View);

		FLumenCardTracingParameters TracingParameters;
		GetLumenCardTracingParameters(GraphBuilder, View, ViewIndex, *Scene->GetLumenSceneData(View), FrameTemporaries, /*bSurfaceCacheFeedback*/ false, TracingParameters);
		TracingParameters.WorldCache.LumenWorldCacheHashTable = nullptr;
		TracingParameters.WorldCache.LumenWorldCacheHeader = nullptr;
		TracingParameters.WorldCache.LumenWorldCacheLighting = nullptr;

		const int32 PathDownsampleFactor = FMath::Clamp(CVarLumenWorldCachePathDownsampleFactor.GetValueOnRenderThread(), 1, 1024);
		const FIntPoint NumPathTiles = FIntPoint::DivideAndRoundUp(View.ViewRect.Size(), PathDownsampleFactor);
		const int32 MaxBounces = FMath::Clamp(CVarLumenWorldCacheMaxBounces.GetValueOnRenderThread(), 1, 32);

		// Path state between per bounce dispatches
		const FIntPoint PathStateBufferSize = FIntPoint::DivideAndRoundUp(SceneTextures.Config.Extent, PathDownsampleFactor);
		FRDGTextureRef PathStateRay = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(PathStateBufferSize, PF_R32G32B32A32_UINT, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("Lumen.WorldCache.PathStateRay"));
		FRDGTextureRef PathStateVertex = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(PathStateBufferSize, PF_R32_UINT, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("Lumen.WorldCache.PathStateVertex"));
		FRDGTextureRef PathStateThroughput = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(PathStateBufferSize, PF_FloatRGBA, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("Lumen.WorldCache.PathStateThroughput"));

		FLumenWorldCacheUpdateParameters UpdateParameters;
		UpdateParameters.RWLumenWorldCacheHashTable = GraphBuilder.CreateUAV(ViewContext.HashTable);
		UpdateParameters.RWLumenWorldCacheHeader = GraphBuilder.CreateUAV(ViewContext.Header, LumenWorldCache::GetHeaderFormat());
		UpdateParameters.RWLumenWorldCacheLighting = GraphBuilder.CreateUAV(ViewContext.Lighting, Lumen::GetLightingDataFormat());
		UpdateParameters.RWLumenWorldCacheAccumulation = GraphBuilder.CreateUAV(ViewContext.Accumulation);
		UpdateParameters.RWPathStateRay = GraphBuilder.CreateUAV(PathStateRay);
		UpdateParameters.RWPathStateVertex = GraphBuilder.CreateUAV(PathStateVertex);
		UpdateParameters.RWPathStateThroughput = GraphBuilder.CreateUAV(PathStateThroughput);
		UpdateParameters.LumenWorldCacheFrameIndex = StochasticLighting::GetStateFrameIndex(View.ViewState);
		UpdateParameters.LumenWorldCacheMaxRayIntensity = FMath::Max(CVarLumenWorldCacheMaxRayIntensity.GetValueOnRenderThread(), 0.0f);
		UpdateParameters.PathDownsampleFactor = PathDownsampleFactor;
		UpdateParameters.NumPathTiles = NumPathTiles;
		UpdateParameters.LumenWorldCacheMaxTraceDistance = Lumen::GetMaxTraceDistance(View);
		UpdateParameters.GBufferRayBias.X = CVarLumenWorldCacheGBufferRayBias.GetValueOnRenderThread();
		UpdateParameters.GBufferRayBias.Y = CVarLumenWorldCacheGBufferRayNormalBias.GetValueOnRenderThread();
		UpdateParameters.RayHitRayBias.X = CVarLumenWorldCacheRayHitRayBias.GetValueOnRenderThread();
		UpdateParameters.RayHitRayBias.Y = CVarLumenWorldCacheRayHitRayNormalBias.GetValueOnRenderThread();

		if (bDebug)
		{
			ShaderPrint::SetParameters(GraphBuilder, View.ShaderPrintData, UpdateParameters.ShaderPrintUniformBuffer);
		}

		const FSceneTextureParameters SceneTextureParameters = GetSceneTextureParameters(GraphBuilder, SceneTextures);

		// Trace path in order to update cache
		const int32 NumMaterialBounces = FMath::Max(MaxBounces - 1, 1);
		for (int32 BounceIndex = 0; BounceIndex < NumMaterialBounces; ++BounceIndex)
		{
			const EReflectionsMethod ReflectionsMethod = GetViewPipelineState(View).ReflectionsMethod;
			LumenReflections::FCompositeParameters ReflectionsCompositeParameters;
			LumenReflections::SetupCompositeParameters(View, ReflectionsMethod, ReflectionsCompositeParameters);

			TUniformBufferRef<FBlueNoise> BlueNoiseUniformBuffer = CreateUniformBufferImmediate(GetBlueNoiseGlobalParameters(), EUniformBufferUsage::UniformBuffer_SingleFrame);

			FLumenWorldCacheTracePaths::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenWorldCacheTracePaths::FParameters>();
			SetLumenHardwareRayTracingSharedParameters(GraphBuilder, SceneTextureParameters, View, TracingParameters, &PassParameters->SharedParameters);
			PassParameters->UpdateParameters = UpdateParameters;
			PassParameters->BounceIndex = BounceIndex;
			PassParameters->LumenWorldCacheMaxBounces = MaxBounces;
			PassParameters->ReflectionsCompositeParameters = ReflectionsCompositeParameters;
			PassParameters->BlueNoise = BlueNoiseUniformBuffer;
			PassParameters->RussianRoulette = CVarLumenWorldCacheRussianRoulette.GetValueOnRenderThread() ? 1 : 0;
			PassParameters->TraceReflectionRays = ReflectionsMethod == EReflectionsMethod::Lumen ? 1 : 0;
			PassParameters->MaxLocalLightCandidateSamples = FMath::Max(CVarLumenWorldCacheMaxLocalLightCandidateSamples.GetValueOnRenderThread(), 0);

			FLumenWorldCacheTracePaths::FPermutationDomain PermutationVector;
			PermutationVector.Set<FLumenWorldCacheTracePaths::FDebugMode>(bDebug);

			FLumenWorldCacheTracePathsRGS::AddLumenWorldCacheRayTracingDispatch(
				GraphBuilder,
				RDG_EVENT_NAME("TracePaths Bounce%d %dx%d", BounceIndex, NumPathTiles.X, NumPathTiles.Y),
				View,
				PermutationVector,
				PassParameters,
				NumPathTiles,
				ComputePassFlags);
		}

		// Last bounce only traces indirect ray and samples last frame's World Cache at the hit point
		if (MaxBounces > 1)
		{
			FLumenWorldCacheTraceLastBounce::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenWorldCacheTraceLastBounce::FParameters>();
			SetLumenHardwareRayTracingSharedParameters(GraphBuilder, SceneTextureParameters, View, TracingParameters, &PassParameters->SharedParameters);
			PassParameters->UpdateParameters = UpdateParameters;

			FLumenWorldCacheTraceLastBounce::FPermutationDomain PermutationVector;
			PermutationVector.Set<FLumenWorldCacheTraceLastBounce::FDebugMode>(bDebug);

			FLumenWorldCacheTraceLastBounceCS::AddLumenRayTracingDispatch(
				GraphBuilder,
				RDG_EVENT_NAME("TracePaths LastBounce %dx%d", NumPathTiles.X, NumPathTiles.Y),
				View,
				PermutationVector,
				PassParameters,
				FComputeShaderUtils::GetGroupCount(NumPathTiles, FLumenWorldCacheTraceLastBounceCS::GetThreadGroupSize(View.GetShaderPlatform())),
				ComputePassFlags);
		}

		FRDGBufferRef DebugStats = nullptr;

		if (bDebug)
		{
			DebugStats = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), 16), TEXT("Lumen.WorldCache.DebugStats"));
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(DebugStats), 0, ComputePassFlags);
		}

		// Evicts old entries and updates new lighting based on the accumulated data
		{
			FLumenWorldCacheUpdateCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenWorldCacheUpdateCS::FParameters>();
			PassParameters->View = View.ViewUniformBuffer;
			PassParameters->UpdateParameters = UpdateParameters;
			PassParameters->LumenWorldCacheMaxEntries = ViewContext.MaxEntries;
			PassParameters->LumenWorldCacheHashToIndexShift = 32 - ViewContext.MaxEntriesLog2;
			PassParameters->MaxFramesUnused = FMath::Clamp(CVarLumenWorldCacheMaxFramesUnused.GetValueOnRenderThread(), 1, 255);
			PassParameters->LumenWorldCacheMaxFramesAccumulated = FMath::Clamp(CVarLumenWorldCacheMaxFramesAccumulated.GetValueOnRenderThread(), 1.0f, 255.0f);
			PassParameters->LumenWorldCacheCellSize = ViewContext.CellSize;
			PassParameters->LumenWorldCacheSnappedCameraCellCoord = ViewContext.SnappedCameraCellCoord;
			PassParameters->LumenWorldCacheSnappedCameraTranslatedWorldPosition = FVector3f(ViewContext.SnappedCameraPosition + View.ViewMatrices.GetPreViewTranslation());
			PassParameters->LumenWorldCacheSnappedCameraRelativePosition = FVector3f(ViewContext.CacheOrigin - ViewContext.SnappedCameraPosition);
			PassParameters->LumenWorldCacheSnappedCameraRelativePrevPosition = FVector3f(ViewContext.LastUpdateCacheOrigin - ViewContext.SnappedCameraPosition);
			PassParameters->LumenWorldCachePreExposure = Lumen::GetCachedLightingPreExposure();
			PassParameters->LumenWorldCacheOneOverPreExposure = 1.0f / Lumen::GetCachedLightingPreExposure();
			PassParameters->LumenWorldCacheQuantizationError = Lumen::GetLightingQuantizationError();
			PassParameters->RWDebugStats = DebugStats ? GraphBuilder.CreateUAV(DebugStats) : nullptr;

			FLumenWorldCacheUpdateCS::FPermutationDomain PermutationVector;
			PermutationVector.Set<FLumenWorldCacheUpdateCS::FDebugMode>(bDebug);
			TShaderMapRef<FLumenWorldCacheUpdateCS> ComputeShader(View.ShaderMap, PermutationVector);

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("Update"),
				ComputePassFlags,
				ComputeShader,
				PassParameters,
				FComputeShaderUtils::GetGroupCountWrapped(ViewContext.MaxEntries, FLumenWorldCacheUpdateCS::ThreadGroupSize));
		}

		if (bDebug)
		{
			FLumenWorldCacheDebugStatsCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenWorldCacheDebugStatsCS::FParameters>();
			ShaderPrint::SetParameters(GraphBuilder, View.ShaderPrintData, PassParameters->ShaderPrintUniformBuffer);
			PassParameters->DebugStats = GraphBuilder.CreateSRV(DebugStats);
			PassParameters->LumenWorldCacheMaxEntries = ViewContext.MaxEntries;
			PassParameters->NumPaths = NumPathTiles.X * NumPathTiles.Y;
			PassParameters->LumenWorldCacheMaxBounces = MaxBounces;

			TShaderMapRef<FLumenWorldCacheDebugStatsCS> ComputeShader(View.ShaderMap);

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("DebugStats"),
				ComputePassFlags,
				ComputeShader,
				PassParameters,
				FIntVector(1, 1, 1));
		}
	}
#endif // RHI_RAYTRACING
}
