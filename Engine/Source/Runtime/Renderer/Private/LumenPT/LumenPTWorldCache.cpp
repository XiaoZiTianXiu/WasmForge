// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LumenPTWorldCache.h"
#include "LumenPT.h"
#include "LumenPTInternal.h"
#include "Lumen/Lumen.h"
#include "ScenePrivate.h"
#include "SceneRendering.h"
#include "SceneViewState.h"
#include "RenderGraphUtils.h"
#include "SystemTextures.h"
#include "Nanite/NaniteRayTracing.h"

static TAutoConsoleVariable<bool> CVarLumenPTWorldCache(
	TEXT("r.LumenPT.WorldCache"),
	true,
	TEXT("Whether to use LumenPT world-space cache."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTWorldCacheMark(
	TEXT("r.LumenPT.WorldCache.Mark"),
	true,
	TEXT("Whether to mark world cache cells. Useful for debugging."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTWorldCacheFreeze(
	TEXT("r.LumenPT.WorldCache.Freeze"),
	false,
	TEXT("Whether to freeze world cache update. Useful for debugging."),
	ECVF_RenderThreadSafe
);

int32 GLumenPTWorldCacheReset = 0;
static FAutoConsoleVariableRef  CVarLumenPTWorldCacheReset(
	TEXT("r.LumenPT.WorldCache.Reset"),
	GLumenPTWorldCacheReset,
	TEXT("Whether to reset world cache. Useful for debugging."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTWorldCacheCellSizeScale(
	TEXT("r.LumenPT.WorldCache.CellSizeScale"),
	20.0f,
	TEXT("Scale of the cell size in world space. Higher values reduce world cache artifacts but require more memory and make it slower to update."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTWorldCacheDirectLighting(
	TEXT("r.LumenPT.WorldCache.DirectLighting"),
	true,
	TEXT("Whether to compute direct lighting for world cache entries. Useful for debugging."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<bool> CVarLumenPTWorldCacheIndirectLighting(
	TEXT("r.LumenPT.WorldCache.IndirectLighting"),
	true,
	TEXT("Whether to compute indirect lighting for world cache entries. Useful for debugging."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenPTWorldCacheDebugMode(
	TEXT("r.LumenPT.WorldCache.DebugMode"),
	0,
	TEXT("Which rays to visualize for the selected world cache entry.\n")
	TEXT("0 - Visualize ray which spawned the selected cell\n")
	TEXT("1 - Visualize direct lighting rays\n")
	TEXT("2 - Visualize indirect lighting rays"),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarLumenPTWorldCacheMaxFramesAccumulated(
	TEXT("r.LumenPT.WorldCache.MaxFramesAccumulated"),
	12.0f,
	TEXT("Max history length when accumulating frames. Lower values have less ghosting and temporal lag, but more exhibit more noise."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarLumenPTWorldCacheMaxEntries(
	TEXT("r.LumenPT.WorldCache.MaxEntries"),
	1024,
	TEXT("Max number of entries multiplied by 1024."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

namespace LumenPTWorldCache
{
	bool IsEnabled(const FSceneViewFamily& ViewFamily)
	{
		return LumenPT::IsEnabledForIndirectLighting(ViewFamily) && CVarLumenPTWorldCache.GetValueOnRenderThread();
	}

	bool IsFrozen()
	{
		return CVarLumenPTWorldCacheFreeze.GetValueOnRenderThread();
	}
}

class FLumenPTWorldCacheUpdateCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FLumenPTWorldCacheUpdateCS)
	SHADER_USE_PARAMETER_STRUCT(FLumenPTWorldCacheUpdateCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTParameters, LumenPTParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTWorldCacheParameters, LumenPTWorldCacheParameters)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWLumenPTWorldCacheHashTable)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWLumenPTWorldCacheHeader)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWWorldCacheCompactedEntryList)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWWorldCacheCompactedEntryCount)
	END_SHADER_PARAMETER_STRUCT()

	static constexpr uint32 ThreadGroupSize = 64;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return LumenPT::ShouldCompileShaders(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), ThreadGroupSize);
	}
};

IMPLEMENT_GLOBAL_SHADER(FLumenPTWorldCacheUpdateCS, "/Engine/Private/LumenPT/LumenPTWorldCacheUpdate.usf", "LumenPTWorldCacheUpdateCS", SF_Compute);

class FLumenPTWorldCacheInitIndirectArgsCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FLumenPTWorldCacheInitIndirectArgsCS)
	SHADER_USE_PARAMETER_STRUCT(FLumenPTWorldCacheInitIndirectArgsCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, WorldCacheCompactedEntryCount)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWWorldCacheCompactedEntryIndirectArgs)
		SHADER_PARAMETER(uint32, OutputThreadGroupSize)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return LumenPT::ShouldCompileShaders(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	}
};

IMPLEMENT_GLOBAL_SHADER(FLumenPTWorldCacheInitIndirectArgsCS, "/Engine/Private/LumenPT/LumenPTWorldCacheUpdate.usf", "LumenPTWorldCacheInitIndirectArgsCS", SF_Compute);

#if RHI_RAYTRACING

class FLumenPTWorldCacheLighting : public FLumenHardwareRayTracingShaderBase
{
	DECLARE_LUMEN_RAYTRACING_SHADER(FLumenPTWorldCacheLighting)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTParameters, LumenPTParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTRayTracingParameters, RayTracingParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTWorldCacheParameters, LumenPTWorldCacheParameters)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LumenPTWorldCacheHashTable)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWLumenPTWorldCacheHeader)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, LumenPTWorldCacheData)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint2>, LumenPTWorldCacheMaterial)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float3>, RWLumenPTWorldCacheLighting)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, WorldCacheCompactedEntryList)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, WorldCacheCompactedEntryCount)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, WorldCacheSelectedEntry)
		SHADER_PARAMETER(float, MaxFramesAccumulated)
		SHADER_PARAMETER(uint32, bWorldCacheDirectLighting)
		SHADER_PARAMETER(uint32, bWorldCacheIndirectLighting)
		SHADER_PARAMETER(uint32, WorldCacheDebugMode)
		RDG_BUFFER_ACCESS(HardwareRayTracingIndirectArgs, ERHIAccess::IndirectArgs | ERHIAccess::SRVCompute)
	END_SHADER_PARAMETER_STRUCT()

	class FDebugMode : SHADER_PERMUTATION_BOOL("DEBUG_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FLumenHardwareRayTracingShaderBase::FBasePermutationDomain, FDebugMode>;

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

IMPLEMENT_LUMEN_PT_COMPUTE_RAYTRACING_SHADER(FLumenPTWorldCacheLighting)

IMPLEMENT_GLOBAL_SHADER(FLumenPTWorldCacheLightingCS, "/Engine/Private/LumenPT/LumenPTWorldCacheLighting.usf", "LumenPTWorldCacheLightingCS", SF_Compute);

class FLumenPTWorldCacheSampleMaterial : public FLumenHardwareRayTracingShaderBase
{
	DECLARE_LUMEN_RAYTRACING_SHADER(FLumenPTWorldCacheSampleMaterial)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTParameters, LumenPTParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTRayTracingParameters, RayTracingParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTWorldCacheParameters, LumenPTWorldCacheParameters)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LumenPTWorldCacheHashTable)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LumenPTWorldCacheHeader)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, LumenPTWorldCacheData)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint2>, RWLumenPTWorldCacheMaterial)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float3>, LumenPTWorldCacheLighting)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, WorldCacheCompactedEntryList)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, WorldCacheCompactedEntryCount)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, WorldCacheSelectedEntry)
		RDG_BUFFER_ACCESS(HardwareRayTracingIndirectArgs, ERHIAccess::IndirectArgs | ERHIAccess::SRVCompute)
	END_SHADER_PARAMETER_STRUCT()

	class FDebugMode : SHADER_PERMUTATION_BOOL("DEBUG_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FLumenHardwareRayTracingShaderBase::FBasePermutationDomain, FDebugMode>;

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

IMPLEMENT_LUMEN_PT_RAYGEN_RAYTRACING_SHADER(FLumenPTWorldCacheSampleMaterial)

IMPLEMENT_GLOBAL_SHADER(FLumenPTWorldCacheSampleMaterialRGS, "/Engine/Private/LumenPT/LumenPTWorldCacheSampleMaterial.usf", "LumenPTWorldCacheSampleMaterialRGS", SF_RayGen);

class FLumenPTWorldCacheVisualize : public FLumenHardwareRayTracingShaderBase
{
	DECLARE_LUMEN_RAYTRACING_SHADER(FLumenPTWorldCacheVisualize)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTRayTracingParameters, RayTracingParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTParameters, LumenPTParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTWorldCacheParameters, LumenPTWorldCacheParameters)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LumenPTWorldCacheHashTable)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LumenPTWorldCacheHeader)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, LumenPTWorldCacheData)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint2>, LumenPTWorldCacheMaterial)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float3>, LumenPTWorldCacheLighting)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, LumenPTWorldCacheDebugData)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, WorldCacheCompactedEntryCount)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWWorldCacheSelectedEntry)
		SHADER_PARAMETER(uint32, WorldCacheDebugMode)
	END_SHADER_PARAMETER_STRUCT()

	using FPermutationDomain = TShaderPermutationDomain<FLumenHardwareRayTracingShaderBase::FBasePermutationDomain>;

	static FPermutationDomain RemapPermutation(FPermutationDomain PermutationVector)
	{
		return PermutationVector;
	}

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType)
	{
		return LumenPT::ShouldCompileShaders(Parameters.Platform)
			&& FLumenHardwareRayTracingShaderBase::ShouldCompilePermutation(Parameters, ShaderDispatchType);
	}

	static EShaderPermutationPrecacheRequest ShouldPrecachePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return EShaderPermutationPrecacheRequest::NotPrecached;
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType, FShaderCompilerEnvironment& OutEnvironment)
	{
		FLumenHardwareRayTracingShaderBase::ModifyCompilationEnvironment(Parameters, ShaderDispatchType, Lumen::ESurfaceCacheSampling::AlwaysResidentPagesWithoutFeedback, OutEnvironment);
		LumenPT::ModifyCompilationEnvironment(Parameters.Platform, OutEnvironment);

		// Enable ShaderPrint for debug drawing
		OutEnvironment.SetDefine(TEXT("DEBUG_MODE"), 1);
	}
};

IMPLEMENT_LUMEN_PT_COMPUTE_RAYTRACING_SHADER(FLumenPTWorldCacheVisualize)

IMPLEMENT_GLOBAL_SHADER(FLumenPTWorldCacheVisualizeCS, "/Engine/Private/LumenPT/LumenPTWorldCacheVisualize.usf", "LumenPTWorldCacheVisualizeCS", SF_Compute);

void LumenPTWorldCache::PrepareHardwareRayTracing(const FViewInfo& View, TArray<FRHIRayTracingShader*>& OutRayGenShaders)
{
	if (LumenPTWorldCache::IsEnabled(*View.Family))
	{
		FLumenPTWorldCacheSampleMaterialRGS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FLumenPTWorldCacheSampleMaterialRGS::FDebugMode>(LumenPT::IsDebugEnabled());
		PermutationVector = FLumenPTWorldCacheSampleMaterialRGS::MakePermutationVector(PermutationVector, View);
		PermutationVector = FLumenPTWorldCacheSampleMaterialRGS::RemapPermutation(PermutationVector);

		TShaderRef<FLumenPTWorldCacheSampleMaterialRGS> RayGenerationShader = View.ShaderMap->GetShader<FLumenPTWorldCacheSampleMaterialRGS>(PermutationVector);
		OutRayGenShaders.Add(RayGenerationShader.GetRayTracingShader());
	}
}

#endif // RHI_RAYTRACING

void LumenPTWorldCache::InitFrameTemporaries(
	FRDGBuilder& GraphBuilder,
	FViewInfo& View,
	FLumenPTViewContext& ViewContext,
	ERDGPassFlags ComputePassFlags)
{
	uint32 MaxCacheEntries = 0;
	uint32 MaxCacheDebugEntries = 0;
	const EPixelFormat LightingDataFormat = LumenPT::GetLightingDataFormat();
	FVector3d UpdateOrigin = View.ViewMatrices.GetViewOrigin();

	FRDGBufferRef WorldCacheHashTable = nullptr;
	FRDGBufferRef WorldCacheHeader = nullptr;
	FRDGBufferRef WorldCacheData = nullptr;
	FRDGBufferRef WorldCacheMaterial = nullptr;
	FRDGBufferRef WorldCacheLighting = nullptr;
	FRDGBufferRef WorldCacheDebugData = nullptr;

	if (LumenPTWorldCache::IsEnabled(*View.Family))
	{
		MaxCacheEntries = FMath::Clamp(CVarLumenPTWorldCacheMaxEntries.GetValueOnRenderThread(), 1, 256 * 1024) * 1024;

		if (LumenPT::IsDebugEnabled())
		{
			MaxCacheDebugEntries = MaxCacheEntries;
		}

		if (View.ViewState
			&& !View.bCameraCut
			&& !View.bPrevTransformsReset)
		{
			const FLumenPTWorldCacheState& WorldCacheViewState = View.ViewState->LumenPT.WorldCache;

			if (WorldCacheViewState.MaxCacheEntries == MaxCacheEntries
				&& WorldCacheViewState.CacheLightingFormat == LightingDataFormat
				&& WorldCacheViewState.CacheHashTable
				&& WorldCacheViewState.CacheHeader
				&& WorldCacheViewState.CacheData
				&& WorldCacheViewState.CacheMaterial
				&& WorldCacheViewState.CacheLighting)
			{
				WorldCacheHashTable = GraphBuilder.RegisterExternalBuffer(WorldCacheViewState.CacheHashTable);
				WorldCacheHeader = GraphBuilder.RegisterExternalBuffer(WorldCacheViewState.CacheHeader);
				WorldCacheData = GraphBuilder.RegisterExternalBuffer(WorldCacheViewState.CacheData);
				WorldCacheMaterial = GraphBuilder.RegisterExternalBuffer(WorldCacheViewState.CacheMaterial);
				WorldCacheLighting = GraphBuilder.RegisterExternalBuffer(WorldCacheViewState.CacheLighting);

				if (WorldCacheViewState.CacheDebugData)
				{
					WorldCacheDebugData = GraphBuilder.RegisterExternalBuffer(WorldCacheViewState.CacheDebugData);
				}
			}

			if (LumenPTWorldCache::IsFrozen())
			{
				UpdateOrigin = WorldCacheViewState.UpdateOrigin;
			}
		}
	}

	bool bClearHashTable = false;

	// #LUMEN_PT_TODO: make it work with multiple views. Now only first view will get a reset
	if (GLumenPTWorldCacheReset != 0)
	{
		bClearHashTable = true;
		GLumenPTWorldCacheReset = 0;
	}

	if (!WorldCacheHashTable)
	{
		const uint32 NumCacheEntriesToAlloc = FMath::Max(MaxCacheEntries, 1u);

		WorldCacheHashTable = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), NumCacheEntriesToAlloc), TEXT("LumenPT.WorldCacheHashTable"));
		WorldCacheHeader = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), NumCacheEntriesToAlloc), TEXT("LumenPT.WorldCacheHeader"));
		WorldCacheData = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FUintVector4), NumCacheEntriesToAlloc), TEXT("LumenPT.WorldCacheData"));
		WorldCacheMaterial = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FUintVector2), NumCacheEntriesToAlloc), TEXT("LumenPT.WorldCacheMaterial"));
		WorldCacheLighting = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(GPixelFormats[LightingDataFormat].BlockBytes, NumCacheEntriesToAlloc), TEXT("LumenPT.WorldCacheLighting"));
		bClearHashTable = true;
	}

	if (bClearHashTable)
	{
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheHashTable), 0, ComputePassFlags);
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheHeader), 0, ComputePassFlags);
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheData), 0, ComputePassFlags);
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheMaterial), 0, ComputePassFlags);
		AddClearUAVFloatPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheLighting, LightingDataFormat), 0.0f, ComputePassFlags);
	}

	bool bClearDebugData = false;

	if (!WorldCacheDebugData)
	{
		const uint32 NumCacheEntriesToAlloc = FMath::Max(MaxCacheDebugEntries, 1u);

		WorldCacheDebugData = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FUintVector4), NumCacheEntriesToAlloc), TEXT("LumenPT.WorldCacheDebugData"));
		bClearDebugData = true;
	}

	if (bClearDebugData || bClearHashTable)
	{
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheDebugData), 0, ComputePassFlags);
	}

	FLumenPTWorldCacheParameters& WorldCacheParameters = ViewContext.WorldCacheParameters;
	{
		const float WorldCacheCellSizeScale = FMath::Clamp(CVarLumenPTWorldCacheCellSizeScale.GetValueOnRenderThread(), 1.0f, 1024.0f);

		WorldCacheParameters.WorldCacheMaxEntries = MaxCacheEntries;
		WorldCacheParameters.WorldCacheDebugMaxEntries = MaxCacheDebugEntries;
		WorldCacheParameters.WorldCacheDebugOriginOffset = LumenPTWorldCache::IsFrozen() ? FVector3f(View.ViewMatrices.GetViewOrigin() - UpdateOrigin) : FVector3f(0.0f, 0.0f, 0.0f);
		WorldCacheParameters.OneOverWorldCacheCellSizeScale = 1.0f / WorldCacheCellSizeScale;
		WorldCacheParameters.bLumenPTWorldCacheMark = !LumenPTWorldCache::IsFrozen() && CVarLumenPTWorldCacheMark.GetValueOnRenderThread() ? 1 : 0;
	}

	ViewContext.WorldCacheHashTable = WorldCacheHashTable;
	ViewContext.WorldCacheHeader = WorldCacheHeader;
	ViewContext.WorldCacheData = WorldCacheData;
	ViewContext.WorldCacheMaterial = WorldCacheMaterial;
	ViewContext.WorldCacheLighting = WorldCacheLighting;
	ViewContext.WorldCacheDebugData = WorldCacheDebugData;
	ViewContext.WorldCacheLightingFormat = LightingDataFormat;

	if (View.ViewState && !View.bStatePrevViewInfoIsReadOnly)
	{
		FLumenPTWorldCacheState& WorldCacheViewState = View.ViewState->LumenPT.WorldCache;

		if (MaxCacheEntries > 0 && WorldCacheHashTable)
		{
			GraphBuilder.QueueBufferExtraction(WorldCacheHashTable, &WorldCacheViewState.CacheHashTable);
			GraphBuilder.QueueBufferExtraction(WorldCacheHeader, &WorldCacheViewState.CacheHeader);
			GraphBuilder.QueueBufferExtraction(WorldCacheData, &WorldCacheViewState.CacheData);
			GraphBuilder.QueueBufferExtraction(WorldCacheMaterial, &WorldCacheViewState.CacheMaterial);
			GraphBuilder.QueueBufferExtraction(WorldCacheLighting, &WorldCacheViewState.CacheLighting);

			WorldCacheViewState.MaxCacheEntries = MaxCacheEntries;
			WorldCacheViewState.CacheLightingFormat = LightingDataFormat;
			WorldCacheViewState.UpdateOrigin = UpdateOrigin;
		}
		else
		{
			WorldCacheViewState.CacheHashTable = nullptr;
			WorldCacheViewState.CacheHeader = nullptr;
			WorldCacheViewState.CacheData = nullptr;
			WorldCacheViewState.CacheMaterial = nullptr;
			WorldCacheViewState.CacheLighting = nullptr;

			WorldCacheViewState.MaxCacheEntries = 0;
			WorldCacheViewState.UpdateOrigin = FVector3d(0.0, 0.0, 0.0);
		}

		if (MaxCacheDebugEntries > 0 && WorldCacheDebugData)
		{
			GraphBuilder.QueueBufferExtraction(WorldCacheDebugData, &WorldCacheViewState.CacheDebugData);
		}
		else
		{
			WorldCacheViewState.CacheDebugData = nullptr;
		}
	}
}

void LumenPTWorldCache::Update(
	FRDGBuilder& GraphBuilder,
	FViewInfo& View,
	FLumenPTViewContext& ViewContext,
	ERDGPassFlags ComputePassFlags)
{
#if RHI_RAYTRACING
	if (!LumenPTWorldCache::IsEnabled(*View.Family))
	{
		return;
	}


	RDG_EVENT_SCOPE(GraphBuilder, "WorldCache");

	// Compacted list of active hash table entries
	FRDGBufferRef WorldCacheCompactedEntryList = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), ViewContext.WorldCacheParameters.WorldCacheMaxEntries), TEXT("LumenPT.WorldCacheCompactedEntryList"));
	FRDGBufferRef WorldCacheCompactedEntryCount = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), 1), TEXT("LumenPT.WorldCacheCompactedEntryCount"));
	FRDGBufferRef WorldCacheCompactedEntryIndirectArgs = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateIndirectDesc(4), TEXT("LumenPT.WorldCacheCompactedEntryIndirectArgs"));

	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheCompactedEntryCount), 0, ComputePassFlags);

	if (LumenPTWorldCache::IsFrozen())
	{
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheCompactedEntryList), 0, ComputePassFlags);
	}
	else
	{
		FLumenPTWorldCacheUpdateCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTWorldCacheUpdateCS::FParameters>();
		PassParameters->LumenPTParameters = ViewContext.LumenPTParameters;

		// World cache
		PassParameters->LumenPTWorldCacheParameters = ViewContext.WorldCacheParameters;
		PassParameters->RWLumenPTWorldCacheHashTable = GraphBuilder.CreateUAV(ViewContext.WorldCacheHashTable);
		PassParameters->RWLumenPTWorldCacheHeader = GraphBuilder.CreateUAV(ViewContext.WorldCacheHeader);

		PassParameters->RWWorldCacheCompactedEntryList = GraphBuilder.CreateUAV(WorldCacheCompactedEntryList);
		PassParameters->RWWorldCacheCompactedEntryCount = GraphBuilder.CreateUAV(WorldCacheCompactedEntryCount);

		TShaderMapRef<FLumenPTWorldCacheUpdateCS> ComputeShader(View.ShaderMap);

		FComputeShaderUtils::AddPass(
			GraphBuilder,
			RDG_EVENT_NAME("WorldCacheUpdate"),
			ComputePassFlags,
			ComputeShader,
			PassParameters,
			FComputeShaderUtils::GetGroupCountWrapped(ViewContext.WorldCacheParameters.WorldCacheMaxEntries, FLumenPTWorldCacheUpdateCS::ThreadGroupSize));
	}

	{
		FLumenPTWorldCacheInitIndirectArgsCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTWorldCacheInitIndirectArgsCS::FParameters>();
		PassParameters->WorldCacheCompactedEntryCount = GraphBuilder.CreateSRV(WorldCacheCompactedEntryCount);
		PassParameters->RWWorldCacheCompactedEntryIndirectArgs = GraphBuilder.CreateUAV(WorldCacheCompactedEntryIndirectArgs, PF_R32_UINT);
		PassParameters->OutputThreadGroupSize = FLumenPTWorldCacheLightingCS::GetThreadGroupSize(View.GetShaderPlatform()).X;

		TShaderMapRef<FLumenPTWorldCacheInitIndirectArgsCS> ComputeShader(View.ShaderMap);

		FComputeShaderUtils::AddPass(
			GraphBuilder,
			RDG_EVENT_NAME("WorldCacheInitIndirectArgs"),
			ComputePassFlags,
			ComputeShader,
			PassParameters,
			FIntVector(1, 1, 1));
	}

	FLumenPTRayTracingParameters RayTracingParameters;
	LumenPT::SetRayTracingParameters(GraphBuilder, View, RayTracingParameters);

	// Selected table entry for debugging
	FRDGBufferRef WorldCacheSelectedEntry = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), 1), TEXT("LumenPT.WorldCacheSelectedEntry"));
	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(WorldCacheSelectedEntry), 0xFFFFFFFFu);

	if (LumenPT::IsDebugEnabled())
	{
		FLumenPTWorldCacheVisualize::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTWorldCacheVisualize::FParameters>();
		PassParameters->LumenPTParameters = ViewContext.LumenPTParameters;
		PassParameters->RayTracingParameters = RayTracingParameters;
		PassParameters->LumenPTWorldCacheParameters = ViewContext.WorldCacheParameters;

		PassParameters->LumenPTWorldCacheHashTable = GraphBuilder.CreateSRV(ViewContext.WorldCacheHashTable);
		PassParameters->LumenPTWorldCacheHeader = GraphBuilder.CreateSRV(ViewContext.WorldCacheHeader);
		PassParameters->LumenPTWorldCacheData = GraphBuilder.CreateSRV(ViewContext.WorldCacheData);
		PassParameters->LumenPTWorldCacheMaterial = GraphBuilder.CreateSRV(ViewContext.WorldCacheMaterial);
		PassParameters->LumenPTWorldCacheLighting = GraphBuilder.CreateSRV(ViewContext.WorldCacheLighting, ViewContext.WorldCacheLightingFormat);
		PassParameters->LumenPTWorldCacheDebugData = GraphBuilder.CreateSRV(ViewContext.WorldCacheDebugData);

		PassParameters->WorldCacheCompactedEntryCount = GraphBuilder.CreateSRV(WorldCacheCompactedEntryCount);
		PassParameters->RWWorldCacheSelectedEntry = GraphBuilder.CreateUAV(WorldCacheSelectedEntry);
		PassParameters->WorldCacheDebugMode = CVarLumenPTWorldCacheDebugMode.GetValueOnRenderThread();

		FLumenPTWorldCacheVisualize::FPermutationDomain PermutationVector;
		PermutationVector = FLumenPTWorldCacheVisualize::RemapPermutation(PermutationVector);

		// Visualize world cache cell under the mouse cursor
		FLumenPTWorldCacheVisualizeCS::AddLumenPTRayTracingDispatch(
			GraphBuilder,
			RDG_EVENT_NAME("WorldCacheVisualize"),
			View,
			PermutationVector,
			PassParameters,
			FIntVector(1, 1, 1),
			ERDGPassFlags::Compute);
	}

	{
		// #LUMEN_PT_TODO: one indirect arg setup shader
		FRDGBufferRef WorldCacheSampleMaterialIndirectArgs = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateIndirectDesc(4), TEXT("LumenPT.WorldCacheSampleMaterialIndirectArgs"));

		{
			FLumenPTWorldCacheInitIndirectArgsCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTWorldCacheInitIndirectArgsCS::FParameters>();
			PassParameters->WorldCacheCompactedEntryCount = GraphBuilder.CreateSRV(WorldCacheCompactedEntryCount);
			PassParameters->RWWorldCacheCompactedEntryIndirectArgs = GraphBuilder.CreateUAV(WorldCacheSampleMaterialIndirectArgs, PF_R32_UINT);
			PassParameters->OutputThreadGroupSize = 1;

			TShaderMapRef<FLumenPTWorldCacheInitIndirectArgsCS> ComputeShader(View.ShaderMap);

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("WorldCacheSampleMaterialInitIndirectArgs"),
				ComputePassFlags,
				ComputeShader,
				PassParameters,
				FIntVector(1, 1, 1));
		}

		{
			FLumenPTWorldCacheSampleMaterial::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTWorldCacheSampleMaterial::FParameters>();
			PassParameters->LumenPTParameters = ViewContext.LumenPTParameters;
			PassParameters->RayTracingParameters = RayTracingParameters;

			// World cache
			PassParameters->LumenPTWorldCacheParameters = ViewContext.WorldCacheParameters;
			PassParameters->LumenPTWorldCacheHashTable = GraphBuilder.CreateSRV(ViewContext.WorldCacheHashTable);
			PassParameters->LumenPTWorldCacheHeader = GraphBuilder.CreateSRV(ViewContext.WorldCacheHeader);
			PassParameters->LumenPTWorldCacheData = GraphBuilder.CreateSRV(ViewContext.WorldCacheData);
			PassParameters->RWLumenPTWorldCacheMaterial = GraphBuilder.CreateUAV(ViewContext.WorldCacheMaterial);
			PassParameters->LumenPTWorldCacheLighting = GraphBuilder.CreateSRV(ViewContext.WorldCacheLighting, ViewContext.WorldCacheLightingFormat);

			PassParameters->WorldCacheCompactedEntryList = GraphBuilder.CreateSRV(WorldCacheCompactedEntryList);
			PassParameters->WorldCacheCompactedEntryCount = GraphBuilder.CreateSRV(WorldCacheCompactedEntryCount);
			PassParameters->WorldCacheSelectedEntry = GraphBuilder.CreateSRV(WorldCacheSelectedEntry);
			PassParameters->HardwareRayTracingIndirectArgs = WorldCacheSampleMaterialIndirectArgs;

			FLumenPTWorldCacheSampleMaterial::FPermutationDomain PermutationVector;
			PermutationVector.Set<FLumenPTWorldCacheSampleMaterial::FDebugMode>(LumenPT::IsDebugEnabled());
			PermutationVector = FLumenPTWorldCacheSampleMaterial::RemapPermutation(PermutationVector);

			FLumenPTWorldCacheSampleMaterialRGS::AddLumenPTRayTracingDispatchIndirect(
				GraphBuilder,
				RDG_EVENT_NAME("WorldCacheSampleMaterial"),
				View,
				PermutationVector,
				PassParameters,
				PassParameters->HardwareRayTracingIndirectArgs,
				0,
				ComputePassFlags);
		}
	}

	{
		FLumenPTWorldCacheLighting::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTWorldCacheLighting::FParameters>();
		PassParameters->LumenPTParameters = ViewContext.LumenPTParameters;
		PassParameters->RayTracingParameters = RayTracingParameters;

		// World cache
		PassParameters->LumenPTWorldCacheParameters = ViewContext.WorldCacheParameters;
		PassParameters->LumenPTWorldCacheHashTable = GraphBuilder.CreateSRV(ViewContext.WorldCacheHashTable);
		PassParameters->RWLumenPTWorldCacheHeader = GraphBuilder.CreateUAV(ViewContext.WorldCacheHeader);
		PassParameters->LumenPTWorldCacheData = GraphBuilder.CreateSRV(ViewContext.WorldCacheData);
		PassParameters->LumenPTWorldCacheMaterial = GraphBuilder.CreateSRV(ViewContext.WorldCacheMaterial);
		PassParameters->RWLumenPTWorldCacheLighting = GraphBuilder.CreateUAV(ViewContext.WorldCacheLighting, ViewContext.WorldCacheLightingFormat);

		PassParameters->WorldCacheCompactedEntryList = GraphBuilder.CreateSRV(WorldCacheCompactedEntryList);
		PassParameters->WorldCacheCompactedEntryCount = GraphBuilder.CreateSRV(WorldCacheCompactedEntryCount);
		PassParameters->WorldCacheSelectedEntry = GraphBuilder.CreateSRV(WorldCacheSelectedEntry);
		PassParameters->MaxFramesAccumulated = FMath::Max(CVarLumenPTWorldCacheMaxFramesAccumulated.GetValueOnRenderThread(), 1.0f);
		PassParameters->bWorldCacheDirectLighting = CVarLumenPTWorldCacheDirectLighting.GetValueOnRenderThread() ? 1 : 0;
		PassParameters->bWorldCacheIndirectLighting = CVarLumenPTWorldCacheIndirectLighting.GetValueOnRenderThread() ? 1 : 0;
		PassParameters->WorldCacheDebugMode = CVarLumenPTWorldCacheDebugMode.GetValueOnRenderThread();
		PassParameters->HardwareRayTracingIndirectArgs = WorldCacheCompactedEntryIndirectArgs;

		FLumenPTWorldCacheLighting::FPermutationDomain PermutationVector;
		PermutationVector.Set<FLumenPTWorldCacheLighting::FDebugMode>(LumenPT::IsDebugEnabled());
		PermutationVector = FLumenPTWorldCacheLighting::RemapPermutation(PermutationVector);

		FLumenPTWorldCacheLightingCS::AddLumenPTRayTracingDispatchIndirect(
			GraphBuilder,
			RDG_EVENT_NAME("WorldCacheLighting"),
			View,
			PermutationVector,
			PassParameters,
			PassParameters->HardwareRayTracingIndirectArgs,
			0,
			ComputePassFlags);
	}
#endif // RHI_RAYTRACING
}