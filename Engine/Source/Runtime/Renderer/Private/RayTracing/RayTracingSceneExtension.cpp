// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RayTracing/RayTracingSceneExtension.h"

#if RHI_RAYTRACING

#include "ScenePrimitiveUpdates.h"
#include "ScenePrivate.h"
#include "Nanite/NaniteRayTracing.h"
#include "RayTracingDynamicGeometryUpdateManager.h"
#include "Rendering/RayTracingGeometryManager.h"
#include "RenderUtils.h"

IMPLEMENT_SCENE_EXTENSION(FRayTracingSceneExtension);

static void FillPrimitiveRayTracingData(FRayTracingSceneExtension::FPrimitiveRayTracingData& OutPrimitiveRayTracingData, const FPrimitiveSceneProxy* SceneProxy)
{
	OutPrimitiveRayTracingData.bDrawInGame = SceneProxy->IsDrawnInGame();
	OutPrimitiveRayTracingData.bRayTracingFarField = SceneProxy->IsRayTracingFarField();
	OutPrimitiveRayTracingData.bRetainWhileHidden = SceneProxy->CastsHiddenShadow() || SceneProxy->AffectsIndirectLightingWhileHidden();
	OutPrimitiveRayTracingData.bIsVisibleInSceneCaptures = !SceneProxy->IsHiddenInSceneCapture();
	OutPrimitiveRayTracingData.bIsVisibleInSceneCapturesOnly = SceneProxy->IsVisibleInSceneCaptureOnly();
	OutPrimitiveRayTracingData.LightingChannelMask = SceneProxy->GetLightingChannelMask();
	OutPrimitiveRayTracingData.bHasRayTracingRepresentation = SceneProxy->HasRayTracingRepresentation();
	OutPrimitiveRayTracingData.RayTracingGeometryGroupHandle = SceneProxy->GetRayTracingGeometryGroupHandle();
	OutPrimitiveRayTracingData.ProxyGeometryType = SceneProxy->GetRayTracingProxyType();
}

static bool IsRelevantToPathTracing(const FRayTracingSceneExtension::FPrimitiveRayTracingData& PrimitiveRayTracingData, const FPrimitiveSceneProxy* SceneProxy)
{
	return SceneProxy->IsRayTracingRelevant()
		&& SceneProxy->IsVisibleInRayTracing()
		&& (PrimitiveRayTracingData.bDrawInGame || PrimitiveRayTracingData.bRetainWhileHidden)
		&& SceneProxy->ShouldRenderInMainPass();
}

static Experimental::FHashElementId GetSceneRayTracingGroupId(const FScene& Scene, const FPrimitiveSceneProxy* SceneProxy)
{
	Experimental::FHashElementId SceneRayTracingGroupId;
	const int32 RayTracingGroupId = SceneProxy->GetRayTracingGroupId();
	if (RayTracingGroupId != -1)
	{
		SceneRayTracingGroupId = Scene.PrimitiveRayTracingGroups.FindId(RayTracingGroupId);
	}

	return SceneRayTracingGroupId;
}

#if DO_CHECK

void FRayTracingSceneExtension::CheckPrimitiveRayTracingData(FPersistentPrimitiveIndex ScenePrimitiveId, const FPrimitiveSceneProxy* SceneProxy) const
{
	const FPrimitiveRayTracingData& PrimitiveRayTracingData = PrimitiveRayTracingDatas[ScenePrimitiveId];

	check(PrimitiveRayTracingData.RayTracingGeometryGroupHandle == SceneProxy->GetRayTracingGeometryGroupHandle());
	check(PrimitiveRayTracingData.bDrawInGame == SceneProxy->IsDrawnInGame());
	check(PrimitiveRayTracingData.bRayTracingFarField == SceneProxy->IsRayTracingFarField());
	check(PrimitiveRayTracingData.bRetainWhileHidden == (SceneProxy->CastsHiddenShadow() || SceneProxy->AffectsIndirectLightingWhileHidden()));
	check(PrimitiveRayTracingData.bIsVisibleInSceneCaptures == !SceneProxy->IsHiddenInSceneCapture());
	check(PrimitiveRayTracingData.bIsVisibleInSceneCapturesOnly == SceneProxy->IsVisibleInSceneCaptureOnly());
	check(PrimitiveRayTracingData.LightingChannelMask == SceneProxy->GetLightingChannelMask());
	check(PrimitiveRayTracingData.bHasRayTracingRepresentation == SceneProxy->HasRayTracingRepresentation());
	check(PrimitiveRayTracingData.ProxyGeometryType == SceneProxy->GetRayTracingProxyType());

	check(RelevantToPathTracing[ScenePrimitiveId] == IsRelevantToPathTracing(PrimitiveRayTracingData, SceneProxy));

	check(PrimitiveRayTracingGroupIds[ScenePrimitiveId] == GetSceneRayTracingGroupId(Scene, SceneProxy));
}

#endif // DO_CHECK

class FRayTracingSceneExtensionUpdater : public ISceneExtensionUpdater
{
	DECLARE_SCENE_EXTENSION_UPDATER(FRayTracingSceneExtensionUpdater, FRayTracingSceneExtension);

public:
	FRayTracingSceneExtensionUpdater(FRayTracingSceneExtension& InExtension)
		: Extension(InExtension)
	{
	}

	virtual void PreSceneUpdate(FRDGBuilder& GraphBuilder, const FScenePreUpdateChangeSet& ChangeSet) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FRayTracingSceneExtensionUpdater::PreSceneUpdate);

		check(ChangeSet.RemovedPrimitiveIds.Num() == ChangeSet.RemovedPrimitiveSceneInfos.Num());

		for (int32 Index = 0; Index < ChangeSet.RemovedPrimitiveIds.Num(); ++Index)
		{
			const FPersistentPrimitiveIndex ScenePrimitiveId = ChangeSet.RemovedPrimitiveIds[Index];

			UnregisterRemovedPrimitive(ChangeSet.RemovedPrimitiveSceneInfos[Index], Extension.PrimitiveRayTracingDatas[ScenePrimitiveId]);

			if (Extension.RelevantToPathTracing[ScenePrimitiveId])
			{
				bNeedPathTracedInvalidation = true;

				// Persistent ids are reused, so don't leave the bit set for the next occupant of this slot.
				Extension.RelevantToPathTracing[ScenePrimitiveId] = false;
			}
		}
	}

	virtual void PostSceneUpdate(FRDGBuilder& GraphBuilder, const FScenePostUpdateChangeSet& ChangeSet) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FRayTracingSceneExtensionUpdater::PostSceneUpdate);

		for (FPrimitiveSceneInfo* PrimitiveSceneInfo : ChangeSet.AddedPrimitiveSceneInfos)
		{
			const FPersistentPrimitiveIndex ScenePrimitiveId = PrimitiveSceneInfo->GetPersistentIndex();
			const FPrimitiveSceneProxy* SceneProxy = PrimitiveSceneInfo->Proxy;

			FRayTracingSceneExtension::FPrimitiveRayTracingData& PrimitiveRayTracingData = Extension.PrimitiveRayTracingDatas[ScenePrimitiveId];
			FillPrimitiveRayTracingData(PrimitiveRayTracingData, SceneProxy);

			RegisterAddedPrimitive(PrimitiveSceneInfo, PrimitiveRayTracingData);

			// Persistent ids are reused, so clear the flags left behind by the previous occupant of this slot.
			Extension.PrimitiveRayTracingFlags[ScenePrimitiveId] = ERayTracingPrimitiveFlags::None;

			Extension.PrimitiveRayTracingGroupIds[ScenePrimitiveId] = GetSceneRayTracingGroupId(Extension.Scene, SceneProxy);

			const bool bIsRelevantToPathTracing = IsRelevantToPathTracing(PrimitiveRayTracingData, SceneProxy);
			Extension.RelevantToPathTracing[ScenePrimitiveId] = bIsRelevantToPathTracing;
			bNeedPathTracedInvalidation |= bIsRelevantToPathTracing;
		}

		if (bNeedPathTracedInvalidation)
		{
			Extension.Scene.InvalidatePathTracedOutput();
		}
	}

private:
	void RegisterAddedPrimitive(FPrimitiveSceneInfo* PrimitiveSceneInfo, const FRayTracingSceneExtension::FPrimitiveRayTracingData& PrimitiveRayTracingData)
	{
		if (!PrimitiveRayTracingData.bHasRayTracingRepresentation)
		{
			return;
		}

		FPrimitiveSceneProxy* SceneProxy = PrimitiveSceneInfo->Proxy;

		if (!PrimitiveRayTracingData.RayTracingGeometryGroupHandle.IsNull())
		{
			// TODO: investigate registering proxy when data is actually cached (for example, in FPrimitiveSceneInfo::CacheRayTracingPrimitives(...))
			((FRayTracingGeometryManager*)GRayTracingGeometryManager)->RegisterProxyWithCachedRayTracingState(SceneProxy, PrimitiveRayTracingData.RayTracingGeometryGroupHandle);
		}

		if (SceneProxy->IsNaniteMesh())
		{
			Nanite::GRayTracingManager.Add(PrimitiveSceneInfo);
		}
	}

	void UnregisterRemovedPrimitive(FPrimitiveSceneInfo* PrimitiveSceneInfo, const FRayTracingSceneExtension::FPrimitiveRayTracingData& PrimitiveRayTracingData)
	{
		FPrimitiveSceneProxy* SceneProxy = PrimitiveSceneInfo->Proxy;

		ensureMsgf(PrimitiveRayTracingData.bHasRayTracingRepresentation == SceneProxy->HasRayTracingRepresentation(),
			TEXT("Stale bHasRayTracingRepresentation detected. Primitive might have missed requests to update cached ray tracing state."));

		if (!PrimitiveRayTracingData.bHasRayTracingRepresentation)
		{
			return;
		}

		if (!PrimitiveRayTracingData.RayTracingGeometryGroupHandle.IsNull())
		{
			((FRayTracingGeometryManager*)GRayTracingGeometryManager)->UnregisterProxyWithCachedRayTracingState(SceneProxy, PrimitiveRayTracingData.RayTracingGeometryGroupHandle);
		}

		if (SceneProxy->IsNaniteMesh())
		{
			Nanite::GRayTracingManager.Remove(PrimitiveSceneInfo);
		}
	}

	FRayTracingSceneExtension& Extension;

	bool bNeedPathTracedInvalidation = false;
};

FRayTracingSceneExtension::FRayTracingSceneExtension(FScene& InScene)
	: ISceneExtension(InScene)
{
	DynamicGeometryUpdateManager = MakePimpl<FRayTracingDynamicGeometryUpdateManager>();
}

bool FRayTracingSceneExtension::ShouldCreateExtension(FScene& Scene)
{
	return IsRayTracingAllowed();
}

ISceneExtensionUpdater* FRayTracingSceneExtension::CreateUpdater()
{
	return new FRayTracingSceneExtensionUpdater(*this);
}

void FRayTracingSceneExtension::SetMaxPersistentPrimitiveIndex(int32 MaxPersistentPrimitiveIndex)
{
	CachedRayTracingData.SetMaxPersistentPrimitiveIndex(MaxPersistentPrimitiveIndex);

	PrimitiveRayTracingDatas.SetNum(MaxPersistentPrimitiveIndex, EAllowShrinking::No);
	PrimitiveRayTracingFlags.SetNum(MaxPersistentPrimitiveIndex, EAllowShrinking::No);
	RelevantToPathTracing.SetNum(MaxPersistentPrimitiveIndex, false);
	PrimitiveRayTracingGroupIds.SetNum(MaxPersistentPrimitiveIndex, EAllowShrinking::No);
}

void FRayTracingSceneExtension::UpdateDrawInGame(FPersistentPrimitiveIndex ScenePrimitiveId, const FPrimitiveSceneProxy* SceneProxy)
{
	check(IsInRenderingThread());

	FPrimitiveRayTracingData& PrimitiveRayTracingData = PrimitiveRayTracingDatas[ScenePrimitiveId];
	PrimitiveRayTracingData.bDrawInGame = SceneProxy->IsDrawnInGame();

	const bool bIsRelevantToPathTracing = IsRelevantToPathTracing(PrimitiveRayTracingData, SceneProxy);
	if (RelevantToPathTracing[ScenePrimitiveId] != bIsRelevantToPathTracing)
	{
		RelevantToPathTracing[ScenePrimitiveId] = bIsRelevantToPathTracing;
		Scene.InvalidatePathTracedOutput();
	}
}

void FRayTracingSceneExtension::ConsumeDirtyCachedRayTracingData(TConstArrayView<FPrimitiveSceneInfo*> AdditionalSceneInfos, TArray<FPrimitiveSceneInfo*, SceneRenderingAllocator>& OutSceneInfos)
{
	SCOPED_NAMED_EVENT(FRayTracingSceneExtension_ConsumeDirtyCachedRayTracingData, FColor::Emerald);

	check(IsInRenderingThread());

	// Merging both sources into the dirty bits removes duplicates, since caching a primitive that is already cached isn't allowed.
	for (FPrimitiveSceneInfo* SceneInfo : AdditionalSceneInfos)
	{
		CachedRayTracingData.MarkDirty(SceneInfo->GetPersistentIndex());
	}

	OutSceneInfos.Reserve(OutSceneInfos.Num() + AdditionalSceneInfos.Num());

	for (TConstSetBitIterator<> BitIt(CachedRayTracingData.DirtyBits); BitIt; ++BitIt)
	{
		const int32 PrimitiveIndex = Scene.GetPrimitiveIndex(FPersistentPrimitiveIndex{ BitIt.GetIndex() });

		if (PrimitiveIndex != INDEX_NONE)
		{
			OutSceneInfos.Add(Scene.Primitives[PrimitiveIndex]);
		}
	}

	CachedRayTracingData.Reset();
}

#endif // RHI_RAYTRACING
