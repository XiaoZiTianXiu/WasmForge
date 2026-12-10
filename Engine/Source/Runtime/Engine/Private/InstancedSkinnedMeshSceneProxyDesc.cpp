// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InstancedSkinnedMeshSceneProxyDesc.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "InstancedSkeletalMeshObject.h"
#include "InstancedSkinnedMeshSceneProxy.h"
#include "Rendering/NaniteResourcesHelper.h"
#include "Rendering/SkeletalMeshRenderData.h"
#if ENABLE_MESH_COMPONENT_DEBUG_RENDERING
#include "PhysicsEngine/BodySetup.h"
#endif

FSkeletalMeshObject* FInstancedSkinnedMeshSceneProxyDesc::CreateMeshObject(const FInstancedSkinnedMeshSceneProxyDesc& InMeshDesc, FSkeletalMeshRenderData* InRenderData, ERHIFeatureLevel::Type InFeatureLevel)
{
	if (InMeshDesc.ShouldNaniteSkin())
	{
		return new FInstancedSkeletalMeshObject(InMeshDesc, InRenderData, InFeatureLevel, FInstancedSkeletalMeshObject::EType::Nanite);
	}
	else if (InMeshDesc.bRenderStatic)
	{
		return new FInstancedSkeletalMeshObject(InMeshDesc, InRenderData, InFeatureLevel, FInstancedSkeletalMeshObject::EType::Static);
	}
	else if (!InMeshDesc.ShouldCPUSkin() && IsGPUSkinSceneExtensionEnabled())
	{
		return new FInstancedSkeletalMeshObject(InMeshDesc, InRenderData, InFeatureLevel, FInstancedSkeletalMeshObject::EType::GPUSkin);
	}
	return nullptr;
}

FPrimitiveSceneProxy* FInstancedSkinnedMeshSceneProxyDesc::CreateSceneProxy(const FInstancedSkinnedMeshSceneProxyDesc& Desc, bool bHideSkin, bool bShouldNaniteSkin, bool bIsEnabled)
{
	LLM_SCOPE(ELLMTag::SkeletalMesh);
	FPrimitiveSceneProxy* Result = nullptr;
	FSkeletalMeshRenderData* SkelMeshRenderData = Desc.GetSkinnedAsset()->GetResourceForRendering();

	FSkeletalMeshObject* MeshObject = Desc.MeshObject;

	// Only create a scene proxy for rendering if properly initialized
	if (SkelMeshRenderData &&
		SkelMeshRenderData->LODRenderData.IsValidIndex(Desc.PredictedLODLevel) &&
		!bHideSkin &&
		MeshObject)
	{
		if (bIsEnabled)
		{
			if (bShouldNaniteSkin)
			{
				Nanite::FMaterialAudit NaniteMaterials{};
				const bool bSetMaterialUsageFlags = true;
				Nanite::FNaniteResourcesHelper::AuditMaterials(&Desc, NaniteMaterials, bSetMaterialUsageFlags);
				Result = ::new FNaniteInstancedSkinnedMeshSceneProxy(NaniteMaterials, Desc, SkelMeshRenderData);
			}
			else if (!MeshObject->IsNaniteMesh())
			{
				Result = ::new FInstancedSkinnedMeshSceneProxy(Desc, SkelMeshRenderData);
			}
		}

		if (Result == nullptr)
		{
			Result = FSkinnedMeshSceneProxyDesc::CreateSceneProxy(Desc, bHideSkin);
		}
	}

	return Result;
}

FInstancedSkinnedMeshSceneProxyDesc::FInstancedSkinnedMeshSceneProxyDesc(const UInstancedSkinnedMeshComponent* InComponent)
{
	InitializeFromInstancedSkinnedMeshComponent(InComponent);
}

void FInstancedSkinnedMeshSceneProxyDesc::InitializeFromInstancedSkinnedMeshComponent(const UInstancedSkinnedMeshComponent* InComponent)
{
	InitializeFromSkinnedMeshComponent(InComponent);

	TransformProvider = InComponent->TransformProvider;

	AnimationMinScreenSize = InComponent->AnimationMinScreenSize;
	InstanceMinDrawDistance = InComponent->InstanceMinDrawDistance;
	InstanceStartCullDistance = InComponent->InstanceStartCullDistance;
	InstanceEndCullDistance = InComponent->InstanceEndCullDistance;
#if WITH_EDITOR
	SelectedInstances = InComponent->SelectedInstances;
#endif

	bAllowAlwaysVisible = true;

	InstanceDataSceneProxy = InComponent->GetInstanceDataSceneProxy();

	bUseGpuLodSelection = InComponent->bUseGpuLodSelection;
	bForceAnimateSockets = InComponent->bForceAnimateSockets;

#if ENABLE_MESH_COMPONENT_DEBUG_RENDERING
	DebugDrawCollisionGeometry = InComponent->GetDebugDrawCollisionGeometry();	
	if (DebugDrawCollisionGeometry.IsValid() && DebugDrawCollisionGeometry->GetElementCount() > 0)
	{
		CollisionTraceFlag = const_cast<UInstancedSkinnedMeshComponent*>(InComponent)->GetBodySetup()->GetCollisionTraceFlag();
		CollisionResponseToChannels = InComponent->BodyInstance.GetResponseToChannels();
	}
	else
	{
		DebugDrawCollisionGeometry.Reset();
	}
#endif
}