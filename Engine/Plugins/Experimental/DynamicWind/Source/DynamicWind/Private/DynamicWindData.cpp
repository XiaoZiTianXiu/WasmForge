// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindData.h"
#include "Animation/Skeleton.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "DynamicWindLog.h"
#include "DynamicWindProvider.h"
#include "DynamicWindSkeletalData.h"
#include "DynamicWindSubsystem.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/IConsoleManager.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "RenderingThread.h"
#include "SceneInterface.h"
#include "SkeletalRenderPublic.h"
#include "SkinningDefinitions.h"
#include "SkinningSceneExtensionProxy.h"

extern int32 GDynamicWindMaxActiveInstances;
extern int32 GDynamicWindMinActiveInstances;

namespace
{
	const UDynamicWindSkeletalData* GetDynamicWindSkeletalData(const USkinnedAsset* SkinnedAsset)
	{
		const USkeletalMesh* SkeletalMesh = Cast<const USkeletalMesh>(SkinnedAsset);
		return SkeletalMesh ? const_cast<USkeletalMesh*>(SkeletalMesh)->GetAssetUserData<UDynamicWindSkeletalData>() : nullptr;
	}

	// Resolve the elastic pool's committed-slot interval [Min = floor, Max = ceiling].
	// Each honors a per-asset override, else the global CVar. Min semantics:
	//   < 0 : disable elasticity — Min = Max (static, fully committed).
	//   = 0 : keep nothing initially (grow entirely on demand).
	//   > 0 : that many up front, clamped to Max.
	TInterval<uint32> ResolvePoolBounds(const UDynamicWindSkeletalData* SkeletalData)
	{
		int32 MaxActive = 0;
		if (UDynamicWindSubsystem::IsForceSimulationEnabled() && !IsDynamicWindParametricMode())
		{
			MaxActive = (SkeletalData && SkeletalData->bOverrideMaxActiveInstances)
				? SkeletalData->MaxActiveInstances
				: GDynamicWindMaxActiveInstances;
		}
		MaxActive = FMath::Clamp(MaxActive, 0, DYNAMIC_WIND_MAX_ACTIVE_INSTANCES_LIMIT);

		int32 MinActive = 0;
		if (MaxActive > 0)
		{
			const int32 MinSource = (SkeletalData && SkeletalData->bOverrideMinActiveInstances)
				? SkeletalData->MinActiveInstances
				: GDynamicWindMinActiveInstances;
			MinActive = (MinSource < 0)
				? MaxActive
				: FMath::Min(MinSource, MaxActive);
		}

		return TInterval<uint32>(uint32(MinActive), uint32(MaxActive));
	}
}

bool UDynamicWindData::IsEnabled() const
{
	return true;
}

const FGuid& UDynamicWindData::GetTransformProviderID() const
{
	static FGuid DynamicWindProviderId(DYNAMIC_WIND_TRANSFORM_PROVIDER_GUID);
	return DynamicWindProviderId;
}

bool UDynamicWindData::UsesSkeletonBatching() const
{
	return true;
}

uint32 UDynamicWindData::GetUniqueAnimationCount(const USkinnedAsset* SkinnedAsset) const
{
	return DYNAMIC_WIND_DIRECTIONALITY_SLICES + ResolvePoolBounds(GetDynamicWindSkeletalData(SkinnedAsset)).Min;
}

bool UDynamicWindData::HasAnimationBounds() const
{
	return false;
}

bool UDynamicWindData::GetAnimationBounds(uint32 AnimationIndex, FRenderBounds& OutBounds) const
{
	return false;
}

uint32 UDynamicWindData::GetSkinningDataOffset(int32 InstanceIndex, const FTransform& ComponentTransform, const FSkinnedMeshInstanceData& InstanceData) const
{
	FTransform WorldSpaceTransform = FTransform(InstanceData.Transform) * ComponentTransform;
	const FVector EulerRotation = WorldSpaceTransform.GetRotation().Euler();
	int32 DirectionalityIndex = 0;
	{
		const int32 ZRoundDown = FMath::RoundToInt32(float(EulerRotation.Z) / 45.0f) * 45u;
		DirectionalityIndex = ((ZRoundDown + 360u) % 360u) / 45u;
	}

	return DirectionalityIndex * 2u;
}

FTransformProviderRenderProxy* UDynamicWindData::CreateRenderProxy(FInstancedSkinningSceneExtensionProxy* SceneExtensionProxy) const
{
	if (!UDynamicWindSubsystem::IsEnabled() || SceneExtensionProxy == nullptr)
	{
		return nullptr;
	}

	const USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(SceneExtensionProxy->GetSkinnedAsset());
	if (!SkeletalMesh || !SkeletalMesh->GetSkeleton())
	{
		return nullptr;
	}

	const UDynamicWindSkeletalData* SkeletalData = GetDynamicWindSkeletalData(SkeletalMesh);
	if (!SkeletalData)
	{
		return nullptr;
	}

#if WITH_EDITOR
	if (SkeletalData->IsCompiling())
	{
		return nullptr;
	}
#endif

	// Unified bone map is required for non-Nanite primitives because section bone maps
	// remap per-LOD into different index spaces; without unification there's no stable
	// transform-buffer slot. Nanite uses the full skeleton with no per-LOD remap, so the
	// skeleton bone index can be used directly as the slot.
	const FSkeletalMeshObject* MeshObject = SceneExtensionProxy->GetMeshObject();
	const bool bIsNanite = MeshObject && MeshObject->IsNaniteMesh();

	const FSkeletalMeshRenderData* RenderData = SkeletalMesh->GetResourceForRendering();
	const bool bHasUnifiedMap = RenderData && RenderData->HasUnifiedBoneMap();
	if (!bHasUnifiedMap && !bIsNanite)
	{
		UE_LOGF(LogDynamicWind, Warning,
			"DynamicWind: '%ls' is non-Nanite and lacks a unified bone map. "
			"Enable 'Optimized for Instancing' on the Skeletal Mesh asset. Skipping registration.",
			*GetNameSafe(SkeletalMesh));
		return nullptr;
	}

	return new FDynamicWindDataProxy(this, SceneExtensionProxy, SkeletalData);
}

FDynamicWindDataProxy::FDynamicWindDataProxy(const UDynamicWindData* InData, FInstancedSkinningSceneExtensionProxy* InSceneExtensionProxy, const UDynamicWindSkeletalData* InSkeletalData)
	: SceneExtensionProxy(InSceneExtensionProxy)
	, SkeletalData(InSkeletalData)
{
	ActiveInstances = ResolvePoolBounds(InSkeletalData);
}

void FDynamicWindDataProxy::CreateRenderThreadResources(FSceneInterface& InScene, FRHICommandListBase& RHICmdList)
{
	TransformProvider = FDynamicWindTransformProvider::FindForScene(&InScene);
	if (TransformProvider)
	{
		TransformProvider->RegisterProxy(SceneExtensionProxy, SkeletalData, ActiveInstances);
	}
}

void FDynamicWindDataProxy::DestroyRenderThreadResources()
{
	if (TransformProvider)
	{
		TransformProvider->UnregisterProxy(SceneExtensionProxy);
		TransformProvider = nullptr;
	}
}