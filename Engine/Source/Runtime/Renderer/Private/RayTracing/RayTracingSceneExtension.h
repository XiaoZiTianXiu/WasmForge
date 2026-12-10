// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIDefinitions.h"

#if RHI_RAYTRACING

#include "SceneExtensions.h"
#include "PersistentPrimitiveIndex.h"
#include "SceneRenderingAllocator.h"
#include "ScenePrivateBase.h"
#include "PrimitiveSceneProxy.h"
#include "RayTracing/RayTracingScene.h"
#include "RayTracingGeometryManagerTypes.h"
#include "Experimental/Containers/RobinHoodHashTable.h"
#include "Templates/PimplPtr.h"

class FPrimitiveSceneInfo;
class FRayTracingDynamicGeometryUpdateManager;

class FRayTracingSceneExtension : public ISceneExtension
{
	DECLARE_SCENE_EXTENSION(RENDERER_API, FRayTracingSceneExtension);

public:
	struct FPrimitiveRayTracingData
	{
		bool bDrawInGame : 1 = false;
		bool bRayTracingFarField : 1 = false;
		bool bRetainWhileHidden : 1 = false;
		bool bIsVisibleInSceneCaptures : 1 = false;
		bool bIsVisibleInSceneCapturesOnly : 1 = false;
		bool bHasRayTracingRepresentation : 1 = false;
		uint8 LightingChannelMask : 3 = 0;
		ERayTracingProxyType ProxyGeometryType = ERayTracingProxyType::None;
		RayTracing::FGeometryGroupHandle RayTracingGeometryGroupHandle;
	};
	static_assert(sizeof(FPrimitiveRayTracingData) == 8, "Increasing the size of FPrimitiveRayTracingData will negatively affect performance of ray tracing instance gathering.");

	explicit FRayTracingSceneExtension(FScene& InScene);

	static bool ShouldCreateExtension(FScene& Scene);
	virtual ISceneExtensionUpdater* CreateUpdater() override;

	FRayTracingScene& GetHeterogeneousVolumesRayTracingScene()
	{
		return HeterogeneousVolumesRayTracingScene;
	}

	FRayTracingDynamicGeometryUpdateManager* GetDynamicGeometryUpdateManager()
	{
		return DynamicGeometryUpdateManager.Get();
	}

	/**
	 * Primitives whose cached ray tracing data was removed and must be re-cached during the next scene update, indexed by persistent primitive index.
	 * Stand-in for FScenePrimitiveData::FDataArrayDirty, which doesn't exist in this branch. Render thread only.
	 */
	class FCachedRayTracingDataDirty
	{
	public:
		void MarkDirty(FPersistentPrimitiveIndex PersistentIndex)
		{
			checkf(PersistentIndex.IsValid() && PersistentIndex.Index < DirtyBits.Num(), TEXT("Invalid persistent primitive index %d (max %d)"), PersistentIndex.Index, DirtyBits.Num());
			DirtyBits[PersistentIndex.Index] = true;
		}

		void ClearDirty(FPersistentPrimitiveIndex PersistentIndex)
		{
			if (PersistentIndex.IsValid() && PersistentIndex.Index < DirtyBits.Num())
			{
				DirtyBits[PersistentIndex.Index] = false;
			}
		}

		// Must be kept in sync with the persistent primitive index range of the scene.
		void SetMaxPersistentPrimitiveIndex(int32 MaxPersistentPrimitiveIndex)
		{
			DirtyBits.SetNum(MaxPersistentPrimitiveIndex, false);
		}

		void Reset()
		{
			DirtyBits.SetRange(0, DirtyBits.Num(), false);
		}

	private:
		friend class FRayTracingSceneExtension;

		TBitArray<> DirtyBits;
	};

	FCachedRayTracingDataDirty CachedRayTracingData;

	/**
	 * Collects the primitives in CachedRayTracingData plus AdditionalSceneInfos (without duplicates) into OutSceneInfos and clears CachedRayTracingData.
	 * Primitives that were removed from the scene are skipped.
	 */
	void ConsumeDirtyCachedRayTracingData(TConstArrayView<FPrimitiveSceneInfo*> AdditionalSceneInfos, TArray<FPrimitiveSceneInfo*, SceneRenderingAllocator>& OutSceneInfos);

	// Indexed by persistent primitive index, filled when a primitive is added (FRayTracingSceneExtensionUpdater::PostSceneUpdate).
	TPrimitiveIdBasedArray<FPrimitiveRayTracingData> PrimitiveRayTracingDatas;

	// Written from the ParallelFor in FPrimitiveSceneInfo::CacheRayTracingPrimitives.
	TPrimitiveIdBasedArray<ERayTracingPrimitiveFlags> PrimitiveRayTracingFlags;

	FScenePrimitiveBitArray RelevantToPathTracing;

	// Cached FHashElementId into FScene::PrimitiveRayTracingGroups, refreshed only when a primitive is added.
	// That is sufficient because a group entry is destroyed (and its element id recycled) only when its last member primitive is removed,
	// so no live primitive can hold a recycled id.
	TPrimitiveIdBasedArray<Experimental::FHashElementId> PrimitiveRayTracingGroupIds;

	/**
	 * Resizes the per-primitive arrays. Called right after persistent primitive indices are allocated, since FScene::Update reads
	 * RelevantToPathTracing for newly added primitives before PostSceneUpdate. Keeps the allocation when the max index shrinks, since it regrows with streaming.
	 */
	void SetMaxPersistentPrimitiveIndex(int32 MaxPersistentPrimitiveIndex);

	/** Updates bDrawInGame and invalidates the path traced output if the primitive's relevance to path tracing changed. Render thread only. */
	void UpdateDrawInGame(FPersistentPrimitiveIndex ScenePrimitiveId, const FPrimitiveSceneProxy* SceneProxy);

#if DO_CHECK
	void CheckPrimitiveRayTracingData(FPersistentPrimitiveIndex ScenePrimitiveId, const FPrimitiveSceneProxy* SceneProxy) const;
#endif

private:
	friend class FRayTracingSceneExtensionUpdater;

	FRayTracingScene HeterogeneousVolumesRayTracingScene;

	TPimplPtr<FRayTracingDynamicGeometryUpdateManager> DynamicGeometryUpdateManager;
};

#endif // RHI_RAYTRACING
