// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RayTracing.h"

#if RHI_RAYTRACING

#include <type_traits>
#include "CoreMinimal.h"
#include "Async/Fundamental/Scheduler.h"
#include "Async/Fundamental/Task.h"
#include "Async/ParallelFor.h"
#include "Containers/ArrayView.h"
#include "Containers/ChunkedArray.h"
#include "Containers/SetUtilities.h"
#include "Containers/SparseSet.h"
#include "ContentStreaming.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "DeferredShadingRendererTypes.h"
#include "DistanceFieldLightingShared.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Experimental/ConcurrentLinearAllocator.h"
#include "Experimental/Containers/SherwoodHashTable.h"
#include "GameTime.h"
#include "GlobalRenderResources.h"
#include "GPUScene.h"
#include "HAL/IConsoleManager.h"
#include "HitProxies.h"
#include "Logging/LogMacros.h"
#include "Lumen/LumenHardwareRayTracingCommon.h"
#include "Materials/MaterialRenderProxy.h"
#include "Math/Color.h"
#include "MeshBatch.h"
#include "MeshPassProcessor.h"
#include "Misc/App.h"
#include "Misc/LargeWorldCoordinates.h"
#include "MultiGPU.h"
#include "Nanite/NaniteRayTracing.h"
#include "PrimitiveSceneInfo.h"
#include "PrimitiveSceneProxy.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RayTracing/RayTracingSceneExtension.h"
#include "RayTracing/RayTracingInstanceMask.h"
#include "RayTracing/RayTracingMaterialHitShaders.h"
#include "RayTracing/RaytracingOptions.h"
#include "RayTracing/RayTracingScene.h"
#include "RayTracing/RayTracingShadows.h"
#include "RayTracingDynamicGeometryUpdateManager.h"
#include "RayTracingGeometry.h"
#include "RayTracingGeometryInstance.h"
#include "RayTracingGeometryManagerInterface.h"
#include "RayTracingGeometryManagerTypes.h"
#include "RayTracingInstance.h"
#include "RayTracingMeshDrawCommands.h"
#include "RenderCommandTag.h"
#include "RenderCore.h"
#include "RendererInterface.h"
#include "RenderGraphBuilder.h"
#include "Rendering/NaniteCoarseMeshStreamingManager.h"
#include "Rendering/NaniteInterface.h"
#include "Rendering/RayTracingGeometryManager.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "RHICommandList.h"
#include "RHIContext.h"
#include "RHIPipeline.h"
#include "RHIResources.h"
#include "RHIShaderBindingLayout.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneRendering.h"
#include "SceneView.h"
#include "Shader.h"
#include "ShaderParameterMacros.h"
#include "ShowFlags.h"
#include "Stats/Stats.h"
#include "StereoRendering.h"
#include "Tasks/Pipe.h"
#include "Tasks/Task.h"
#include "SceneViewState.h"
#include "ScenePrivate.h"

bool GRayTracingDynamicInstances = true;
static FAutoConsoleVariableRef CVarRayTracingDynamicInstances(
	TEXT("r.RayTracing.DynamicInstances"),
	GRayTracingDynamicInstances,
	TEXT("Where to include dynamic instances in the ray tracing scene."),
	ECVF_RenderThreadSafe
);

static int32 GParallelGatherDynamicRayTracingInstancesNumTasks = 4;
static FAutoConsoleVariableRef CVarParallelGatherDynamicRayTracingInstancesNumTasks(
	TEXT("r.RayTracing.DynamicInstances.Parallel.NumTasks"),
	GParallelGatherDynamicRayTracingInstancesNumTasks,
	TEXT("Controls the number of gather dynamic ray tracing instances tasks to run asynchronously."),
	ECVF_RenderThreadSafe
);

inline uint32 GetNumDynamicRayTracingInstancesContexts()
{
	if (!IsParallelGatherDynamicRayTracingInstancesEnabled())
	{
		return 1;
	}

	return FMath::Clamp<int32>(GParallelGatherDynamicRayTracingInstancesNumTasks, 1, LowLevelTasks::FScheduler::Get().GetNumWorkers());
}

static int32 GRayTracingParallelMeshBatchSetup = 1;
static FAutoConsoleVariableRef CRayTracingParallelMeshBatchSetup(
	TEXT("r.RayTracing.ParallelMeshBatchSetup"),
	GRayTracingParallelMeshBatchSetup,
	TEXT("Whether to setup ray tracing materials via parallel jobs."),
	ECVF_RenderThreadSafe);

static int32 GRayTracingParallelMeshBatchSize = 1024;
static FAutoConsoleVariableRef CRayTracingParallelMeshBatchSize(
	TEXT("r.RayTracing.ParallelMeshBatchSize"),
	GRayTracingParallelMeshBatchSize,
	TEXT("Batch size for ray tracing materials parallel jobs."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarRayTracingDynamicGeometryLastRenderTimeUpdateDistance(
	TEXT("r.RayTracing.DynamicGeometryLastRenderTimeUpdateDistance"),
	5000.0f,
	TEXT("Dynamic geometries within this distance will have their LastRenderTime updated, so that visibility based ticking (like skeletal mesh) can work when the component is not directly visible in the view (but reflected)."));

static TAutoConsoleVariable<int32> CVarRayTracingAutoInstance(
	TEXT("r.RayTracing.AutoInstance"),
	1,
	TEXT("Whether to auto instance static meshes\n"),
	ECVF_RenderThreadSafe
);

static int32 GRayTracingExcludeTranslucent = 0;
static FAutoConsoleVariableRef CRayTracingExcludeTranslucent(
	TEXT("r.RayTracing.ExcludeTranslucent"),
	GRayTracingExcludeTranslucent,
	TEXT("A toggle that modifies the inclusion of translucent objects in the ray tracing scene. This setting is ignored for the Path Tracer.\n")
	TEXT(" 0: Translucent objects included in the ray tracing scene (default)\n")
	TEXT(" 1: Translucent objects excluded from the ray tracing scene"),
	ECVF_RenderThreadSafe);

static int32 GRayTracingExcludeSky = 1;
static FAutoConsoleVariableRef CRayTracingExcludeSky(
	TEXT("r.RayTracing.ExcludeSky"),
	GRayTracingExcludeSky,
	TEXT("A toggle that controls inclusion of sky geometry in the ray tracing scene (excluding sky can make ray tracing faster). This setting is ignored for the Path Tracer.\n")
	TEXT(" 0: Sky objects included in the ray tracing scene\n")
	TEXT(" 1: Sky objects excluded from the ray tracing scene (default)"),
	ECVF_RenderThreadSafe);

static int32 GRayTracingExcludeDecals = 0;
static FAutoConsoleVariableRef CRayTracingExcludeDecals(
	TEXT("r.RayTracing.ExcludeDecals"),
	GRayTracingExcludeDecals,
	TEXT("A toggle that modifies the inclusion of decals in the ray tracing BVH.\n")
	TEXT(" 0: Decals included in the ray tracing BVH (default)\n")
	TEXT(" 1: Decals excluded from the ray tracing BVH"),
	ECVF_RenderThreadSafe);

static int32 GRayTracingDebugDisableTriangleCull = 0;
static FAutoConsoleVariableRef CVarRayTracingDebugDisableTriangleCull(
	TEXT("r.RayTracing.DebugDisableTriangleCull"),
	GRayTracingDebugDisableTriangleCull,
	TEXT("Forces all ray tracing geometry instances to be double-sided by disabling back-face culling. This is useful for debugging and profiling. (default = 0)")
);

static int32 GRayTracingDebugForceOpaque = 0;
static FAutoConsoleVariableRef CVarRayTracingDebugForceOpaque(
	TEXT("r.RayTracing.DebugForceOpaque"),
	GRayTracingDebugForceOpaque,
	TEXT("Forces all ray tracing geometry instances to be opaque, effectively disabling any-hit shaders. This is useful for debugging and profiling. (default = 0)")
);

static int32 GRayTracingParallelPrimitiveGather = 1;
static FAutoConsoleVariableRef CVarRayTracingParallelPrimitiveGather(
	TEXT("r.RayTracing.ParallelPrimitiveGather"),
	GRayTracingParallelPrimitiveGather,
	TEXT("Whether to gather primitives relevant to ray tracing using parallel loops. 0=disabled, 1=enabled (default)"),
	ECVF_RenderThreadSafe);

static bool bUpdateCachedRayTracingState = false;

static FAutoConsoleCommand UpdateCachedRayTracingStateCmd(
	TEXT("r.RayTracing.UpdateCachedState"),
	TEXT("Update cached ray tracing state (mesh commands and instances)."),
	FConsoleCommandDelegate::CreateStatic([] { bUpdateCachedRayTracingState = true; }));

static ERayTracingProxyType GActiveRayTracingProxyTypes = ERayTracingProxyType::All;

/**
 * The gather iterates packed primitive indices, while FRayTracingSceneExtension stores its per-primitive data by persistent primitive index.
 * Raw pointers are fetched once per task, since the lookup runs for every primitive visible in ray tracing.
 */
struct FPrimitiveRayTracingDataLookup
{
	const FPersistentPrimitiveIndex* RESTRICT PackedToPersistentIndexMap;
	const FRayTracingSceneExtension::FPrimitiveRayTracingData* RESTRICT PrimitiveRayTracingDatas;
	const ERayTracingPrimitiveFlags* RESTRICT PrimitiveRayTracingFlags;

	explicit FPrimitiveRayTracingDataLookup(const FScene& Scene)
	{
		const FRayTracingSceneExtension& RayTracingSceneExtension = Scene.GetExtension<FRayTracingSceneExtension>();
		PackedToPersistentIndexMap = Scene.PackedToPersistentIndexMap.GetData();
		PrimitiveRayTracingDatas = RayTracingSceneExtension.PrimitiveRayTracingDatas.GetData();
		PrimitiveRayTracingFlags = RayTracingSceneExtension.PrimitiveRayTracingFlags.GetData();
	}

	int32 GetPersistentIndex(int32 PackedIndex) const
	{
		return PackedToPersistentIndexMap[PackedIndex].Index;
	}
};

static void RefreshRayTracingInstancesSinkFunction()
{
	static const auto RayTracingStaticMeshesCVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.RayTracing.Geometry.StaticMeshes"));
	static const auto RayTracingISMCVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.RayTracing.Geometry.InstancedStaticMeshes"));
	static const auto RayTracingHISMCVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.RayTracing.Geometry.HierarchicalInstancedStaticMesh"));
	static const auto RayTracingLandscapeGrassCVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.RayTracing.Geometry.LandscapeGrass"));
	static const auto RayTracingNaniteProxiesCVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.RayTracing.Geometry.NaniteProxies"));

	static const auto RayTracingSkeletalMeshesCVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.RayTracing.Geometry.SkeletalMeshes"));
	static const auto RayTracingISKMCVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.RayTracing.Geometry.InstancedSkeletalMeshes"));

	static int32 CachedRayTracingStaticMeshes = RayTracingStaticMeshesCVar->GetValueOnGameThread();
	static int32 CachedRayTracingISM = RayTracingISMCVar->GetValueOnGameThread();
	static int32 CachedRayTracingHISM = RayTracingHISMCVar->GetValueOnGameThread();
	static int32 CachedRayTracingNaniteProxies = RayTracingNaniteProxiesCVar->GetValueOnGameThread();
	static int32 CachedRayTracingSkeletalMeshes = RayTracingSkeletalMeshesCVar->GetValueOnGameThread();	
	static int32 CachedRayTracingISKM = RayTracingISKMCVar->GetValueOnGameThread();
	static int32 CachedRayTracingLandscapeGrass = RayTracingLandscapeGrassCVar->GetValueOnGameThread();

	const int32 RayTracingStaticMeshes = RayTracingStaticMeshesCVar->GetValueOnGameThread();
	const int32 RayTracingISM = RayTracingISMCVar->GetValueOnGameThread();
	const int32 RayTracingHISM = RayTracingHISMCVar->GetValueOnGameThread();
	const int32 RayTracingNaniteProxies = RayTracingNaniteProxiesCVar->GetValueOnGameThread();
	const int32 RayTracingSkeletalMeshes = RayTracingSkeletalMeshesCVar->GetValueOnGameThread();
	const int32 RayTracingISKM = RayTracingISKMCVar->GetValueOnGameThread();
	const int32 RayTracingLandscapeGrass = RayTracingLandscapeGrassCVar->GetValueOnGameThread();

	if (RayTracingStaticMeshes != CachedRayTracingStaticMeshes
		|| RayTracingISM != CachedRayTracingISM
		|| RayTracingHISM != CachedRayTracingHISM
		|| RayTracingNaniteProxies != CachedRayTracingNaniteProxies
		|| RayTracingSkeletalMeshes != CachedRayTracingSkeletalMeshes
		|| RayTracingISKM != CachedRayTracingISKM
		|| RayTracingLandscapeGrass != CachedRayTracingLandscapeGrass)
	{		
		bool bRequireUpdateCachedRayTracingState = false;
		ERayTracingProxyType NewActiveRayTracingProxyTypes = ERayTracingProxyType::None;
		auto CheckValue = [&bRequireUpdateCachedRayTracingState, &NewActiveRayTracingProxyTypes](int32& CachedValue, int32 NewValue, ERayTracingProxyType ProxyType)
			{
				if ((CachedValue > 0) != (NewValue > 0))
				{
					bRequireUpdateCachedRayTracingState = true;
				}

				if (NewValue == 1)
				{
					EnumAddFlags(NewActiveRayTracingProxyTypes, ProxyType);
				}

				CachedValue = NewValue;
			};

		CheckValue(CachedRayTracingStaticMeshes, RayTracingStaticMeshes, ERayTracingProxyType::StaticMesh);
		CheckValue(CachedRayTracingISM, RayTracingISM, ERayTracingProxyType::InstancedStaticMesh);
		CheckValue(CachedRayTracingHISM, RayTracingHISM, ERayTracingProxyType::HierarchicalInstancedStaticMesh);
		CheckValue(CachedRayTracingNaniteProxies, RayTracingNaniteProxies, ERayTracingProxyType::NaniteProxy);
		CheckValue(CachedRayTracingSkeletalMeshes, RayTracingSkeletalMeshes, ERayTracingProxyType::SkeletalMesh);
		CheckValue(CachedRayTracingISKM, RayTracingISKM, ERayTracingProxyType::InstanceSkeletalMesh);
		CheckValue(CachedRayTracingLandscapeGrass, RayTracingLandscapeGrass, ERayTracingProxyType::LandscapeGrass);
		
		ENQUEUE_RENDER_COMMAND(RefreshRayTracingInstancesCmd)(
			[bRequireUpdateCachedRayTracingState, NewActiveRayTracingProxyTypes](FRHICommandListImmediate&)
			{
				GActiveRayTracingProxyTypes = NewActiveRayTracingProxyTypes;
				bUpdateCachedRayTracingState |= bRequireUpdateCachedRayTracingState;
			}
		);
	}
}

static FAutoConsoleVariableSink CVarRefreshRayTracingInstancesSink(FConsoleCommandDelegate::CreateStatic(&RefreshRayTracingInstancesSinkFunction));

extern bool IsRayTracingVisualizeOpaqueOnly();

namespace RayTracing
{
	// Configure ray tracing scene options based on currently enabled features and their needs
	FSceneOptions::FSceneOptions(
		const FScene& Scene,
		const FViewFamilyInfo& ViewFamily,
		const FViewInfo& View,
		EDiffuseIndirectMethod DiffuseIndirectMethod,
		EReflectionsMethod ReflectionsMethod)
	{
		bTranslucentGeometry = false;

		LumenHardwareRayTracing::SetRayTracingSceneOptions(View, DiffuseIndirectMethod, ReflectionsMethod, *this);
		RayTracingShadows::SetRayTracingSceneOptions(View.bHasRayTracingShadows, *this);

		if (ShouldRenderRayTracingTranslucency(View))
		{
			bTranslucentGeometry = true;
		}

		if (ViewFamily.EngineShowFlags.RayTracingDebug && !IsRayTracingVisualizeOpaqueOnly())
		{
			if (!bTranslucentGeometry)
			{
#if !UE_BUILD_SHIPPING
				GEngine->AddOnScreenDebugMessage(uint64(0x529F427D1), 1.f, FColor::Yellow, TEXT("Translucent geometry is only being included in ray tracing scene due to debug visualization mode."));
#endif
			}
			bTranslucentGeometry = true;
		}

		if (GRayTracingExcludeTranslucent != 0)
		{
			bTranslucentGeometry = false;
		}

        if (ViewFamily.EngineShowFlags.PathTracing)
		{
            // When path tracing, always include translucent geometry
			bTranslucentGeometry = true;
		}

		bIncludeSky = GRayTracingExcludeSky == 0 || ViewFamily.EngineShowFlags.PathTracing;

		bLightingChannelsUsingAHS = MegaLights::IsEnabled(ViewFamily) && MegaLights::IsUsingLightingChannels();
	}

	struct FRelevantCachedPrimitive
	{
		TConstArrayView<FRayTracingShaderBindingData> CachedShaderBindingData;
		int32 ShaderBindingDataId = INDEX_NONE;
		uint32 RayTracingInstanceIndex = UINT32_MAX;
#if DO_CHECK
		FRHIRayTracingGeometry* RayTracingGeometry = nullptr;
#endif
	};

	struct FRelevantPrimitive
	{
		const FRayTracingGeometry* RayTracingGeometry = nullptr;
		TConstArrayView<FRayTracingShaderBindingData> CachedShaderBindingDataBase;
		TConstArrayView<FRayTracingShaderBindingData> CachedShaderBindingDataDecal;
		FRayTracingCachedMeshCommandFlags CachedMeshCommandFlags;
		int32 PrimitiveIndex = -1;
		int32 InstanceContributionToHitGroupIndexBase = INDEX_NONE;
		int32 InstanceContributionToHitGroupIndexDecal = INDEX_NONE;
		uint8 LightingChannelMask : 3 = GetDefaultLightingChannelMask();
		uint8 bIsHairStrands : 1 = false;
		FRayTracingInstanceMaskAndFlags MaskAndFlags;

		bool HasSBTAllocation() const
		{
			return InstanceContributionToHitGroupIndexBase != INDEX_NONE || InstanceContributionToHitGroupIndexDecal != INDEX_NONE;
		}
	};

	/**
	 * Exact identity used to batch primitives into a single auto instance.
	 * Static SBT allocations are only shared when the full mesh commands match, so the SBT record indices identify the shader bindings
	 * without relying on the cached mesh command hash (which can collide).
	 */
	struct FAutoInstanceKey
	{
		const FRHIRayTracingGeometry* GeometryRHI = nullptr;
		int32 InstanceContributionToHitGroupIndexBase = INDEX_NONE;
		int32 InstanceContributionToHitGroupIndexDecal = INDEX_NONE;
		uint32 CachedMeshCommandFlagsData = 0;
		FRayTracingInstanceMaskAndFlags MaskAndFlags;
		uint8 LightingChannelMask = 0;
		bool bIsHairStrands = false;

		FAutoInstanceKey() = default;

		explicit FAutoInstanceKey(const FRelevantPrimitive& RelevantPrimitive)
			: GeometryRHI(RelevantPrimitive.RayTracingGeometry->GetRHI())
			, InstanceContributionToHitGroupIndexBase(RelevantPrimitive.InstanceContributionToHitGroupIndexBase)
			, InstanceContributionToHitGroupIndexDecal(RelevantPrimitive.InstanceContributionToHitGroupIndexDecal)
			, CachedMeshCommandFlagsData(RelevantPrimitive.CachedMeshCommandFlags.Data)
			, MaskAndFlags(RelevantPrimitive.MaskAndFlags)
			, LightingChannelMask(RelevantPrimitive.LightingChannelMask)
			, bIsHairStrands(RelevantPrimitive.bIsHairStrands != 0)
		{
		}

		bool operator==(const FAutoInstanceKey& Other) const
		{
			return GeometryRHI == Other.GeometryRHI
				&& InstanceContributionToHitGroupIndexBase == Other.InstanceContributionToHitGroupIndexBase
				&& InstanceContributionToHitGroupIndexDecal == Other.InstanceContributionToHitGroupIndexDecal
				&& CachedMeshCommandFlagsData == Other.CachedMeshCommandFlagsData
				&& MaskAndFlags.Mask == Other.MaskAndFlags.Mask
				&& MaskAndFlags.Flags == Other.MaskAndFlags.Flags
				&& LightingChannelMask == Other.LightingChannelMask
				&& bIsHairStrands == Other.bIsHairStrands;
		}

		friend uint32 GetTypeHash(const FAutoInstanceKey& Key)
		{
			uint32 Hash = GetTypeHash(Key.GeometryRHI);
			Hash = HashCombineFast(Hash, GetTypeHash(Key.InstanceContributionToHitGroupIndexBase));
			Hash = HashCombineFast(Hash, GetTypeHash(Key.InstanceContributionToHitGroupIndexDecal));
			Hash = HashCombineFast(Hash, Key.CachedMeshCommandFlagsData);

			const uint32 PackedMaskAndFlags = uint32(Key.MaskAndFlags.Mask)
				| (uint32(Key.MaskAndFlags.Flags) << 8)
				| (uint32(Key.LightingChannelMask) << 16)
				| (uint32(Key.bIsHairStrands) << 24);
			return HashCombineFast(Hash, PackedMaskAndFlags);
		}
	};

	struct FDynamicRayTracingPrimitive
	{
		int32 PrimitiveIndex;
		TRange<int32> InstancesRange;
		TRange<int32> GeometriesToUpdateRange;
	};

	struct FDynamicPrimitiveIndex
	{
		FDynamicPrimitiveIndex() = default;

		FDynamicPrimitiveIndex(int32 InIndex, uint8 InViewMask)
			: Index(InIndex)
			, ViewMask(InViewMask)
		{}

		uint32 Index : 24;
		uint32 ViewMask : 8;
	};

	class FDynamicPrimitiveIndexQueue
	{
	public:
		FDynamicPrimitiveIndexQueue(TArray<FDynamicPrimitiveIndex, SceneRenderingAllocator>&& InList)
			: List(InList)
		{
		}

		bool Pop(FDynamicPrimitiveIndex& PrimitiveIndex)
		{
			const int32 Index = NextIndex.fetch_add(1, std::memory_order_relaxed);
			if (Index < List.Num())
			{
				PrimitiveIndex = List[Index];
				return true;
			}
			return false;
		}

		int32 Num()
		{
			return List.Num();
		}

	private:
		TArray<FDynamicPrimitiveIndex, SceneRenderingAllocator> List;
		std::atomic_int32_t NextIndex = { 0 };
	};

	/**
	 * One dynamic ray tracing instance's worth of work. 
	 * - the render thread fills in the inputs and validates the instance;
	 * - the mesh batch task builds the ray tracing mesh commands and derives the instance mask and flags from them;
	 * - AddInstancesToScene consumes the result;
	 */
	struct FDynamicRayTracingInstanceWorkItem
	{
		const FPrimitiveSceneProxy* SceneProxy = nullptr;
		const FRHIRayTracingGeometry* RayTracingGeometry = nullptr;
		FRayTracingSBTAllocation* SBTAllocation = nullptr;
		TConstArrayView<FMeshBatch> MeshBatches;
		int32 ViewIndex = INDEX_NONE;
		bool bIsHairStrands : 1 = false;
		bool bDynamicRayTracingGeometry : 1 = false;

		// Instances that fail validation build no commands and are never added to the ray tracing scene.
		bool bValid : 1 = false;
		bool bEmitBindings : 1 = false;

		// Outputs generated by the mesh batch task.
		FDynamicRayTracingMeshCommandStorage* CommandStorage = nullptr;
		int32 BaseCommandIndex = INDEX_NONE;
		int32 NumCommands = 0;
		FRayTracingCachedMeshCommandFlags CommandFlags;
		FRayTracingInstanceMaskAndFlags MaskAndFlags;
	};

	class FDynamicRayTracingInstancesContext
	{
	public:
		FDynamicRayTracingInstancesContext(FScene& InScene, TArrayView<FViewInfo*> InViews, TConstArrayView<const FSceneOptions*> InViewSceneOptions, FSceneRenderingBulkObjectAllocator& InBulkAllocator);

		void GatherDynamicRayTracingInstances(FDynamicPrimitiveIndexQueue* PrimitiveIndexQueue);

		void GatherDynamicRayTracingInstances_RenderThread();

		void Finish(FRHICommandListImmediate& InRHICmdList);

		// Validates the gathered instances and kicks the tasks that build their ray tracing mesh commands.
		void KickMeshBatchTasks(int64 SharedBufferGenerationID);

		TConstArrayView<UE::Tasks::FTask> GetMeshBatchTasks() const
		{
			return MeshBatchTasks;
		}

		// Must run after KickMeshBatchTasks and GetMeshBatchTasks complete.
		void AddInstancesToScene(FRayTracingScene& RayTracingScene, FRayTracingShaderBindingTable& RayTracingSBT);

		// Must run after AddInstancesToScene.
		void EmitShaderBindings();

		void CollectRDGResources(FRDGBuilder& RDGBuilder);

		void SetRenderThreadDynamicPrimitives(TArray<FDynamicPrimitiveIndex, SceneRenderingAllocator>&& InDynamicPrimitives);

	private:

		void GatherDynamicRayTracingInstances_Internal(const FDynamicPrimitiveIndex& PrimitiveIndex);

		FScene& Scene;
		TArrayView<FViewInfo*> Views;
		TConstArrayView<const FSceneOptions*> ViewSceneOptions;
		FSceneRenderingBulkObjectAllocator& BulkAllocator;

		const bool bTrackReferencedGeometry;
		bool bAnyViewRequiresTranslucentGeometry;

		FRHICommandList* RHICmdList;
		FGlobalDynamicVertexBuffer DynamicVertexBuffer;
		FGlobalDynamicIndexBuffer DynamicIndexBuffer;

		FRayTracingInstanceCollector RayTracingInstanceCollector;

		TArray<FDynamicRayTracingPrimitive, SceneRenderingAllocator> DynamicRayTracingPrimitives;

		TArray<FDynamicPrimitiveIndex, SceneRenderingAllocator> RenderThreadDynamicPrimitives;

		// Indexed by the same index as RayTracingInstanceCollector.RayTracingInstances.
		// Sized once in KickMeshBatchTasks so that the tasks can safely hold views into it.
		TArray<FDynamicRayTracingInstanceWorkItem, SceneRenderingAllocator> WorkItems;

		TArray<UE::Tasks::FTask, TInlineAllocator<4>> MeshBatchTasks;
	};

	struct FGatherInstancesViewTaskData
	{
		FGatherInstancesViewTaskData(FScene& InScene, FViewInfo& InView, FSceneRenderingBulkObjectAllocator& InBulkAllocator, FSceneOptions InSceneOptions)
			: Scene(InScene)
			, View(InView)
			, SceneOptions(MoveTemp(InSceneOptions))
		{
			ActiveRayTracingProxyTypes = GActiveRayTracingProxyTypes;

			if (!View.Family->EngineShowFlags.StaticMeshes)
			{
				EnumRemoveFlags(ActiveRayTracingProxyTypes, ERayTracingProxyType::StaticMesh);
			}

			if (!View.Family->EngineShowFlags.SkeletalMeshes)
			{
				EnumRemoveFlags(ActiveRayTracingProxyTypes, ERayTracingProxyType::SkeletalMesh);
			}
		}

		FScene& Scene;
		FViewInfo& View;
		FSceneOptions SceneOptions;
		ERayTracingProxyType ActiveRayTracingProxyTypes;

		// Filtered lists of relevant primitives
		TArray<int32> StaticPrimitivesIndices;
		TArray<int32> DynamicPrimitivesIndices;

		TArray<FRelevantPrimitive> StaticPrimitives;
		TArray<FRelevantCachedPrimitive> CachedStaticPrimitives;

		TArray<const FPrimitiveSceneInfo*> VisibleNaniteRayTracingPrimitives;

		RayTracing::FGeometryGroupReferenceMask ReferencedGeometryGroups;

		// This task must complete before accessing StaticPrimitivesIndices/DynamicPrimitivesIndices.
		UE::Tasks::FTask GatherRelevantPrimitivesTask;

		// This task must complete before the logic in FinishGatherInstances.
		UE::Tasks::FTask FinalizeGatherRelevantPrimitivesTask;

		// This task must complete before accessing StaticPrimitives/CachedStaticPrimitives.
		UE::Tasks::FTask GatherRelevantStaticPrimitivesTask;

		int32 NumCachedStaticVisibleShaderBindings = 0; // TODO: Could remove this but it's used to Reserve

		uint8 LightingChannelAndMask = 0xFF;

#if DO_CHECK
		TArray<TSet<RayTracing::FGeometryGroupHandle>> ReferencedGeometryGroupsToCheck;
#endif
	};

	struct FGatherInstancesTaskData
	{
		UE_NONCOPYABLE(FGatherInstancesTaskData)

		FGatherInstancesTaskData(
			FSceneRenderingBulkObjectAllocator& InAllocator,
			FScene& InScene,
			uint32 NumViews)
			: Scene(InScene)
			, Allocator(InAllocator)
		{
			ViewTaskDatas.Reserve(NumViews);
			Views.Reserve(NumViews);
			ViewSceneOptions.Reserve(NumViews);
		}

		FScene& Scene;
		FSceneRenderingBulkObjectAllocator& Allocator;

		TArray<FGatherInstancesViewTaskData> ViewTaskDatas;
		TArray<FViewInfo*> Views;
		TArray<const FSceneOptions*> ViewSceneOptions;

		UE::Tasks::FPipe AddInstancesPipe{ UE_SOURCE_LOCATION };
		UE::Tasks::FPipe FinalizeGatherRelevantPrimitivesPipe{ UE_SOURCE_LOCATION };

		TArray<FDynamicRayTracingInstancesContext*> DynamicRayTracingInstancesContexts;

		// This task and GatherDynamicRayTracingInstancesContextTasks must complete before accessing DynamicRayTracingInstancesContext.
		UE::Tasks::FTask GatherDynamicRayTracingInstancesTask;
		TArray<UE::Tasks::FTask, SceneRenderingAllocator> GatherDynamicRayTracingInstancesContextTasks;

		UE::Tasks::FTaskEvent GatherDynamicRayTracingInstancesPrerequisites{ UE_SOURCE_LOCATION };
		bool bGatherDynamicRayTracingInstancesPrerequisitesTriggered = false;

		UE::Tasks::FTask DynamicShaderBindingsTask;

		UE::Tasks::FTask VisibleRayTracingShaderBindingsFinalizeTask;
		FRayTracingShaderBindingDataOneFrameArray VisibleShaderBindings;

#if DO_CHECK
		UE::Tasks::FTask ValidateGeometryGroupReferencesTask;
#endif

		// Indicates that this object has been fully produced (for validation)
		bool bValid = false;
	};

	FGatherInstancesTaskData* CreateGatherInstancesTaskData(
		FSceneRenderingBulkObjectAllocator& Allocator,
		FScene& Scene,
		uint32 NumViews)
	{
		return Allocator.Create<FGatherInstancesTaskData>(Allocator, Scene, NumViews);
	}

	void AddView(
		FGatherInstancesTaskData& TaskData,
		FViewInfo& View,
		EDiffuseIndirectMethod DiffuseIndirectMethod,
		EReflectionsMethod ReflectionsMethod)
	{
		if (IStereoRendering::IsStereoEyeView(View) && IStereoRendering::IsASecondaryView(View))
		{
			return;
		}

		const FViewFamilyInfo* ViewFamily = static_cast<const FViewFamilyInfo*>(View.Family);

		TaskData.ViewTaskDatas.Add(FGatherInstancesViewTaskData(TaskData.Scene, View, TaskData.Allocator, FSceneOptions(TaskData.Scene, *ViewFamily, View, DiffuseIndirectMethod, ReflectionsMethod)));
		TaskData.Views.Add(&View);
		TaskData.ViewSceneOptions.Add(&TaskData.ViewTaskDatas.Last().SceneOptions);
	}

	void OnRenderBegin(const FSceneRenderUpdateInputs& SceneUpdateInputs)
	{
		const ERayTracingType CurrentType = EnumHasAnyFlags(SceneUpdateInputs.CommonShowFlags, ESceneRenderCommonShowFlags::PathTracing) ? ERayTracingType::PathTracing : ERayTracingType::RayTracing;

		const bool bNaniteRayTracingModeChanged = Nanite::GRayTracingManager.CheckModeChanged();

		FScene& Scene = *SceneUpdateInputs.Scene;

		bool bAnyViewNeedsInstanceExtraDataBuffer = false;
		bool bAnyViewNeedsRayTracingInstanceDebugData = false;

		for (const FViewInfo* View : SceneUpdateInputs.Views)
		{
			bAnyViewNeedsInstanceExtraDataBuffer |= IsRayTracingInstanceOverlapEnabled(*View);
			bAnyViewNeedsRayTracingInstanceDebugData |= IsRayTracingInstanceDebugDataEnabled(*View);
		}

		if (Scene.RayTracingScene.SetInstanceExtraDataBufferEnabled(bAnyViewNeedsInstanceExtraDataBuffer))
		{
			bUpdateCachedRayTracingState = true;
		}

		if (Scene.RayTracingScene.SetInstanceDebugDataEnabled(bAnyViewNeedsRayTracingInstanceDebugData))
		{
			bUpdateCachedRayTracingState = true;
		}

		bool bAnyViewFamilyUsingRayTracingFeedback = false;

		for (const FViewFamilyInfo* ViewFamily : SceneUpdateInputs.ViewFamilies)
		{
			bAnyViewFamilyUsingRayTracingFeedback |= IsRayTracingFeedbackEnabled(*ViewFamily);
		}

		if (Scene.RayTracingScene.SetTracingFeedbackEnabled(bAnyViewFamilyUsingRayTracingFeedback))
		{
			bUpdateCachedRayTracingState = true;
		}

		if (CurrentType != Scene.CachedRayTracingMeshCommandsType
			|| bNaniteRayTracingModeChanged
			|| bUpdateCachedRayTracingState)
		{
			Scene.WaitForCacheRayTracingPrimitivesTask();

			// In some situations, we need to refresh the cached ray tracing mesh commands because they contain data about the currently bound shader. 
			// This operation is a bit expensive but only happens once as we transition between RT types which should be rare.

			// If any material has been updated process it before re-caching
			FMaterialRenderProxy::UpdateDeferredCachedUniformExpressions();

			Scene.CachedRayTracingMeshCommandsType = CurrentType;
			Scene.RefreshCachedRayTracingData();
			bUpdateCachedRayTracingState = false;
		}

		if (bNaniteRayTracingModeChanged)
		{
			Nanite::GRayTracingManager.OnModeChanged();

			for (FViewInfo* View : SceneUpdateInputs.Views)
			{
				if (View->ViewState != nullptr && !View->bIsOfflineRender)
				{
					// don't invalidate in the offline case because we only get one attempt at rendering each sample
					View->ViewState->PathTracingInvalidate();
				}
			}
		}
	}

	class FRaytracingShaderBindingLayout : public FShaderBindingLayoutContainer
	{
	public:
		static const FShaderBindingLayout& GetInstance(EBindingType BindingType)
		{
			static FRaytracingShaderBindingLayout Instance;
			return Instance.GetLayout(BindingType);
		}
	private:

		FRaytracingShaderBindingLayout()
		{
			// No special binding layout flags required
			EShaderBindingLayoutFlags ShaderBindingLayoutFlags = EShaderBindingLayoutFlags::None;

			// Add scene, view and nanite ray tracing as global/static uniform buffers
			TArray<FShaderParametersMetadata*> StaticUniformBuffers;
			StaticUniformBuffers.Add(FindUniformBufferStructByName(TEXT("Scene")));
			StaticUniformBuffers.Add(FindUniformBufferStructByName(TEXT("View")));
			StaticUniformBuffers.Add(FindUniformBufferStructByName(TEXT("NaniteRayTracing")));
			StaticUniformBuffers.Add(FindUniformBufferStructByName(TEXT("LumenHardwareRayTracingUniformBuffer")));

			BuildShaderBindingLayout(StaticUniformBuffers, ShaderBindingLayoutFlags, *this);
		}
	};

	const FShaderBindingLayout* GetShaderBindingLayout(EShaderPlatform ShaderPlatform)
	{
		if (RHIGetStaticShaderBindingLayoutSupport(ShaderPlatform) != ERHIStaticShaderBindingLayoutSupport::Unsupported)
		{
			// Should support bindless for raytracing at least
			// NOTE: checks disable checks because GConfig which is used to check 
			// runtime binding config can be modified in another thread at the same time
			//check(RHIGetRuntimeBindlessResourcesConfiguration(ShaderPlatform) != ERHIBindlessConfiguration::Disabled);
			//check(RHIGetRuntimeBindlessSamplersConfiguration(ShaderPlatform) != ERHIBindlessConfiguration::Disabled);

			// Retrieve the bindless shader binding table
			return &FRaytracingShaderBindingLayout::GetInstance(FShaderBindingLayoutContainer::EBindingType::Bindless);
		}

		// No binding table supported
		return nullptr;
	}

	TOptional<FScopedUniformBufferStaticBindings> BindStaticUniformBufferBindings(const FViewInfo& View, FRHIUniformBuffer* SceneUniformBuffer, FRHIUniformBuffer* NaniteRayTracingUniformBuffer, FRHICommandList& RHICmdList)
	{
		TOptional<FScopedUniformBufferStaticBindings> StaticUniformBufferScope;

		// Setup the static uniform buffers used by the RTPSO if enabled
		const FShaderBindingLayout* ShaderBindingLayout = GetShaderBindingLayout(View.GetShaderPlatform());
		if (ShaderBindingLayout)
		{
			FUniformBufferStaticBindings StaticUniformBuffers(&ShaderBindingLayout->RHILayout);
			StaticUniformBuffers.AddUniformBuffer(View.ViewUniformBuffer.GetReference());
			StaticUniformBuffers.AddUniformBuffer(SceneUniformBuffer);
			StaticUniformBuffers.AddUniformBuffer(NaniteRayTracingUniformBuffer);
			StaticUniformBuffers.AddUniformBuffer(View.LumenHardwareRayTracingUniformBuffer.GetReference());

			StaticUniformBufferScope.Emplace(RHICmdList, StaticUniformBuffers);
		}

		return StaticUniformBufferScope;
	}

	/**
	 * Builds the ray tracing mesh commands for a range of dynamic instances and derives each instance's mask and flags from the commands that were actually built.
	 * The shader bindings are emitted later by EmitShaderBindings, after dynamic SBT ranges are allocated by AddInstancesToScene.
	 */
	void BuildDynamicRayTracingMeshCommands(
		const FScene& Scene,
		TConstArrayView<const FViewInfo*> Views,
		FDynamicRayTracingMeshCommandStorage& CommandStorage,
		TArrayView<FDynamicRayTracingInstanceWorkItem> WorkItems)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(BuildDynamicRayTracingMeshCommands);

		for (FDynamicRayTracingInstanceWorkItem& WorkItem : WorkItems)
		{
			if (!WorkItem.bValid)
			{
				continue;
			}

			const FViewInfo* View = Views[WorkItem.ViewIndex];

			const int32 BaseCommandIndex = CommandStorage.Num();

			for (const FMeshBatch& MeshBatch : WorkItem.MeshBatches)
			{
				FDynamicRayTracingMeshCommandContext CommandContext(CommandStorage, MeshBatch.SegmentIndex);
				FRayTracingMeshProcessor RayTracingMeshProcessor(&CommandContext, &Scene, View, Scene.CachedRayTracingMeshCommandsType);
				RayTracingMeshProcessor.AddMeshBatch(MeshBatch, 1, WorkItem.SceneProxy);
			}

			WorkItem.CommandStorage = &CommandStorage;
			WorkItem.BaseCommandIndex = BaseCommandIndex;
			WorkItem.NumCommands = CommandStorage.Num() - BaseCommandIndex;

			for (int32 CommandIndex = 0; CommandIndex < WorkItem.NumCommands; ++CommandIndex)
			{
				CommandStorage[BaseCommandIndex + CommandIndex].UpdateFlags(WorkItem.CommandFlags);
			}

			const bool bNaniteRayTracing = false;
			WorkItem.MaskAndFlags = ComputeRayTracingInstanceMaskAndFlags(
				WorkItem.CommandFlags,
				bNaniteRayTracing,
				WorkItem.bIsHairStrands,
				*WorkItem.SceneProxy,
				Scene.CachedRayTracingMeshCommandsType);
		}
	}

	FDynamicRayTracingInstancesContext::FDynamicRayTracingInstancesContext(FScene& Scene, TArrayView<FViewInfo*> InViews, TConstArrayView<const FSceneOptions*> InViewSceneOptions, FSceneRenderingBulkObjectAllocator& InBulkAllocator)
		: Scene(Scene)
		, Views(InViews)
		, ViewSceneOptions(InViewSceneOptions)
		, BulkAllocator(InBulkAllocator)
		, bTrackReferencedGeometry(IsRayTracingUsingReferenceBasedResidency())
		, RHICmdList(new FRHICommandList(FRHIGPUMask::All()))
		, DynamicVertexBuffer(*RHICmdList)
		, DynamicIndexBuffer(*RHICmdList)
		, RayTracingInstanceCollector(Scene.GetFeatureLevel(), InBulkAllocator, bTrackReferencedGeometry)
	{
		RHICmdList->SwitchPipeline(ERHIPipeline::Graphics);

		RayTracingInstanceCollector.Start(
			*RHICmdList,
			DynamicVertexBuffer,
			DynamicIndexBuffer,
			FSceneRenderer::DynamicReadBufferForRayTracing
		);

		bAnyViewRequiresTranslucentGeometry = false;

		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ViewIndex++)
		{
			FViewInfo& View = *Views[ViewIndex];

			RayTracingInstanceCollector.AddViewMeshArrays(&View, &View.RayTracingDynamicPrimitiveCollector);

			bAnyViewRequiresTranslucentGeometry |= ViewSceneOptions[ViewIndex]->bTranslucentGeometry;
		}
	}

	void FDynamicRayTracingInstancesContext::GatherDynamicRayTracingInstances_Internal(const FDynamicPrimitiveIndex& PrimitiveIndex)
	{
		FPrimitiveSceneProxy* SceneProxy = Scene.PrimitiveSceneProxies[PrimitiveIndex.Index];

		RayTracingInstanceCollector.SetPrimitive(SceneProxy, FHitProxyId::InvisibleHitProxyId);
		RayTracingInstanceCollector.SetVisibilityMap(PrimitiveIndex.ViewMask);

		int32 BaseRayTracingInstance = RayTracingInstanceCollector.RayTracingInstances.Num();
		int32 BaseGeometryToUpdate = RayTracingInstanceCollector.RayTracingGeometriesToUpdate.Num();

		if (bAnyViewRequiresTranslucentGeometry || SceneProxy->IsOpaqueOrMasked())
		{
			SceneProxy->GetDynamicRayTracingInstances(RayTracingInstanceCollector);
		}

		FDynamicRayTracingPrimitive Tmp;
		Tmp.PrimitiveIndex = PrimitiveIndex.Index;
		Tmp.InstancesRange = TRange<int32>(BaseRayTracingInstance, RayTracingInstanceCollector.RayTracingInstances.Num());
		Tmp.GeometriesToUpdateRange = TRange<int32>(BaseGeometryToUpdate, RayTracingInstanceCollector.RayTracingGeometriesToUpdate.Num());

		DynamicRayTracingPrimitives.Add(MoveTemp(Tmp));
	}

	void FDynamicRayTracingInstancesContext::GatherDynamicRayTracingInstances(FDynamicPrimitiveIndexQueue* PrimitiveIndexQueue)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_GatherDynamicRayTracingInstances);

		check(IsParallelGatherDynamicRayTracingInstancesEnabled());

		// Reserve for worst case even though queue might be processed by multiple tasks
		DynamicRayTracingPrimitives.Reserve(DynamicRayTracingPrimitives.Num() + PrimitiveIndexQueue->Num());

		// TODO: Could filter primitives whose proxy supports ParallelGDRTI during GatherRayTracingRelevantPrimitives_Parallel

		FDynamicPrimitiveIndex PrimitiveIndex;
		while (PrimitiveIndexQueue->Pop(PrimitiveIndex))
		{
			FPrimitiveSceneProxy* SceneProxy = Scene.PrimitiveSceneProxies[PrimitiveIndex.Index];

			if (SceneProxy->SupportsParallelGDRTI())
			{
				GatherDynamicRayTracingInstances_Internal(PrimitiveIndex);
			}
			else
			{
				RenderThreadDynamicPrimitives.Add(PrimitiveIndex);
			}
		}
	}

	void FDynamicRayTracingInstancesContext::GatherDynamicRayTracingInstances_RenderThread()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_GatherDynamicRayTracingInstances_RenderThread);

		check(IsInRenderingThread());

		for (const FDynamicPrimitiveIndex& PrimitiveIndex : RenderThreadDynamicPrimitives)
		{
			GatherDynamicRayTracingInstances_Internal(PrimitiveIndex);
		}

		RenderThreadDynamicPrimitives.Empty();
	}

	void FDynamicRayTracingInstancesContext::SetRenderThreadDynamicPrimitives(TArray<FDynamicPrimitiveIndex, SceneRenderingAllocator>&& InDynamicPrimitives)
	{
		check(RenderThreadDynamicPrimitives.IsEmpty());

		RenderThreadDynamicPrimitives = MoveTemp(InDynamicPrimitives);
	}

	void FDynamicRayTracingInstancesContext::Finish(FRHICommandListImmediate& InRHICmdList)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_GatherDynamicRayTracingInstances_Finish);

		// TODO: Could process RayTracingGeometriesToUpdate in parallel thread after merging multiple tasks

		FRayTracingDynamicGeometryUpdateManager* DynamicGeometryUpdateManager = Scene.GetRayTracingDynamicGeometryUpdateManager();

		// Can't use RayTracingGeometriesToUpdate directly because need SceneProxy and PersistentPrimitiveIndex
		// TODO: Move those parameters into FRayTracingDynamicGeometryUpdateParams
		for (const FDynamicRayTracingPrimitive& DynamicRayTracingPrimitive : DynamicRayTracingPrimitives)
		{
			FPrimitiveSceneProxy* SceneProxy = Scene.PrimitiveSceneProxies[DynamicRayTracingPrimitive.PrimitiveIndex];
			FPrimitiveSceneInfo* SceneInfo = Scene.Primitives[DynamicRayTracingPrimitive.PrimitiveIndex];
			const FPersistentPrimitiveIndex PersistentPrimitiveIndex = SceneInfo->GetPersistentIndex();

			for (int32 Index = DynamicRayTracingPrimitive.GeometriesToUpdateRange.GetLowerBoundValue(); Index < DynamicRayTracingPrimitive.GeometriesToUpdateRange.GetUpperBoundValue(); ++Index)
			{
				FRayTracingInstanceCollector::FRayTracingDynamicGeometryUpdateRequest& UpdateRequest = RayTracingInstanceCollector.RayTracingGeometriesToUpdate[Index];

				const FViewInfo* View = Views[UpdateRequest.ViewIndex];

				uint32 PrimitiveId = PersistentPrimitiveIndex.Index;

				TConstArrayView<FMeshBatch> MeshBatches = UpdateRequest.Params.GetMeshBatches();
				if (MeshBatches.Num() > 0 && MeshBatches[0].Elements.Num() > 0 && MeshBatches[0].Elements[0].DynamicPrimitiveData != nullptr)
				{
					const int32 ViewDynamicPrimitiveId = View->RayTracingDynamicPrimitiveCollector.GetPrimitiveIdRange().GetLowerBoundValue();
					ensure(MeshBatches[0].Elements[0].DynamicPrimitiveIndex != INDEX_NONE);
					PrimitiveId = ViewDynamicPrimitiveId + MeshBatches[0].Elements[0].DynamicPrimitiveIndex;
				}
				
				DynamicGeometryUpdateManager->AddDynamicGeometryToUpdate(
					*RHICmdList,
					&Scene,
					View,
					SceneProxy,
					MoveTemp(UpdateRequest.Params),
					PrimitiveId
				);
			}
		}

		RayTracingInstanceCollector.RayTracingGeometriesToUpdate.Empty();

		if (bTrackReferencedGeometry)
		{
			// TODO: Could run in parallel thread if properly synchronized with static ray tracing instances tasks
			((FRayTracingGeometryManager*)GRayTracingGeometryManager)->AddReferencedGeometries(RayTracingInstanceCollector.ReferencedGeometries);
			((FRayTracingGeometryManager*)GRayTracingGeometryManager)->AddReferencedGeometryGroups(RayTracingInstanceCollector.ReferencedGeometryGroups);
			((FRayTracingGeometryManager*)GRayTracingGeometryManager)->AddReferencedGeometryGroupsForDynamicUpdate(RayTracingInstanceCollector.ReferencedGeometryGroupsForDynamicUpdate);

			RayTracingInstanceCollector.ReferencedGeometries.Empty();
			RayTracingInstanceCollector.ReferencedGeometryGroups.Reset();
			RayTracingInstanceCollector.ReferencedGeometryGroupsForDynamicUpdate.Reset();
		}
		else
		{
			check(RayTracingInstanceCollector.ReferencedGeometries.IsEmpty());
			check(!RayTracingInstanceCollector.ReferencedGeometryGroups.HasAnyReference());
			check(!RayTracingInstanceCollector.ReferencedGeometryGroupsForDynamicUpdate.HasAnyReference());
		}

		RayTracingInstanceCollector.Finish();

		DynamicVertexBuffer.Commit();
		DynamicIndexBuffer.Commit();
		RHICmdList->FinishRecording();

		InRHICmdList.QueueAsyncCommandListSubmit(RHICmdList);
	}

	void FDynamicRayTracingInstancesContext::CollectRDGResources(FRDGBuilder& RDGBuilder)
	{
		for (int32 ViewIndex = 0; ViewIndex < RayTracingInstanceCollector.RDGPooledBuffers.Num(); ++ViewIndex)
		{
			check(RayTracingInstanceCollector.Views[ViewIndex] == Views[ViewIndex]);

			const TSet<FRDGPooledBuffer*>& ViewRDGPooledBuffers = RayTracingInstanceCollector.RDGPooledBuffers[ViewIndex];

			FViewInfo& View = *Views[ViewIndex];

			for (FRDGPooledBuffer* PooledBuffer : ViewRDGPooledBuffers)
			{
				FRDGBufferRef RDGBuffer = RDGBuilder.RegisterExternalBuffer(PooledBuffer);
				View.DynamicRayTracingRDGBuffers.Add(RDGBuffer);
			}
		}
	}

	void FDynamicRayTracingInstancesContext::KickMeshBatchTasks(int64 SharedBufferGenerationID)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_KickDynamicMeshBatchTasks);

		check(IsInRenderingThread());
		check(WorkItems.IsEmpty());

		const int32 NumInstances = RayTracingInstanceCollector.RayTracingInstances.Num();

		if (NumInstances == 0)
		{
			return;
		}

		const bool bVertexBufferRequired = GRHIGlobals.RayTracing.SupportsShaders || GRHIGlobals.RayTracing.RequiresInlineRayTracingSBT;

		// Sized once up front so the tasks launched below can safely hold views into it.
		WorkItems.SetNum(NumInstances);

		for (const FDynamicRayTracingPrimitive& DynamicRayTracingPrimitive : DynamicRayTracingPrimitives)
		{
			const FPrimitiveSceneProxy* SceneProxy = Scene.PrimitiveSceneProxies[DynamicRayTracingPrimitive.PrimitiveIndex];

			for (int32 DynamicInstanceIndex = DynamicRayTracingPrimitive.InstancesRange.GetLowerBoundValue(); DynamicInstanceIndex < DynamicRayTracingPrimitive.InstancesRange.GetUpperBoundValue(); ++DynamicInstanceIndex)
			{
				const FRayTracingInstanceCollector::FRayTracingInstanceAndViewIndex& InstanceAndViewIndex = RayTracingInstanceCollector.RayTracingInstances[DynamicInstanceIndex];
				const FRayTracingInstance& Instance = InstanceAndViewIndex.Instance;

				const FRayTracingGeometry* Geometry = Instance.Geometry;
				const FRayTracingGeometryInitializer& GeometryInitializer = Geometry->GetInitializer();
				const int32 NumSegments = GeometryInitializer.Segments.Num();

				if (!ensureMsgf(!bVertexBufferRequired
					|| Geometry->DynamicGeometrySharedBufferGenerationID == FRayTracingGeometry::NonSharedVertexBuffers
					|| Geometry->DynamicGeometrySharedBufferGenerationID == SharedBufferGenerationID,
					TEXT("GenerationID %lld, but expected to be %lld or %lld. Geometry debug name: '%s'. ")
					TEXT("When shared vertex buffers are used, the contents is expected to be written every frame. ")
					TEXT("Possibly AddDynamicMeshBatchForGeometryUpdate() was not called for this geometry."),
					Geometry->DynamicGeometrySharedBufferGenerationID, SharedBufferGenerationID, FRayTracingGeometry::NonSharedVertexBuffers,
					*GeometryInitializer.DebugName.ToString()))
				{
					continue;
				}

				if (!ensureMsgf(!Geometry->IsEvicted(),
					TEXT("Dynamic ray tracing instance skipped because geometry '%s' is evicted."),
					*GeometryInitializer.DebugName.ToString()))
				{
					continue;
				}

				if (!ensureMsgf(!Geometry->HasPendingBuildRequest(),
					TEXT("Dynamic ray tracing instance skipped because geometry '%s' has a pending build request."),
					*GeometryInitializer.DebugName.ToString()))
				{
					continue;
				}

				const TConstArrayView<FMeshBatch> InstanceMaterials = Instance.GetMaterials();

				// Validate the material/segment counts
				if (!ensureMsgf(InstanceMaterials.Num() <= NumSegments,
					TEXT("Ray tracing material assignment validation failed for geometry '%s'. ")
					TEXT("Instance.GetMaterials().Num() = %d, GeometryInitializer.Segments.Num() = %d."),
					*GeometryInitializer.DebugName.ToString(), InstanceMaterials.Num(),
					NumSegments))
				{
					continue;
				}

				if (InstanceMaterials.IsEmpty())
				{
					// If the material list is empty, skip this instance altogether
					continue;
				}

				FDynamicRayTracingInstanceWorkItem& WorkItem = WorkItems[DynamicInstanceIndex];
				WorkItem.SceneProxy = SceneProxy;
				WorkItem.RayTracingGeometry = Geometry->GetRHI();
				WorkItem.MeshBatches = InstanceMaterials;
				WorkItem.ViewIndex = InstanceAndViewIndex.ViewIndex;
				WorkItem.bIsHairStrands = Instance.bIsHairStrands;
				WorkItem.bDynamicRayTracingGeometry = GeometryInitializer.bAllowUpdate;
				WorkItem.bValid = true;
			}
		}


		const bool bParallelMeshBatchSetup = GRayTracingParallelMeshBatchSetup && FApp::ShouldUseThreadingForPerformance();

		if (bParallelMeshBatchSetup)
		{
			// Chunk by mesh batch count so that tasks carry a comparable amount of work.
			// A chunk may span primitives and views: the mask and flags are computed per instance, so there is no need to keep a primitive together.
			const int32 MaxMeshBatchesPerTask = FMath::Max(GRayTracingParallelMeshBatchSize, 1);

			int32 ChunkStartIndex = 0;
			int32 ChunkNumMeshBatches = 0;

			auto LaunchChunk = [this, &ChunkStartIndex, &ChunkNumMeshBatches](int32 ChunkEndIndex)
				{
					if (ChunkNumMeshBatches > 0)
					{
						FDynamicRayTracingMeshCommandStorage* CommandStorage = BulkAllocator.Create<FDynamicRayTracingMeshCommandStorage>();

						MeshBatchTasks.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION,
							[&Scene = Scene, Views = Views, CommandStorage, WorkItems = MakeArrayView(WorkItems).Slice(ChunkStartIndex, ChunkEndIndex - ChunkStartIndex)]()
							{
								FTaskTagScope TaskTagScope(ETaskTag::EParallelRenderingThread);
								BuildDynamicRayTracingMeshCommands(Scene, Views, *CommandStorage, WorkItems);
							}, UE::Tasks::ETaskPriority::High));
					}

					ChunkStartIndex = ChunkEndIndex;
					ChunkNumMeshBatches = 0;
				};

			for (int32 InstanceIndex = 0; InstanceIndex < NumInstances; ++InstanceIndex)
			{
				ChunkNumMeshBatches += WorkItems[InstanceIndex].MeshBatches.Num();

				if (ChunkNumMeshBatches >= MaxMeshBatchesPerTask)
				{
					LaunchChunk(InstanceIndex + 1);
				}
			}

			LaunchChunk(NumInstances);
		}
		else
		{
			FDynamicRayTracingMeshCommandStorage* CommandStorage = BulkAllocator.Create<FDynamicRayTracingMeshCommandStorage>();
			BuildDynamicRayTracingMeshCommands(Scene, Views, *CommandStorage, WorkItems);
		}
	}

	void FDynamicRayTracingInstancesContext::AddInstancesToScene(FRayTracingScene& RayTracingScene, FRayTracingShaderBindingTable& RayTracingSBT)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_AddDynamicInstancesToScene);

		const float LastRenderTimeUpdateDistance = CVarRayTracingDynamicGeometryLastRenderTimeUpdateDistance.GetValueOnRenderThread();

		const FPrimitiveRayTracingDataLookup RayTracingData(Scene);

		for (const FDynamicRayTracingPrimitive& DynamicRayTracingPrimitive : DynamicRayTracingPrimitives)
		{
			const int32 PrimitiveIndex = DynamicRayTracingPrimitive.PrimitiveIndex;
			const int32 PersistentIndex = RayTracingData.GetPersistentIndex(PrimitiveIndex);
			const FPrimitiveSceneProxy* SceneProxy = Scene.PrimitiveSceneProxies[PrimitiveIndex];
			FPrimitiveSceneInfo* SceneInfo = Scene.Primitives[PrimitiveIndex];
			const FRayTracingSceneExtension::FPrimitiveRayTracingData& PrimitiveRayTracingData = RayTracingData.PrimitiveRayTracingDatas[PersistentIndex];

			if (DynamicRayTracingPrimitive.InstancesRange.Size<int32>() > 0)
			{
				for (int32 DynamicInstanceIndex = DynamicRayTracingPrimitive.InstancesRange.GetLowerBoundValue(); DynamicInstanceIndex < DynamicRayTracingPrimitive.InstancesRange.GetUpperBoundValue(); ++DynamicInstanceIndex)
				{
					FRayTracingInstanceCollector::FRayTracingInstanceAndViewIndex& InstanceAndViewIndex = RayTracingInstanceCollector.RayTracingInstances[DynamicInstanceIndex];
					FRayTracingInstance& Instance = InstanceAndViewIndex.Instance;
					FViewInfo& View = *Views[InstanceAndViewIndex.ViewIndex];

					const FRayTracingGeometry* Geometry = Instance.Geometry;

					((FRayTracingGeometryManager*)GRayTracingGeometryManager)->AddReferencedGeometry(Geometry);

					FDynamicRayTracingInstanceWorkItem& WorkItem = WorkItems[DynamicInstanceIndex];

					// Instances that failed validation in KickMeshBatchTasks built no commands.
					if (!WorkItem.bValid || WorkItem.NumCommands == 0)
					{
						continue;
					}

					const int32 ViewInstanceSceneDataOffset = View.RayTracingDynamicPrimitiveCollector.GetInstanceSceneDataOffset();

					const FRayTracingGeometryInitializer& GeometryInitializer = Geometry->GetInitializer();
					const int32 NumSegments = GeometryInitializer.Segments.Num();

					const TConstArrayView<FMeshBatch> InstanceMaterials = Instance.GetMaterials();

					if (!ViewSceneOptions[InstanceAndViewIndex.ViewIndex]->bTranslucentGeometry && IsInstanceMaskTranslucent(WorkItem.MaskAndFlags.Mask, WorkItem.bIsHairStrands, Scene.CachedRayTracingMeshCommandsType))
					{
						continue;
					}

					// TODO: Do we want to support dynamic instances in far field?
					const bool bNeedMainInstance = !WorkItem.CommandFlags.bAllSegmentsDecal;

					// if primitive has mixed decal and non-decal segments we need to have two ray tracing instances
					// one containing non-decal segments and the other with decal segments
					// masking of segments is done using "hidden" hitgroups
					// TODO: Debug Visualization to highlight primitives using this?
					const bool bNeedDecalInstance = WorkItem.CommandFlags.bAnySegmentsDecal && !ShouldExcludeDecals();

					if (ShouldExcludeDecals() && WorkItem.CommandFlags.bAllSegmentsDecal)
					{
						continue;
					}

					int32 InstanceSceneDataOffset = SceneInfo->GetInstanceSceneDataOffset();
					uint32 NumInstanceSceneDataEntries = SceneInfo->GetNumInstanceSceneDataEntries();

					if (InstanceMaterials.Num() > 0 && InstanceMaterials[0].Elements.Num() > 0 && InstanceMaterials[0].Elements[0].DynamicPrimitiveData != nullptr)
					{
						InstanceSceneDataOffset = ViewInstanceSceneDataOffset + InstanceMaterials[0].Elements[0].DynamicPrimitiveInstanceSceneDataOffset;
						NumInstanceSceneDataEntries = InstanceMaterials[0].Elements[0].NumInstances;
					}

					FRayTracingGeometryInstance RayTracingInstance;
					RayTracingInstance.GeometryRHI = Geometry->GetRHI();
					checkf(RayTracingInstance.GeometryRHI, TEXT("Ray tracing instance must have a valid geometry."));
					RayTracingInstance.DefaultUserData = InstanceSceneDataOffset;
					RayTracingInstance.bIncrementUserDataPerInstance = true;
					RayTracingInstance.LightingChannelMask = PrimitiveRayTracingData.LightingChannelMask;
					RayTracingInstance.Mask = WorkItem.MaskAndFlags.Mask;
					RayTracingInstance.Flags = WorkItem.MaskAndFlags.Flags;

					if (!Instance.GetPrimitiveInstanceIndices().IsEmpty())
					{
						TConstArrayView<uint32> PrimitiveInstanceIndices = Instance.GetPrimitiveInstanceIndices();

						// Convert from instance indices to InstanceSceneDataOffsets
						TArrayView<uint32> InstanceSceneDataOffsets = RayTracingScene.Allocate<uint32>(PrimitiveInstanceIndices.Num());
						for (int32 InstanceIndex = 0; InstanceIndex < PrimitiveInstanceIndices.Num(); ++InstanceIndex)
						{
							check(PrimitiveInstanceIndices[InstanceIndex] <= NumInstanceSceneDataEntries);
							InstanceSceneDataOffsets[InstanceIndex] = InstanceSceneDataOffset + PrimitiveInstanceIndices[InstanceIndex];
						}

						RayTracingInstance.InstanceSceneDataOffsets = InstanceSceneDataOffsets;
						RayTracingInstance.UserData = InstanceSceneDataOffsets;
						RayTracingInstance.NumTransforms = PrimitiveInstanceIndices.Num();
					}
					else if (!Instance.GetTransforms().IsEmpty())
					{
						TConstArrayView<FMatrix> TransformsView;
						if (Instance.OwnsTransforms())
						{
							// Slow path: copy transforms to the owned storage
							checkf(Instance.InstanceTransformsView.Num() == 0, TEXT("InstanceTransformsView is expected to be empty if using InstanceTransforms"));
							TArrayView<FMatrix> SceneOwnedTransforms = RayTracingScene.Allocate<FMatrix>(Instance.InstanceTransforms.Num());
							FMemory::Memcpy(SceneOwnedTransforms.GetData(), Instance.InstanceTransforms.GetData(), Instance.InstanceTransforms.Num() * sizeof(RayTracingInstance.Transforms[0]));
							static_assert(std::is_same_v<decltype(SceneOwnedTransforms[0]), decltype(Instance.InstanceTransforms[0])>, "Unexpected transform type");

							TransformsView = SceneOwnedTransforms;
						}
						else
						{
							// Fast path: just reference persistently-allocated transforms and avoid a copy
							checkf(Instance.InstanceTransforms.Num() == 0, TEXT("InstanceTransforms is expected to be empty if using InstanceTransformsView"));
							TransformsView = Instance.InstanceTransformsView;
						}

						RayTracingInstance.NumTransforms = TransformsView.Num();
						RayTracingInstance.Transforms = TransformsView;
					}
					else
					{
						// If array of transforms was not provided, get the instance transforms from GPU Scene
						check(Instance.NumTransforms <= NumInstanceSceneDataEntries);
						RayTracingInstance.NumTransforms = Instance.NumTransforms;
						RayTracingInstance.BaseInstanceSceneDataOffset = InstanceSceneDataOffset;
					}

					ERayTracingShaderBindingLayerMask ActiveLayers = ERayTracingShaderBindingLayerMask::None;
					if (bNeedMainInstance)
					{
						EnumAddFlags(ActiveLayers, ERayTracingShaderBindingLayerMask::Base);
					}
					if (bNeedDecalInstance)
					{
						EnumAddFlags(ActiveLayers, ERayTracingShaderBindingLayerMask::Decals);
					}

					FRayTracingSBTAllocation* SBTAllocation = RayTracingSBT.AllocateDynamicRange(ActiveLayers, NumSegments);
					if (bNeedMainInstance)
					{
						RayTracingInstance.InstanceContributionToHitGroupIndex = SBTAllocation->GetInstanceContributionToHitGroupIndex(ERayTracingShaderBindingLayer::Base);

						const ERayTracingPrimitiveFlags Flags = RayTracingData.PrimitiveRayTracingFlags[PersistentIndex];
						const ERayTracingSceneLayer Layer = EnumHasAllFlags(Flags, ERayTracingPrimitiveFlags::FarField) ? ERayTracingSceneLayer::FarField : ERayTracingSceneLayer::Base;

						RayTracingScene.AddTransientInstance(
							RayTracingInstance,
							Layer,
							View.GetRayTracingSceneViewHandle(),
							SceneProxy,
							/*bDynamic*/ true,
							Geometry->GetGeometryHandle());
					}

					if (bNeedDecalInstance)
					{
						FRayTracingGeometryInstance DecalRayTracingInstance = RayTracingInstance;
						DecalRayTracingInstance.InstanceContributionToHitGroupIndex = SBTAllocation->GetInstanceContributionToHitGroupIndex(ERayTracingShaderBindingLayer::Decals);
						RayTracingScene.AddTransientInstance(
							MoveTemp(DecalRayTracingInstance),
							ERayTracingSceneLayer::Decals,
							View.GetRayTracingSceneViewHandle(),
							SceneProxy,
							/*bDynamic*/ true,
							Geometry->GetGeometryHandle());
					}

					if (bNeedMainInstance || bNeedDecalInstance)
					{
						RayTracingScene.LightingChannelAndMask &= PrimitiveRayTracingData.LightingChannelMask;
					}

					WorkItem.SBTAllocation = SBTAllocation;
					WorkItem.bEmitBindings = true;
				}

				if (LastRenderTimeUpdateDistance > 0.0f)
				{
					float CurrentWorldTime = 0;
					double DistanceToView = std::numeric_limits<double>::infinity();

					for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
					{
						const FViewInfo& View = *Views[ViewIndex];

						CurrentWorldTime = FMath::Max(CurrentWorldTime, View.Family->Time.GetWorldTimeSeconds());

						if (LastRenderTimeUpdateDistance > 0.0f)
						{
							DistanceToView = FMath::Min(DistanceToView, FVector::Distance(SceneProxy->GetActorPosition(), View.ViewMatrices.GetViewOrigin()));
						}
					}

					if (DistanceToView < LastRenderTimeUpdateDistance)
					{
						// Update LastRenderTime for components so that visibility based ticking (like skeletal meshes) can get updated
						// We are only doing this for dynamic geometries now
						SceneInfo->LastRenderTime = CurrentWorldTime;
						SceneInfo->UpdateComponentLastRenderTime(CurrentWorldTime, /*bUpdateLastRenderTimeOnScreen=*/true);
					}
				}
			}
		}

		// Instances are fully processed at this point so can be freed.
		RayTracingInstanceCollector.RayTracingInstances.Empty();
	}

	void FDynamicRayTracingInstancesContext::EmitShaderBindings()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_EmitDynamicShaderBindings);

		TArray<int32, TInlineAllocator<2, SceneRenderingAllocator>> NumCommandsPerView;
		NumCommandsPerView.AddZeroed(Views.Num());

		for (const FDynamicRayTracingInstanceWorkItem& WorkItem : WorkItems)
		{
			if (WorkItem.bEmitBindings)
			{
				NumCommandsPerView[WorkItem.ViewIndex] += WorkItem.NumCommands;
			}
		}

		// Dynamic shader bindings are collected separately from View.VisibleRayTracingShaderBindings:
		// the latter is deduplicated against the static SBT record range in VisibleRayTracingShaderBindingsFinalizeTask, which does not cover dynamic record indices.
		TArray<FRayTracingShaderBindingDataOneFrameArray*, TInlineAllocator<2, SceneRenderingAllocator>> ShaderBindingsPerView;
		ShaderBindingsPerView.AddZeroed(Views.Num());

		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
		{
			if (NumCommandsPerView[ViewIndex] == 0)
			{
				continue;
			}

			FRayTracingShaderBindingDataOneFrameArray* ViewShaderBindings = BulkAllocator.Create<FRayTracingShaderBindingDataOneFrameArray>();

			// Each command contributes at most one binding per shader binding layer.
			ViewShaderBindings->Reserve(NumCommandsPerView[ViewIndex] * int32(ERayTracingShaderBindingLayer::NUM));

			Views[ViewIndex]->DynamicRayTracingShaderBindingsPerTask.Add(ViewShaderBindings);
			ShaderBindingsPerView[ViewIndex] = ViewShaderBindings;
		}

		for (const FDynamicRayTracingInstanceWorkItem& WorkItem : WorkItems)
		{
			if (WorkItem.bEmitBindings)
			{
				EmitDynamicRayTracingShaderBindings(
					*WorkItem.CommandStorage,
					WorkItem.BaseCommandIndex,
					WorkItem.NumCommands,
					WorkItem.RayTracingGeometry,
					WorkItem.bDynamicRayTracingGeometry,
					*WorkItem.SBTAllocation,
					*ShaderBindingsPerView[WorkItem.ViewIndex]);
			}
		}

		// Work items are fully processed at this point so can be freed.
		WorkItems.Empty();
	}

	void GatherRelevantPrimitives(FGatherInstancesViewTaskData& TaskData, bool bUsingReferenceBasedResidency)
	{
		FScene& Scene = TaskData.Scene;
		FViewInfo& View = TaskData.View;

		const bool bGameView = View.bIsGameView || View.Family->EngineShowFlags.Game;
		const ERayTracingProxyType ActiveRayTracingProxyTypes = TaskData.ActiveRayTracingProxyTypes;

		const bool bPerformRayTracing = View.State != nullptr && !View.bIsReflectionCapture && View.IsRayTracingAllowedForView();

		if (bPerformRayTracing)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(GatherRayTracingRelevantPrimitives);

			struct FGatherRelevantPrimitivesContext
			{
				TChunkedArray<int32> StaticPrimitives;
				TChunkedArray<int32> DynamicPrimitives;

				RayTracing::FGeometryGroupReferenceMask ReferencedGeometryGroups;
			};

			const FPrimitiveRayTracingDataLookup RayTracingData(Scene);

			TArray<FGatherRelevantPrimitivesContext> Contexts;
			const int32 MinBatchSize = 128;
			ParallelForWithTaskContext(
				TEXT("GatherRayTracingRelevantPrimitives_Parallel"),
				Contexts,
				Scene.PrimitiveSceneProxies.Num(),
				MinBatchSize,
				[&Scene, &View, RayTracingData, bGameView, ActiveRayTracingProxyTypes, bUsingReferenceBasedResidency](FGatherRelevantPrimitivesContext& Context, int32 PrimitiveIndex)
			{
				// Get primitive visibility state from culling
				if (!View.PrimitiveRayTracingVisibilityMap[PrimitiveIndex])
				{
					return;
				}

				const int32 PersistentIndex = RayTracingData.GetPersistentIndex(PrimitiveIndex);
				const ERayTracingPrimitiveFlags Flags = RayTracingData.PrimitiveRayTracingFlags[PersistentIndex];
				const FRayTracingSceneExtension::FPrimitiveRayTracingData& PrimitiveRayTracingData = RayTracingData.PrimitiveRayTracingDatas[PersistentIndex];

				check(!EnumHasAnyFlags(Flags, ERayTracingPrimitiveFlags::Exclude));

				// #dxr_todo: ray tracing in scene captures should re-use the persistent RT scene. (UE-112448)
				if (View.bIsSceneCapture && !PrimitiveRayTracingData.bIsVisibleInSceneCaptures && !PrimitiveRayTracingData.bRetainWhileHidden)
				{
					return;
				}

				if (!View.bIsSceneCapture && PrimitiveRayTracingData.bIsVisibleInSceneCapturesOnly)
				{
					return;
				}

				// Some primitives should only be visible editor mode, however far field geometry 
				// and geometry that retains visibility while hidden (affect indirect while hidden
				// or hidden shadow casters) must still always be added to the RT scene.
				if (bGameView && !PrimitiveRayTracingData.bDrawInGame && !PrimitiveRayTracingData.bRayTracingFarField && !PrimitiveRayTracingData.bRetainWhileHidden)
				{
					return;
				}

				// Check if certain ray tracing proxy types are excluded from the gather
				if (!EnumHasAllFlags(ActiveRayTracingProxyTypes, PrimitiveRayTracingData.ProxyGeometryType))
				{
					return;
				}

				if (bUsingReferenceBasedResidency && !PrimitiveRayTracingData.RayTracingGeometryGroupHandle.IsNull())
				{
					Context.ReferencedGeometryGroups.Add(PrimitiveRayTracingData.RayTracingGeometryGroupHandle);
				}

				if (EnumHasAnyFlags(Flags, ERayTracingPrimitiveFlags::Skip))
				{
					return;
				}

				if (EnumHasAnyFlags(Flags, ERayTracingPrimitiveFlags::Dynamic))
				{
					checkf(!EnumHasAllFlags(Flags, ERayTracingPrimitiveFlags::CacheInstances), TEXT("Only static primitives are expected to use CacheInstances flag."));

					if (GRayTracingDynamicInstances)
					{
						Context.DynamicPrimitives.AddElement(PrimitiveIndex);
					}
				}
				else
				{
					Context.StaticPrimitives.AddElement(PrimitiveIndex);
				}
			}, GRayTracingParallelPrimitiveGather ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);

			if (Contexts.Num() > 0)
			{
				SCOPED_NAMED_EVENT(GatherRayTracingRelevantPrimitives_Merge, FColor::Emerald);

				int32 NumStaticPrimitives = 0;
				int32 NumDynamicPrimitives = 0;

				for (auto& Context : Contexts)
				{
					NumStaticPrimitives += Context.StaticPrimitives.Num();
					NumDynamicPrimitives += Context.DynamicPrimitives.Num();					
				}

				TaskData.StaticPrimitivesIndices.Reserve(NumStaticPrimitives);
				TaskData.DynamicPrimitivesIndices.Reserve(NumDynamicPrimitives);				

				for (auto& Context : Contexts)
				{
					Context.StaticPrimitives.CopyToLinearArray(TaskData.StaticPrimitivesIndices);
					Context.DynamicPrimitives.CopyToLinearArray(TaskData.DynamicPrimitivesIndices);

					TaskData.ReferencedGeometryGroups.Append(Context.ReferencedGeometryGroups);
				}
			}
		}
	}

	void GatherRelevantStaticPrimitives(FGatherInstancesViewTaskData& TaskData, float GlobalLODScale, int32 ForcedLODLevel, bool bUsingReferenceBasedResidency)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(GatherRayTracingRelevantStaticPrimitives);

		const bool bExcludeDecals = ShouldExcludeDecals();

		struct FRelevantStaticPrimitivesContext
		{
			TChunkedArray<FRelevantPrimitive> StaticPrimitives;
			TChunkedArray<FRelevantCachedPrimitive> CachedStaticPrimitives;
			TChunkedArray<const FPrimitiveSceneInfo*> VisibleNaniteRayTracingPrimitives;

			int32 NumCachedStaticVisibleShaderBindings = 0;

			uint8 LightingChannelAndMask = 0xFF;

#if DO_CHECK
			TSet<RayTracing::FGeometryGroupHandle> ReferencedGeometryGroupsToCheck;
#endif
		};

		// TODO: Check that all dirty cached data has been updated

		const FPrimitiveRayTracingDataLookup RayTracingData(TaskData.Scene);

		TArray<FRelevantStaticPrimitivesContext> Contexts;
		ParallelForWithTaskContext(
			TEXT("GatherRayTracingRelevantStaticPrimitives_Parallel"),
			Contexts,
			TaskData.StaticPrimitivesIndices.Num(),
			/*MinBatchSize*/ 128,
			[&Scene = TaskData.Scene, &View = TaskData.View, RayTracingData, GlobalLODScale, ForcedLODLevel, &StaticPrimitivesIndices = TaskData.StaticPrimitivesIndices,
			bUsingReferenceBasedResidency, bExcludeDecals](FRelevantStaticPrimitivesContext& Context, int32 ItemIndex)
			{
				const int32 PrimitiveIndex = StaticPrimitivesIndices[ItemIndex];
				const int32 PersistentIndex = RayTracingData.GetPersistentIndex(PrimitiveIndex);

				const FPrimitiveSceneProxy* SceneProxy = Scene.PrimitiveSceneProxies[PrimitiveIndex];
				const FPrimitiveSceneInfo* SceneInfo = Scene.Primitives[PrimitiveIndex];
				const ERayTracingPrimitiveFlags Flags = RayTracingData.PrimitiveRayTracingFlags[PersistentIndex];
				const FRayTracingSceneExtension::FPrimitiveRayTracingData& PrimitiveRayTracingData = RayTracingData.PrimitiveRayTracingDatas[PersistentIndex];

				const bool bUsingNaniteRayTracing = (Nanite::GetRayTracingMode() != Nanite::ERayTracingMode::Fallback) && SceneProxy->IsNaniteMesh();

				if (bUsingNaniteRayTracing)
				{
					Context.VisibleNaniteRayTracingPrimitives.AddElement(SceneInfo);
				}

				int8 LODIndex = 0;

				if (EnumHasAnyFlags(Flags, ERayTracingPrimitiveFlags::ComputeLOD))
				{
					const FPrimitiveBounds& Bounds = Scene.PrimitiveBounds[PrimitiveIndex];

					const int8 CurFirstLODIdx = SceneProxy->GetCurrentFirstLODIdx_RenderThread();
					check(CurFirstLODIdx >= 0);

					float MeshScreenSizeSquared = 0;
					float LODScale = GlobalLODScale * View.LODDistanceFactor;
					FLODMask LODToRender = ComputeLODForMeshes(SceneInfo->StaticMeshRelevances, View, Bounds.BoxSphereBounds.Origin, Bounds.BoxSphereBounds.SphereRadius, ForcedLODLevel, MeshScreenSizeSquared, CurFirstLODIdx, LODScale, true);

					LODIndex = LODToRender.GetRayTracedLOD();
				}

				if (EnumHasAnyFlags(Flags, ERayTracingPrimitiveFlags::CacheInstances))
				{
					// For primitives with ERayTracingPrimitiveFlags::CacheInstances flag we only cache the instance/mesh commands of the current LOD
					// (see FPrimitiveSceneInfo::UpdateCachedRayTracingInstance(...) and CacheRayTracingMeshCommands(...))
					check(!EnumHasAnyFlags(Flags, ERayTracingPrimitiveFlags::ComputeLOD));
					LODIndex = 0;

					if (bUsingNaniteRayTracing && !SceneInfo->bIsCachedRayTracingInstanceValid)
					{
						// Nanite ray tracing geometry not ready yet, doesn't include primitive in ray tracing scene
						return;
					}

					const FPrimitiveSceneInfo::FRayTracingLODData& RTLODData = SceneInfo->GetRayTracingLODData(LODIndex);

					for (int32 InstanceIndex = 0; InstanceIndex < RTLODData.Instances.Num(); ++InstanceIndex)
					{
						const FPrimitiveSceneInfo::FRayTracingInstanceData& RTInstanceData = RTLODData.Instances[InstanceIndex];

						if (!bUsingNaniteRayTracing)
						{
							// Currently IsCachedRayTracingGeometryValid() can only be called for non-nanite geometries
							checkf(SceneInfo->IsCachedRayTracingGeometryValid(LODIndex, InstanceIndex), TEXT("Cached ray tracing instance is expected to be valid. Was mesh LOD streamed but cached data was not invalidated?"));
						}

						checkf(SceneInfo->bIsCachedRayTracingInstanceValid, TEXT("Cached ray tracing instance must be valid."));

						if (bExcludeDecals && RTInstanceData.CachedMeshCommandFlags.bAllSegmentsDecal)
						{
							continue;
						}

						check(RTInstanceData.RayTracingInstanceIndexMain == UINT32_MAX || !RTInstanceData.CachedMeshCommandFlags.bAllSegmentsDecal);

						if (RTInstanceData.RayTracingInstanceIndexMain == UINT32_MAX && RTInstanceData.RayTracingInstanceIndexDecal == UINT32_MAX)
						{
							continue;
						}

						ensure(RTInstanceData.SBTAllocation);
						if (RTInstanceData.SBTAllocation == nullptr)
						{
							continue;
						}

						Context.LightingChannelAndMask &= PrimitiveRayTracingData.LightingChannelMask;

						// if primitive has mixed decal and non-decal segments we need to have two ray tracing instances
						// one containing non-decal segments and the other with decal segments
						// masking of segments is done using "hidden" hitgroups
						// TODO: Debug Visualization to highlight primitives using this?

						if (RTInstanceData.RayTracingInstanceIndexMain != UINT32_MAX)
						{
							FRelevantCachedPrimitive* RelevantPrimitive = new (Context.CachedStaticPrimitives) FRelevantCachedPrimitive();
							RelevantPrimitive->CachedShaderBindingData = RTInstanceData.CachedShaderBindingDataBase;
							RelevantPrimitive->ShaderBindingDataId = RTInstanceData.InstanceContributionToHitGroupIndexBase;
							RelevantPrimitive->RayTracingInstanceIndex = RTInstanceData.RayTracingInstanceIndexMain;
#if DO_CHECK
							if (!bUsingNaniteRayTracing)
							{
								// Currently RTInstanceData.RayTracingGeometry is only available for non-nanite geometries
								RelevantPrimitive->RayTracingGeometry = RTInstanceData.RayTracingGeometry->GetRHI();
							}
#endif
							Context.NumCachedStaticVisibleShaderBindings += RTInstanceData.CachedShaderBindingDataBase.Num();

							checkSlow(RTInstanceData.SBTAllocation->HasLayer(ERayTracingShaderBindingLayer::Base));
							checkSlow(RTInstanceData.CachedShaderBindingDataBase.Num() <= RTInstanceData.SBTAllocation->GetSegmentCount());
						}

						if (RTInstanceData.RayTracingInstanceIndexDecal != UINT32_MAX && !bExcludeDecals)
						{
							FRelevantCachedPrimitive* RelevantPrimitive = new (Context.CachedStaticPrimitives) FRelevantCachedPrimitive();
							RelevantPrimitive->CachedShaderBindingData = RTInstanceData.CachedShaderBindingDataDecal;
							RelevantPrimitive->ShaderBindingDataId = RTInstanceData.InstanceContributionToHitGroupIndexDecal;
							RelevantPrimitive->RayTracingInstanceIndex = RTInstanceData.RayTracingInstanceIndexDecal;
#if DO_CHECK
							if (!bUsingNaniteRayTracing)
							{
								// Currently RTInstanceData.RayTracingGeometry is only available for non-nanite geometries
								RelevantPrimitive->RayTracingGeometry = RTInstanceData.RayTracingGeometry->GetRHI();
							}
#endif
							Context.NumCachedStaticVisibleShaderBindings += RTInstanceData.CachedShaderBindingDataDecal.Num();

							checkSlow(RTInstanceData.SBTAllocation->HasLayer(ERayTracingShaderBindingLayer::Decals));
							checkSlow(RTInstanceData.CachedShaderBindingDataDecal.Num() <= RTInstanceData.SBTAllocation->GetSegmentCount());
						}
					}
				}
				else if (ensureMsgf(!EnumHasAnyFlags(Flags, ERayTracingPrimitiveFlags::Skip),
					TEXT("Primitive with ERayTracingPrimitiveFlags::Skip should've been skipped in GatherRelevantPrimitives.")))
				{
					const uint32 NumRayTracingLODs = SceneInfo->GetRayTracingLODDataNum();

#if DO_CHECK
					// TODO: Should have an assert here but disabled it due to UE-309710
					if (bUsingReferenceBasedResidency && LODIndex < int8(NumRayTracingLODs))
					{
						const FPrimitiveSceneInfo::FRayTracingLODData& RTLODData = SceneInfo->GetRayTracingLODData(LODIndex);

						for (const FPrimitiveSceneInfo::FRayTracingInstanceData& RTInstanceData : RTLODData.Instances)
						{
							if (ensure(RTInstanceData.RayTracingGeometry != nullptr))
							{
								// It is not safe to directly call FRayTracingGeometryManager::IsGeometryGroupReferenced(...) here since other threads might be modifying it.
								// Instead we gather the group handles to validate later.
								Context.ReferencedGeometryGroupsToCheck.Add(RTInstanceData.RayTracingGeometry->GroupHandle);
							}
						}
					}
#endif

					// find highest LOD whose instances all have a valid RayTracingGeometry
					for (; LODIndex < int8(NumRayTracingLODs); ++LODIndex)
					{
						const FPrimitiveSceneInfo::FRayTracingLODData& RTLODData = SceneInfo->GetRayTracingLODData(LODIndex);

						bool bAllInstancesValid = true;
						for (const FPrimitiveSceneInfo::FRayTracingInstanceData& RTInstanceData : RTLODData.Instances)
						{
							const FRayTracingGeometry* RayTracingGeometry = RTInstanceData.RayTracingGeometry;

							if (RayTracingGeometry->HasPendingBuildRequest())
							{
								RayTracingGeometry->BoostBuildPriority();
								bAllInstancesValid = false;
								break;
							}
							else if (!RayTracingGeometry->IsValid() || RayTracingGeometry->IsEvicted())
							{
								bAllInstancesValid = false;
								break;
							}
						}

						if (bAllInstancesValid)
						{
							break;
						}
					}

					// Sometimes LODIndex is out of range because it is clamped by ClampToFirstLOD, like the requested LOD is being streamed in and hasn't been available
					// According to InitViews, we should hide the static mesh instance
					if (LODIndex >= int8(NumRayTracingLODs))
					{
						return;
					}

					const FPrimitiveSceneInfo::FRayTracingLODData& RTLODData = SceneInfo->GetRayTracingLODData(LODIndex);

					for (const FPrimitiveSceneInfo::FRayTracingInstanceData& RTInstanceData : RTLODData.Instances)
					{
						check(RTInstanceData.RayTracingGeometry->LODIndex == LODIndex);

						if (RTInstanceData.SBTAllocation == nullptr)
						{
							// No SBT allocation if no valid segments (see logic FRayTracingShaderBindingTable::AllocateStaticRange)
							ensure(RTInstanceData.CachedMeshCommandFlags.bAllSegmentsDecal && !(RTInstanceData.CachedMeshCommandFlags.bAnySegmentsDecal && !bExcludeDecals));
							continue;
						}

						Context.LightingChannelAndMask &= PrimitiveRayTracingData.LightingChannelMask;

						FRelevantPrimitive* RelevantPrimitive = new (Context.StaticPrimitives) FRelevantPrimitive();
						RelevantPrimitive->PrimitiveIndex = PrimitiveIndex;
						RelevantPrimitive->RayTracingGeometry = RTInstanceData.RayTracingGeometry;
						RelevantPrimitive->CachedMeshCommandFlags = RTInstanceData.CachedMeshCommandFlags;
						RelevantPrimitive->MaskAndFlags = RTInstanceData.MaskAndFlags;
						RelevantPrimitive->InstanceContributionToHitGroupIndexBase = RTInstanceData.InstanceContributionToHitGroupIndexBase;
						RelevantPrimitive->InstanceContributionToHitGroupIndexDecal = RTInstanceData.InstanceContributionToHitGroupIndexDecal;
						RelevantPrimitive->CachedShaderBindingDataBase = RTInstanceData.CachedShaderBindingDataBase;
						RelevantPrimitive->CachedShaderBindingDataDecal = RTInstanceData.CachedShaderBindingDataDecal;
						RelevantPrimitive->LightingChannelMask = PrimitiveRayTracingData.LightingChannelMask;
						RelevantPrimitive->bIsHairStrands = RTInstanceData.bIsHairStrands;
					}
				}
			}, GRayTracingParallelPrimitiveGather ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);

		if (Contexts.Num() > 0)
		{
			SCOPED_NAMED_EVENT(GatherRayTracingRelevantStaticPrimitives_Merge, FColor::Emerald);

			uint32 NumStaticPrimitives = 0;
			uint32 NumCachedStaticPrimitives = 0;
			uint32 NumVisibleNaniteRayTracingPrimitives = 0;

			for (auto& Context : Contexts)
			{
				NumStaticPrimitives += Context.StaticPrimitives.Num();
				NumCachedStaticPrimitives += Context.CachedStaticPrimitives.Num();
				NumVisibleNaniteRayTracingPrimitives += Context.VisibleNaniteRayTracingPrimitives.Num();
			}

			TaskData.StaticPrimitives.Reserve(NumStaticPrimitives);
			TaskData.CachedStaticPrimitives.Reserve(NumCachedStaticPrimitives);
			TaskData.VisibleNaniteRayTracingPrimitives.Reserve(NumVisibleNaniteRayTracingPrimitives);

			for (int32 ContextIndex = 0; ContextIndex < Contexts.Num(); ++ContextIndex)
			{
				FRelevantStaticPrimitivesContext& Context = Contexts[ContextIndex];

				Context.StaticPrimitives.CopyToLinearArray(TaskData.StaticPrimitives);
				Context.CachedStaticPrimitives.CopyToLinearArray(TaskData.CachedStaticPrimitives);

				TaskData.NumCachedStaticVisibleShaderBindings += Context.NumCachedStaticVisibleShaderBindings;

				TaskData.LightingChannelAndMask &= Context.LightingChannelAndMask;

				Context.VisibleNaniteRayTracingPrimitives.CopyToLinearArray(TaskData.VisibleNaniteRayTracingPrimitives);

#if DO_CHECK
				TaskData.ReferencedGeometryGroupsToCheck.Add(Context.ReferencedGeometryGroupsToCheck);
#endif
			}
		}

		INC_DWORD_STAT_BY(STAT_VisibleRayTracingPrimitives, TaskData.StaticPrimitives.Num() + TaskData.CachedStaticPrimitives.Num());
	}

	struct FAutoInstanceBatch
	{
		FRayTracingScene::FInstanceHandle InstanceHandle = FRayTracingScene::INVALID_INSTANCE_HANDLE;
		FRayTracingScene::FInstanceHandle DecalInstanceHandle = FRayTracingScene::INVALID_INSTANCE_HANDLE;

		// Copies the next InstanceSceneDataOffset and user data into the current batch, returns true if arrays were re-allocated.
		bool Add(FRayTracingScene& InRayTracingScene, uint32 InInstanceSceneDataOffset)
		{
			// Adhoc TArray-like resize behavior, in lieu of support for using a custom FMemStackBase in TArray.
			// Idea for future: if batch becomes large enough, we could actually split it into multiple instances to avoid memory waste.

			const bool bNeedReallocation = Cursor == InstanceSceneDataOffsets.Num();

			if (bNeedReallocation)
			{
				int32 PrevCount = InstanceSceneDataOffsets.Num();
				int32 NextCount = FMath::Max(PrevCount * 2, 1);

				TArrayView<uint32> NewInstanceSceneDataOffsets = InRayTracingScene.Allocate<uint32>(NextCount);
				if (PrevCount)
				{
					FMemory::Memcpy(NewInstanceSceneDataOffsets.GetData(), InstanceSceneDataOffsets.GetData(), InstanceSceneDataOffsets.GetTypeSize() * InstanceSceneDataOffsets.Num());
				}
				InstanceSceneDataOffsets = NewInstanceSceneDataOffsets;
			}

			InstanceSceneDataOffsets[Cursor] = InInstanceSceneDataOffset;

			++Cursor;

			return bNeedReallocation;
		}

		bool IsValid() const
		{
			return InstanceSceneDataOffsets.Num() != 0;
		}

		TArrayView<uint32> InstanceSceneDataOffsets;
		uint32 Cursor = 0;
	}; 
	
	void AddStaticInstancesToRayTracingScene(
		const FScene& Scene,
		const FViewInfo& View,
		const RayTracing::FSceneOptions& SceneOptions,
		TConstArrayView<FRelevantPrimitive> RelevantStaticPrimitives,
		FRayTracingScene& RayTracingScene,
		FRayTracingShaderBindingDataOneFrameArray& VisibleShaderBindingData)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracingScene_AddStaticInstances);

		VisibleShaderBindingData.Reserve(VisibleShaderBindingData.Num() + VisibleShaderBindingData.Num());

		const bool bAutoInstance = CVarRayTracingAutoInstance.GetValueOnRenderThread() != 0;

		// Instance batches by FAutoInstanceKey
		Experimental::TSherwoodMap<FAutoInstanceKey, FAutoInstanceBatch> InstanceBatches;

		const FPrimitiveRayTracingDataLookup RayTracingData(Scene);

		// scan relevant primitives computing hash data to look for duplicate instances
		for (const FRelevantPrimitive& RelevantPrimitive : RelevantStaticPrimitives)
		{
			const int32 PrimitiveIndex = RelevantPrimitive.PrimitiveIndex;
			FPrimitiveSceneInfo* SceneInfo = Scene.Primitives[PrimitiveIndex];
			FPrimitiveSceneProxy* SceneProxy = Scene.PrimitiveSceneProxies[PrimitiveIndex];
			ERayTracingPrimitiveFlags Flags = RayTracingData.PrimitiveRayTracingFlags[RayTracingData.GetPersistentIndex(PrimitiveIndex)];

			check(!EnumHasAnyFlags(Flags, ERayTracingPrimitiveFlags::CacheInstances));

			const bool bNeedMainInstance = !RelevantPrimitive.CachedMeshCommandFlags.bAllSegmentsDecal;

			// if primitive has mixed decal and non-decal segments we need to have two ray tracing instances
			// one containing non-decal segments and the other with decal segments
			// masking of segments is done using "hidden" hitgroups
			// TODO: Debug Visualization to highlight primitives using this?
			const bool bNeedDecalInstance = RelevantPrimitive.CachedMeshCommandFlags.bAnySegmentsDecal && !ShouldExcludeDecals();

			// skip if not needed for main or decal - default values for bAllSegmentsDecal is true because it's updated with & op for added cached segments
			// but if there are no cached command indices then default value of true is kept but bAnySegmentsDecal will false as well then.
			if (!bNeedMainInstance && !bNeedDecalInstance)
			{
				continue;
			}

			if (ShouldExcludeDecals() && RelevantPrimitive.CachedMeshCommandFlags.bAllSegmentsDecal)
			{
				continue;
			}

			if (!SceneOptions.bTranslucentGeometry && IsInstanceMaskTranslucent(RelevantPrimitive.MaskAndFlags.Mask, RelevantPrimitive.bIsHairStrands, Scene.CachedRayTracingMeshCommandsType))
			{
				continue;
			}

			if (!SceneOptions.bIncludeSky && RelevantPrimitive.CachedMeshCommandFlags.bIsSky)
			{
				continue;
			}

			const int32 NumInstances = SceneInfo->GetNumInstanceSceneDataEntries();

			// Without an SBT allocation there is no exact shader binding identity, so don't merge with other primitives
			const bool bCanAutoInstance = bAutoInstance && NumInstances == 1 && RelevantPrimitive.HasSBTAllocation();

			FAutoInstanceBatch DummyInstanceBatch = { };
			FAutoInstanceBatch& InstanceBatch = bCanAutoInstance ? InstanceBatches.FindOrAdd(FAutoInstanceKey(RelevantPrimitive), DummyInstanceBatch) : DummyInstanceBatch;

			if (InstanceBatch.IsValid())
			{
				// Reusing a previous entry, just append to the instance list.

				bool bReallocated = InstanceBatch.Add(RayTracingScene, SceneInfo->GetInstanceSceneDataOffset());

				if (InstanceBatch.InstanceHandle.IsValid())
				{
					FRayTracingGeometryInstance& RayTracingInstance = RayTracingScene.GetInstance(InstanceBatch.InstanceHandle);
					++RayTracingInstance.NumTransforms;
					check(RayTracingInstance.NumTransforms == InstanceBatch.Cursor); // sanity check

					if (bReallocated)
					{
						RayTracingInstance.InstanceSceneDataOffsets = InstanceBatch.InstanceSceneDataOffsets;
						RayTracingInstance.UserData = InstanceBatch.InstanceSceneDataOffsets;
					}
				}

				if (InstanceBatch.DecalInstanceHandle.IsValid())
				{
					FRayTracingGeometryInstance& RayTracingInstance = RayTracingScene.GetInstance(InstanceBatch.DecalInstanceHandle);
					++RayTracingInstance.NumTransforms;
					check(RayTracingInstance.NumTransforms == InstanceBatch.Cursor); // sanity check

					if (bReallocated)
					{
						RayTracingInstance.InstanceSceneDataOffsets = InstanceBatch.InstanceSceneDataOffsets;
						RayTracingInstance.UserData = InstanceBatch.InstanceSceneDataOffsets;
					}
				}
			}
			else
			{
				// Starting new instance batch

				const int32 InstanceSceneDataOffset = SceneInfo->GetInstanceSceneDataOffset();

				InstanceBatch.Add(RayTracingScene, InstanceSceneDataOffset);

				FRayTracingGeometryInstance RayTracingInstance;
				RayTracingInstance.GeometryRHI = RelevantPrimitive.RayTracingGeometry->GetRHI();
				checkf(RayTracingInstance.GeometryRHI, TEXT("Ray tracing instance must have a valid geometry."));
				RayTracingInstance.LightingChannelMask = RelevantPrimitive.LightingChannelMask;

				if (NumInstances == 1)
				{
					RayTracingInstance.NumTransforms = 1;
					RayTracingInstance.InstanceSceneDataOffsets = InstanceBatch.InstanceSceneDataOffsets;
					RayTracingInstance.UserData = InstanceBatch.InstanceSceneDataOffsets;
				}
				else
				{
					RayTracingInstance.NumTransforms = NumInstances;
					RayTracingInstance.BaseInstanceSceneDataOffset = InstanceSceneDataOffset;
					RayTracingInstance.DefaultUserData = InstanceSceneDataOffset;
					RayTracingInstance.bIncrementUserDataPerInstance = true;
				}

				RayTracingInstance.Mask = RelevantPrimitive.MaskAndFlags.Mask; // When no cached command is found, InstanceMask == 0 and the instance is effectively filtered out
				RayTracingInstance.Flags = RelevantPrimitive.MaskAndFlags.Flags;

				InstanceBatch.InstanceHandle = FRayTracingScene::INVALID_INSTANCE_HANDLE;

				if (bNeedMainInstance)
				{
					RayTracingInstance.InstanceContributionToHitGroupIndex = RelevantPrimitive.InstanceContributionToHitGroupIndexBase;

					const ERayTracingSceneLayer Layer = EnumHasAllFlags(Flags, ERayTracingPrimitiveFlags::FarField) ? ERayTracingSceneLayer::FarField : ERayTracingSceneLayer::Base;
					InstanceBatch.InstanceHandle = RayTracingScene.AddTransientInstance(
						RayTracingInstance,
						Layer,
						View.GetRayTracingSceneViewHandle(),
						SceneProxy,
						/*bDynamic*/ false,
						RelevantPrimitive.RayTracingGeometry->GetGeometryHandle());

					VisibleShaderBindingData.Append(RelevantPrimitive.CachedShaderBindingDataBase);
				}

				InstanceBatch.DecalInstanceHandle = FRayTracingScene::INVALID_INSTANCE_HANDLE;
				if (bNeedDecalInstance)
				{
					FRayTracingGeometryInstance DecalRayTracingInstance = RayTracingInstance;
					DecalRayTracingInstance.InstanceContributionToHitGroupIndex = RelevantPrimitive.InstanceContributionToHitGroupIndexDecal;

					InstanceBatch.DecalInstanceHandle = RayTracingScene.AddTransientInstance(
						MoveTemp(DecalRayTracingInstance),
						ERayTracingSceneLayer::Decals,
						View.GetRayTracingSceneViewHandle(),
						SceneProxy,
						/*bDynamic*/ false,
						RelevantPrimitive.RayTracingGeometry->GetGeometryHandle());

					VisibleShaderBindingData.Append(RelevantPrimitive.CachedShaderBindingDataDecal);
				}
			}
		}
	}

	void AddVisibleCachedInstances(
		const FViewInfo& View,
		FRayTracingScene& RayTracingScene,
		FRayTracingShaderBindingTable& RayTracingSBT,
		TConstArrayView<FRelevantCachedPrimitive> RelevantCachedPrimitives,
		FRayTracingShaderBindingDataOneFrameArray& VisibleShaderBindingData)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_AddVisibleCachedInstances);

		TBitArray<> ProcessedShaderBindingData(false, RayTracingSBT.GetNumGeometrySegments() * RAY_TRACING_NUM_SHADER_SLOTS);
		for (const FRelevantCachedPrimitive& RelevantPrimitive : RelevantCachedPrimitives)
		{
			// Need to call MarkInstanceVisible from single threaded loop
			// to avoid race conditions with multiple threads trying to change bits on the same word

#if DO_CHECK
			check(RelevantPrimitive.RayTracingGeometry == nullptr || RayTracingScene.GetCachedInstanceGeometry(RelevantPrimitive.RayTracingInstanceIndex) == RelevantPrimitive.RayTracingGeometry);
#endif
			RayTracingScene.MarkInstanceVisible(RelevantPrimitive.RayTracingInstanceIndex, View.GetRayTracingSceneViewHandle());

			check(RelevantPrimitive.ShaderBindingDataId != INDEX_NONE);
			FBitReference BitReference = ProcessedShaderBindingData[RelevantPrimitive.ShaderBindingDataId];
			if (BitReference)
			{
				continue;
			}
			BitReference = true;

			VisibleShaderBindingData.Append(RelevantPrimitive.CachedShaderBindingData);
		}
	}

	void AddDynamicInstancesToRayTracingScene(
		FGatherInstancesTaskData& TaskData,
		FRayTracingScene& RayTracingScene,
		FRayTracingShaderBindingTable& RayTracingSBT)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracingScene_AddDynamicInstances);

		for (FDynamicRayTracingInstancesContext* DynamicRayTracingInstancesContext : TaskData.DynamicRayTracingInstancesContexts)
		{
			DynamicRayTracingInstancesContext->AddInstancesToScene(RayTracingScene, RayTracingSBT);
		}
	}

	void BeginGatherInstances(FGatherInstancesTaskData& TaskData, UE::Tasks::FTask FrustumCullTask)
	{
		const bool bUsingReferenceBasedResidency = IsRayTracingUsingReferenceBasedResidency();

		static const auto ICVarStaticMeshLODDistanceScale = IConsoleManager::Get().FindConsoleVariable(TEXT("r.StaticMeshLODDistanceScale"));
		const float LODScaleCVarValue = ICVarStaticMeshLODDistanceScale->GetFloat();
		const int32 ForcedLODLevel = GetCVarForceLOD();

		// Use high priority tasks to reduce stalls on the critical path.
		const UE::Tasks::ETaskPriority TaskPriority = UE::Tasks::ETaskPriority::High;

		UE::Tasks::FTask CacheRayTracingPrimitivesTask = TaskData.Scene.GetCacheRayTracingPrimitivesTask();

		TArray<UE::Tasks::FTask> GatherRelevantPrimitivesTasks;

		for (FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
		{
			ViewTaskData.GatherRelevantPrimitivesTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [&ViewTaskData, bUsingReferenceBasedResidency]
				{
					FTaskTagScope Scope(ETaskTag::EParallelRenderingThread);
					GatherRelevantPrimitives(ViewTaskData, bUsingReferenceBasedResidency);
				}, MakeArrayView({ CacheRayTracingPrimitivesTask, FrustumCullTask }), TaskPriority);

			// Finalize logic can't run in parallel so a pipe is used to serialize work.
			ViewTaskData.FinalizeGatherRelevantPrimitivesTask = TaskData.FinalizeGatherRelevantPrimitivesPipe.Launch(UE_SOURCE_LOCATION,
				[&ViewTaskData]
				{
					FTaskTagScope Scope(ETaskTag::EParallelRenderingThread);
					TRACE_CPUPROFILER_EVENT_SCOPE(FinalizeGatherRelevantPrimitives);

					((FRayTracingGeometryManager*)GRayTracingGeometryManager)->AddReferencedGeometryGroups(ViewTaskData.ReferencedGeometryGroups);
				}, ViewTaskData.GatherRelevantPrimitivesTask);

			ViewTaskData.GatherRelevantStaticPrimitivesTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [&ViewTaskData, LODScaleCVarValue, ForcedLODLevel, bUsingReferenceBasedResidency]
				{
					FTaskTagScope Scope(ETaskTag::EParallelRenderingThread);
					GatherRelevantStaticPrimitives(ViewTaskData, LODScaleCVarValue, ForcedLODLevel, bUsingReferenceBasedResidency);
				}, ViewTaskData.FinalizeGatherRelevantPrimitivesTask, TaskPriority);

			TaskData.GatherDynamicRayTracingInstancesPrerequisites.AddPrerequisites(ViewTaskData.GatherRelevantPrimitivesTask);

			GatherRelevantPrimitivesTasks.Add(ViewTaskData.GatherRelevantPrimitivesTask);
		}

		// Dynamic instance gathering
		{
			const int32 NumContexts = GetNumDynamicRayTracingInstancesContexts();
			TaskData.DynamicRayTracingInstancesContexts.Reserve(NumContexts);

			for (int32 Index = 0; Index < NumContexts; ++Index)
			{
				TaskData.DynamicRayTracingInstancesContexts.Add(TaskData.Allocator.Create<FDynamicRayTracingInstancesContext>(TaskData.Scene, TaskData.Views, TaskData.ViewSceneOptions, TaskData.Allocator));
			}

			TaskData.GatherDynamicRayTracingInstancesPrerequisites.AddPrerequisites(TaskData.Scene.GetGPUSkinCacheTask());

			TaskData.GatherDynamicRayTracingInstancesTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [&TaskData]
				{
					FTaskTagScope Scope(ETaskTag::EParallelRenderingThread);

					// Build array of FDynamicPrimitiveIndex (includes ViewMasks for each dynamic primitive) by merging ViewTaskData.DynamicPrimitivesIndices.
					//	Alternatively ViewMasks array could be built during GatherRelevantPrimitives(...) with atomic OR operations,
					//	and then here we could just loop over all primitives to collect the relevant dynamic ones.
					//	(loop over all primitives vs loop over dynamic primitives for each view and combine using map + array)

					TArray<FDynamicPrimitiveIndex, SceneRenderingAllocator> DynamicPrimitivesIndices;
					TMap<int32, int32> PrimitiveIndexMap;

					for (int32 ViewIndex = 0; ViewIndex < TaskData.ViewTaskDatas.Num(); ++ViewIndex)
					{
						const FGatherInstancesViewTaskData& ViewTaskData = TaskData.ViewTaskDatas[ViewIndex];

						INC_DWORD_STAT_BY(STAT_VisibleRayTracingPrimitives, ViewTaskData.DynamicPrimitivesIndices.Num());

						DynamicPrimitivesIndices.Reserve(DynamicPrimitivesIndices.Num() + ViewTaskData.DynamicPrimitivesIndices.Num());

						for (int32 PrimitiveIndex : ViewTaskData.DynamicPrimitivesIndices)
						{
							if (PrimitiveIndexMap.Contains(PrimitiveIndex))
							{
								const int32 DynamicPrimitiveIndex = PrimitiveIndexMap[PrimitiveIndex];
								DynamicPrimitivesIndices[DynamicPrimitiveIndex].ViewMask |= (1 << ViewIndex);

								check(DynamicPrimitivesIndices[DynamicPrimitiveIndex].Index == PrimitiveIndex);
							}
							else
							{
								const int32 DynamicPrimitiveIndex = DynamicPrimitivesIndices.Emplace(PrimitiveIndex, (1 << ViewIndex));
								PrimitiveIndexMap.Add(PrimitiveIndex, DynamicPrimitiveIndex);
							}
						}
					}

					if (IsParallelGatherDynamicRayTracingInstancesEnabled())
					{
						FDynamicPrimitiveIndexQueue* Queue = TaskData.Allocator.Create<FDynamicPrimitiveIndexQueue>(MoveTemp(DynamicPrimitivesIndices));

						TaskData.GatherDynamicRayTracingInstancesContextTasks.Reserve(TaskData.DynamicRayTracingInstancesContexts.Num());

						for (FDynamicRayTracingInstancesContext* DynamicRayTracingInstancesContext : TaskData.DynamicRayTracingInstancesContexts)
						{
							TaskData.GatherDynamicRayTracingInstancesContextTasks.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [DynamicRayTracingInstancesContext, Queue]
								{
									FTaskTagScope Scope(ETaskTag::EParallelRenderingThread);
									DynamicRayTracingInstancesContext->GatherDynamicRayTracingInstances(Queue);
								}));
						}
					}
					else
					{
						TaskData.DynamicRayTracingInstancesContexts.Last()->SetRenderThreadDynamicPrimitives(MoveTemp(DynamicPrimitivesIndices));
					}
				}, TaskData.GatherDynamicRayTracingInstancesPrerequisites, TaskPriority);
		}

		TaskData.bValid = true;
	}

	void BeginGatherDynamicRayTracingInstances(FGatherInstancesTaskData& TaskData)
	{
		if (!TaskData.bGatherDynamicRayTracingInstancesPrerequisitesTriggered)
		{
			TaskData.GatherDynamicRayTracingInstancesPrerequisites.Trigger();
			TaskData.bGatherDynamicRayTracingInstancesPrerequisitesTriggered = true;
		}
	}

	bool FinishGatherInstances(
		FRDGBuilder& GraphBuilder,
		FGatherInstancesTaskData& TaskData,
		FRayTracingScene& RayTracingScene,
		FRayTracingShaderBindingTable& RayTracingSBT)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_FinishGatherInstances);
		SCOPE_CYCLE_COUNTER(STAT_RayTracing_FinishGatherInstances);
		RDG_CSV_STAT_EXCLUSIVE_SCOPE(GraphBuilder, RayTracing_FinishGatherInstances);

		for (FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
		{
			// Ensure the finalize tasks have completed before continuing.
			// They register this frame's referenced geometry groups with GRayTracingGeometryManager, which reference-based residency consumes later on the render thread.
			// It must also be done before FDynamicRayTracingInstancesContext::Finish(...) which runs below.
			ViewTaskData.FinalizeGatherRelevantPrimitivesTask.Wait();
		}

		// Prepare ray tracing scene instance list
		checkf(TaskData.bValid, TEXT("Ray tracing relevant primitive list is expected to have been created before GatherRayTracingWorldInstancesForView() is called."));

		// Check that any invalidated cached uniform expressions have been updated on the rendering thread.
		// Normally this work is done through FMaterialRenderProxy::UpdateUniformExpressionCacheIfNeeded,
		// however ray tracing material processing (FMaterialShader::GetShaderBindings, which accesses UniformExpressionCache)
		// is done on task threads, therefore all work must be done here up-front as UpdateUniformExpressionCacheIfNeeded is not free-threaded.
		check(!FMaterialRenderProxy::HasDeferredUniformExpressionCacheRequests());

		RayTracingSBT.ResetDynamicAllocationData();
		RayTracingScene.LockCachedInstances();

		bool bAnyViewLightingChannelsUsingAHS = false;

		UE::Tasks::FTaskEvent AddInstancesTaskEvent{ UE_SOURCE_LOCATION };

		for (FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
		{
			// This adds final instances to the ray tracing scene and must be done before FRayTracingScene::BuildInitializationData().
			AddInstancesTaskEvent.AddPrerequisites(TaskData.AddInstancesPipe.Launch(UE_SOURCE_LOCATION,
				[&ViewTaskData, &RayTracingScene, &RayTracingSBT]
				{
					FTaskTagScope TaskTagScope(ETaskTag::EParallelRenderingThread);

					if (ViewTaskData.SceneOptions.bLightingChannelsUsingAHS)
					{
						RayTracingScene.LightingChannelAndMask &= ViewTaskData.LightingChannelAndMask;
					}

					// GRayTracingManager is shared by all views, so it must only be mutated from this serialized pipe.
					Nanite::GRayTracingManager.AddVisiblePrimitives(ViewTaskData.View, ViewTaskData.VisibleNaniteRayTracingPrimitives);

					ViewTaskData.View.VisibleRayTracingShaderBindings.Reserve(ViewTaskData.StaticPrimitives.Num() + ViewTaskData.NumCachedStaticVisibleShaderBindings);

					AddStaticInstancesToRayTracingScene(
						ViewTaskData.Scene,
						ViewTaskData.View,
						ViewTaskData.SceneOptions,
						ViewTaskData.StaticPrimitives,
						RayTracingScene,
						ViewTaskData.View.VisibleRayTracingShaderBindings);

					AddVisibleCachedInstances(
						ViewTaskData.View,
						ViewTaskData.Scene.RayTracingScene,
						ViewTaskData.Scene.RayTracingSBT,
						ViewTaskData.CachedStaticPrimitives,
						ViewTaskData.View.VisibleRayTracingShaderBindings);
				}, ViewTaskData.GatherRelevantStaticPrimitivesTask));

			bAnyViewLightingChannelsUsingAHS |= ViewTaskData.SceneOptions.bLightingChannelsUsingAHS;
		}

		FRayTracingDynamicGeometryUpdateManager* DynamicGeometryUpdateManager = TaskData.Scene.GetRayTracingDynamicGeometryUpdateManager();
		const int64 SharedBufferGenerationID = DynamicGeometryUpdateManager->BeginUpdate();

		{
			TaskData.GatherDynamicRayTracingInstancesTask.Wait();
			// Explicit wait on tasks instead of using nested tasks due to task retraction limitation
			// (this way render thread can help drain the shared dynamic primitive queue)
			UE::Tasks::Wait(TaskData.GatherDynamicRayTracingInstancesContextTasks);

			for (FDynamicRayTracingInstancesContext* DynamicRayTracingInstancesContext : TaskData.DynamicRayTracingInstancesContexts)
			{
				DynamicRayTracingInstancesContext->GatherDynamicRayTracingInstances_RenderThread();
				DynamicRayTracingInstancesContext->Finish(GraphBuilder.RHICmdList);
			}

			FSceneRenderer::DynamicReadBufferForRayTracing.Commit(GraphBuilder.RHICmdList);

			for (FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
			{
				ViewTaskData.Scene.GPUScene.UploadDynamicPrimitiveShaderDataForView(GraphBuilder, ViewTaskData.View, /*bRayTracing*/ true);
			}

			for (FDynamicRayTracingInstancesContext* DynamicRayTracingInstancesContext : TaskData.DynamicRayTracingInstancesContexts)
			{
				DynamicRayTracingInstancesContext->CollectRDGResources(GraphBuilder);
			}
		}

		DynamicGeometryUpdateManager->ScheduleUpdates(GraphBuilder, RayTracingScene.IsRayTracingFeedbackEnabled());

		// AddDynamicInstancesToRayTracingScene depends on these tasks because it derives each instance's mask and flags from the ray tracing mesh commands they build.
		// TODO: Could potentially move this off the render thread
		TArray<UE::Tasks::FTask, TInlineAllocator<8>> MeshBatchTasks;
		for (FDynamicRayTracingInstancesContext* DynamicRayTracingInstancesContext : TaskData.DynamicRayTracingInstancesContexts)
		{
			DynamicRayTracingInstancesContext->KickMeshBatchTasks(SharedBufferGenerationID);
			MeshBatchTasks.Append(DynamicRayTracingInstancesContext->GetMeshBatchTasks());
		}

		// This adds final dynamic instances to the ray tracing scene and must be done before FRayTracingScene::BuildInitializationData().
		UE::Tasks::FTask AddDynamicInstancesTask = TaskData.AddInstancesPipe.Launch(UE_SOURCE_LOCATION,
			[&TaskData, &RayTracingScene, &RayTracingSBT]
			{
				FTaskTagScope TaskTagScope(ETaskTag::EParallelRenderingThread);

				AddDynamicInstancesToRayTracingScene(TaskData, RayTracingScene, RayTracingSBT);
			}, MeshBatchTasks);

		AddInstancesTaskEvent.AddPrerequisites(AddDynamicInstancesTask);

		AddInstancesTaskEvent.Trigger();
		
		TaskData.DynamicShaderBindingsTask = UE::Tasks::Launch(UE_SOURCE_LOCATION,
			[&TaskData]()
			{
				FTaskTagScope TaskTagScope(ETaskTag::EParallelRenderingThread);
				for (FDynamicRayTracingInstancesContext* DynamicRayTracingInstancesContext : TaskData.DynamicRayTracingInstancesContexts)
				{
					DynamicRayTracingInstancesContext->EmitShaderBindings();
				}
			}, AddDynamicInstancesTask);

		// Scene init task can run only when all pre-init tasks are complete (including culling tasks that are spawned while adding instances)
		RayTracingScene.InitTask = UE::Tasks::Launch(UE_SOURCE_LOCATION,
			[&RayTracingScene, bLightingChannelsUsingAHS = bAnyViewLightingChannelsUsingAHS]()
			{
				FTaskTagScope TaskTagScope(ETaskTag::EParallelRenderingThread);

				TRACE_CPUPROFILER_EVENT_SCOPE(RayTracingSceneInitTask);
				RayTracingScene.BuildInitializationData(bLightingChannelsUsingAHS, GRayTracingDebugForceOpaque != 0, GRayTracingDebugDisableTriangleCull != 0);
			}, AddInstancesTaskEvent);

#if DO_CHECK
		// Wait for static gathering and dynamic reference registration without blocking scene initialization.
		TaskData.ValidateGeometryGroupReferencesTask = UE::Tasks::Launch(UE_SOURCE_LOCATION,
			[&TaskData]()
			{
				FTaskTagScope TaskTagScope(ETaskTag::EParallelRenderingThread);
				TRACE_CPUPROFILER_EVENT_SCOPE(ValidateGeometryGroupReferences);

				for (const FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
				{
					for (const TSet<RayTracing::FGeometryGroupHandle>& GeometryGroupHandles : ViewTaskData.ReferencedGeometryGroupsToCheck)
					{
						for (RayTracing::FGeometryGroupHandle GeometryGroupHandle : GeometryGroupHandles)
						{
							ensure(((FRayTracingGeometryManager*)GRayTracingGeometryManager)->IsGeometryGroupReferenced(GeometryGroupHandle));
						}
					}
				}
			}, AddInstancesTaskEvent);
#endif

		// Finalizing VisibleRayTracingShaderBindings can run only when all pre-init tasks are complete (including culling tasks that are spawned while adding instances)
		TaskData.VisibleRayTracingShaderBindingsFinalizeTask = UE::Tasks::Launch(UE_SOURCE_LOCATION,
			[&TaskData, &RayTracingSBT]
			{
				FTaskTagScope TaskTagScope(ETaskTag::EParallelRenderingThread);

				{
					TRACE_CPUPROFILER_EVENT_SCOPE(DeduplicateVisibleShaderBindings);

					int32 TotalNumBindings = 0;

					for (const FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
					{
						TotalNumBindings += ViewTaskData.View.VisibleRayTracingShaderBindings.Num();
					}

					// Deduplicate all the written SBT record indices by using bit array and checking the written indices into the SBT table
					TBitArray<> ProcessedSBTAllocations(false, RayTracingSBT.GetNumGeometrySegments() * RAY_TRACING_NUM_SHADER_SLOTS);
					TArray<FRayTracingShaderBindingData> DeduplicatedVisibleShaderBindingData;
					DeduplicatedVisibleShaderBindingData.Reserve(TotalNumBindings);

					for (const FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
					{
						for (FRayTracingShaderBindingData& VisibleBinding : ViewTaskData.View.VisibleRayTracingShaderBindings)
						{
							FBitReference BitReference = ProcessedSBTAllocations[VisibleBinding.SBTRecordIndex];
							if (!BitReference)
							{
								BitReference = true;
								DeduplicatedVisibleShaderBindingData.Add(VisibleBinding);
							}
						}
					}
					TaskData.VisibleShaderBindings = MoveTemp(DeduplicatedVisibleShaderBindingData);
				}
			}, AddInstancesTaskEvent);

		return true;
	}

	void WaitForDynamicBindings(FGatherInstancesTaskData& TaskData)
	{
		UE::Tasks::Wait(TaskData.DynamicShaderBindingsTask);
	}

	bool FinishGatherVisibleShaderBindings(FGatherInstancesTaskData& TaskData)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(RayTracing_FinishGatherVisibleShaderBindings);

		TaskData.VisibleRayTracingShaderBindingsFinalizeTask.Wait();

		// calculate total number of visible shader bindings
		int32 NumVisibleShaderBindings = TaskData.VisibleShaderBindings.Num();

		for (FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
		{
			for (int32 TaskIndex = 0; TaskIndex < ViewTaskData.View.DynamicRayTracingShaderBindingsPerTask.Num(); TaskIndex++)
			{
				NumVisibleShaderBindings += ViewTaskData.View.DynamicRayTracingShaderBindingsPerTask[TaskIndex]->Num();
			}
		}

		// reserve enough space to avoid multiple realloc
		TaskData.VisibleShaderBindings.Reserve(NumVisibleShaderBindings);

		// actually merge dynamic bindings into the main array
		for (FGatherInstancesViewTaskData& ViewTaskData : TaskData.ViewTaskDatas)
		{
			for (int32 TaskIndex = 0; TaskIndex < ViewTaskData.View.DynamicRayTracingShaderBindingsPerTask.Num(); TaskIndex++)
			{
				TaskData.VisibleShaderBindings.Append(*ViewTaskData.View.DynamicRayTracingShaderBindingsPerTask[TaskIndex]);
			}

			ViewTaskData.View.DynamicRayTracingShaderBindingsPerTask.Empty();
		}

		// Even though task dependencies are setup so all work is done by this point, we still have to wait on the
		// pipe to clear out its internal state. Otherwise it can assert that it still has work at shutdown.
		TaskData.AddInstancesPipe.WaitUntilEmpty();
		TaskData.FinalizeGatherRelevantPrimitivesPipe.WaitUntilEmpty();

#if DO_CHECK
		// Complete validation before its captured task data is released or the reference mask is reset.
		TaskData.ValidateGeometryGroupReferencesTask.Wait();
#endif

		return true;
	}

	TConstArrayView<FRayTracingShaderBindingData> GetVisibleShaderBindings(FGatherInstancesTaskData& TaskData)
	{
		return TaskData.VisibleShaderBindings;
	}

	bool ShouldExcludeDecals()
	{
		return GRayTracingExcludeDecals != 0;
	}
}

static_assert(std::is_trivially_destructible_v<RayTracing::FRelevantPrimitive>, "FRelevantPrimitive must be trivially destructible");
template <> struct TIsPODType<RayTracing::FRelevantPrimitive> { enum { Value = true }; }; // Necessary to use TChunkedArray::CopyToLinearArray

#endif //RHI_RAYTRACING
 //RHI_RAYTRACING
