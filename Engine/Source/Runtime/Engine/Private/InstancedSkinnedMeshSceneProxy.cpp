// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InstancedSkinnedMeshSceneProxy.h"
#include "ComponentRecreateRenderStateContext.h"
#include "Elements/SMInstance/SMInstanceElementData.h"
#include "Rendering/SkeletalMeshRenderData.h"

#if ENABLE_MESH_COMPONENT_DEBUG_RENDERING
#include "MeshComponentDebugRendering.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "SceneView.h"
#endif // ENABLE_MESH_COMPONENT_DEBUG_RENDERING

FInstancedSkinnedMeshData::FInstancedSkinnedMeshData(const FInstancedSkinnedMeshSceneProxyDesc& InMeshDesc)
{
	InstanceMinDrawDistance     = InMeshDesc.InstanceMinDrawDistance;
	InstanceStartCullDistance   = InMeshDesc.InstanceStartCullDistance;
	InstanceEndCullDistance     = InMeshDesc.InstanceEndCullDistance;
	InstanceDataSceneProxy      = InMeshDesc.InstanceDataSceneProxy;
	AnimationMinScreenSize      = InMeshDesc.AnimationMinScreenSize;

#if ENABLE_MESH_COMPONENT_DEBUG_RENDERING
	DebugDrawCollisionGeometry	= InMeshDesc.DebugDrawCollisionGeometry;
	CollisionTraceFlag			= InMeshDesc.CollisionTraceFlag;
	CollisionResponseToChannels	= InMeshDesc.CollisionResponseToChannels;
#endif
}

bool FInstancedSkinnedMeshData::GetInstanceDrawDistanceMinMax(FVector2f& OutCullRange) const
{
	if (InstanceEndCullDistance > 0)
	{
		OutCullRange = FVector2f(float(InstanceMinDrawDistance), float(InstanceEndCullDistance));
		return true;
	}
	else
	{
		OutCullRange = FVector2f(0.0f);
		return false;
	}
}

void FInstancedSkinnedMeshData::SetInstanceCullDistance_RenderThread(float StartCullDistance, float EndCullDistance)
{
	InstanceStartCullDistance = StartCullDistance;
	InstanceEndCullDistance = EndCullDistance;
}

FNaniteInstancedSkinnedMeshSceneProxy::FNaniteInstancedSkinnedMeshSceneProxy(const Nanite::FMaterialAudit& MaterialAudit, const FInstancedSkinnedMeshSceneProxyDesc& InMeshDesc, FSkeletalMeshRenderData* InRenderData)
	: Super(MaterialAudit, InMeshDesc, InRenderData, false /* bAllowScale */)
	, Data(InMeshDesc)
{
#if WITH_EDITOR
	const bool bSupportInstancePicking = HasPerInstanceHitProxies() && SMInstanceElementDataUtil::SMInstanceElementsEnabled();
	HitProxyMode = bSupportInstancePicking ? EHitProxyMode::PerInstance : EHitProxyMode::MaterialSection;

	if (HitProxyMode == EHitProxyMode::PerInstance)
	{
		if (InMeshDesc.SelectedInstances.Find(true) != INDEX_NONE)
		{
			bHasSelectedInstances = true;
			SetSelection_GameThread(true);
		}
	}
#endif

	bAlwaysHasVelocity = true;
	bInstancedSkinnedMesh = true;
	bDynamicRayTracingGeometry = false;

	SetupInstanceSceneDataBuffers(Data.InstanceDataSceneProxy->GeInstanceSceneDataBuffers());
}

FInstancedSkinnedMeshSceneProxy::FInstancedSkinnedMeshSceneProxy(const FInstancedSkinnedMeshSceneProxyDesc& InMeshDesc, FSkeletalMeshRenderData* InRenderData)
	: Super(InMeshDesc, InRenderData)
	, Data(InMeshDesc)
{
#if WITH_EDITOR
	if (InMeshDesc.SelectedInstances.Find(true) != INDEX_NONE)
	{
		bHasSelectedInstances = true;
		SetSelection_GameThread(true);
	}
#endif

	bAlwaysHasVelocity = true;
	bInstancedSkinnedMesh = true;
	bUseGpuLodSelection = NumLODs > 1 && InMeshDesc.bUseGpuLodSelection && (InMeshDesc.bRenderStatic || InRenderData->HasUnifiedBoneMap());

	SetupInstanceSceneDataBuffers(Data.InstanceDataSceneProxy->GeInstanceSceneDataBuffers());
}

#if ENABLE_MESH_COMPONENT_DEBUG_RENDERING

namespace UE::InstancedSkinnedMesh::Private
{
	// True if a collision draw will fire for this proxy in the given view.
	static bool ShouldShowCollision(
		const FPrimitiveSceneProxy& Proxy,
		const FInstancedSkinnedMeshData& Data,
		const FEngineShowFlags& EngineShowFlags)
	{
		if (!Data.DebugDrawCollisionGeometry.IsValid())
		{
			return false;
		}

		bool bDrawSimple = false;
		bool bDrawComplex = false;
		const bool bInCollisionView = UE::MeshComponentDebugRender::IsCollisionView(
			Proxy, EngineShowFlags, Data.CollisionTraceFlag, Data.CollisionResponseToChannels,
			bDrawSimple, bDrawComplex);

		const bool bDrawSimpleWireframeCollision = EngineShowFlags.Collision && Proxy.IsCollisionEnabled()
			&& Data.CollisionTraceFlag != CTF_UseComplexAsSimple;

		return (bInCollisionView && bDrawSimple) || bDrawSimpleWireframeCollision;
	}

	static void DrawCollision(
		const FPrimitiveSceneProxy& Proxy,
		const FInstancedSkinnedMeshData& Data,
		const TArray<const FSceneView*>& Views,
		const FSceneViewFamily& ViewFamily,
		uint32 VisibilityMap,
		FMeshElementCollector& Collector)
	{
		if (!Data.DebugDrawCollisionGeometry.IsValid() || !Data.InstanceDataSceneProxy.IsValid())
		{
			return;
		}

		UE::MeshComponentDebugRender::DrawInstancedSkinnedMeshCollision(
			Proxy, Views, ViewFamily, VisibilityMap, Collector,
			*Data.DebugDrawCollisionGeometry,
			Data.CollisionTraceFlag,
			Data.CollisionResponseToChannels);
	}
}

void FNaniteInstancedSkinnedMeshSceneProxy::GetDynamicMeshElements(
	const TArray<const FSceneView*>& Views,
	const FSceneViewFamily& ViewFamily,
	uint32 VisibilityMap,
	FMeshElementCollector& Collector) const
{
	const FEngineShowFlags& EngineShowFlags = ViewFamily.EngineShowFlags;

	bool bDrawSimpleCollision = false;
	bool bDrawComplexCollision = false;
	const bool bInCollisionView = UE::MeshComponentDebugRender::IsCollisionView(
		*this, EngineShowFlags, Data.CollisionTraceFlag, Data.CollisionResponseToChannels,
		bDrawSimpleCollision, bDrawComplexCollision);

	// Collision view modes show collision instead of the mesh; the wireframe overlay is additive.
	if (!bInCollisionView)
	{
		Super::GetDynamicMeshElements(Views, ViewFamily, VisibilityMap, Collector);
	}

	UE::InstancedSkinnedMesh::Private::DrawCollision(*this, Data, Views, ViewFamily, VisibilityMap, Collector);
}

FPrimitiveViewRelevance FNaniteInstancedSkinnedMeshSceneProxy::GetViewRelevance(const FSceneView* View) const
{
	FPrimitiveViewRelevance Result = Super::GetViewRelevance(View);

	// Force dynamic relevance so GetDynamicMeshElements is invoked when collision will draw.
	if (View && View->Family && UE::InstancedSkinnedMesh::Private::ShouldShowCollision(*this, Data, View->Family->EngineShowFlags))
	{
		Result.bDrawRelevance = true;
		Result.bDynamicRelevance = true;
	}

	return Result;
}

void FInstancedSkinnedMeshSceneProxy::GetDynamicMeshElements(
	const TArray<const FSceneView*>& Views,
	const FSceneViewFamily& ViewFamily,
	uint32 VisibilityMap,
	FMeshElementCollector& Collector) const
{
	const FEngineShowFlags& EngineShowFlags = ViewFamily.EngineShowFlags;

	bool bDrawSimpleCollision = false;
	bool bDrawComplexCollision = false;
	const bool bInCollisionView = UE::MeshComponentDebugRender::IsCollisionView(
		*this, EngineShowFlags, Data.CollisionTraceFlag, Data.CollisionResponseToChannels,
		bDrawSimpleCollision, bDrawComplexCollision);

	if (!bInCollisionView)
	{
		Super::GetDynamicMeshElements(Views, ViewFamily, VisibilityMap, Collector);
	}

	UE::InstancedSkinnedMesh::Private::DrawCollision(*this, Data, Views, ViewFamily, VisibilityMap, Collector);
}

FPrimitiveViewRelevance FInstancedSkinnedMeshSceneProxy::GetViewRelevance(const FSceneView* View) const
{
	FPrimitiveViewRelevance Result = Super::GetViewRelevance(View);

	if (View && View->Family && UE::InstancedSkinnedMesh::Private::ShouldShowCollision(*this, Data, View->Family->EngineShowFlags))
	{
		Result.bDrawRelevance = true;
		Result.bDynamicRelevance = true;
	}

	return Result;
}

#endif // ENABLE_MESH_COMPONENT_DEBUG_RENDERING
