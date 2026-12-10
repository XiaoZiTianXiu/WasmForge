// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFControlRigUtils.h"

#include "AnimationDataSource.h"
#include "Animation/Skeleton.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigRuntimeAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFMeshTransformComponent.h"
#include "RigVMCore/RigVMWorldTransformDataSource.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace UE::UAF::ControlRig::Utils
{
	bool IsControlRigLoaded(const FControlRigAssetStrongReference& ControlRigAssetReference)
	{
		if (UClass* BlueprintClass = ControlRigAssetReference.GetBlueprintClass())
		{
			if (BlueprintClass->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
			{
				return false;
			}
		}

		if (UControlRigRuntimeAsset* ControlRig = ControlRigAssetReference.GetControlRigAsset())
		{
			if (ControlRig->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
			{
				return false;
			}
		}

		// We are fully loaded or we don't have a valid reference
		return true;
	}

	bool CanRefresh(const FControlRigAssetStrongReference& ControlRigAssetReference)
	{
		// We can refresh our data if we are on the game thread and our ControlRig is fully loaded
		return IsInGameThread() && IsControlRigLoaded(ControlRigAssetReference);
	}

	FAnimNextModuleInstance* GetModuleInstance(const FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAssetInstance* RootAsset = Context.GetVariablesOwner();
		return RootAsset != nullptr ? RootAsset->GetRootInstance() : nullptr;
	}

	static USkeleton* ResolveFallbackOwnerSkeleton(FAnimNextModuleInstance* ModuleInstance, USkeleton* PreferredSkeleton)
	{
		if (PreferredSkeleton != nullptr)
		{
			return PreferredSkeleton;
		}
		if (ModuleInstance == nullptr)
		{
			return nullptr;
		}
		FUAFSystemOutputComponent* OutputComponent = ModuleInstance->TryGetComponent<FUAFSystemOutputComponent>();
		if (OutputComponent == nullptr)
		{
			return nullptr;
		}
		USkeletalMesh* Mesh = OutputComponent->GetSkeletalMesh();
		return Mesh != nullptr ? Mesh->GetSkeleton() : nullptr;
	}

	bool TryRegisterFallbackOwnerSkeleton(UControlRig* ControlRig, FAnimNextModuleInstance* ModuleInstance, USkeleton* PreferredSkeleton)
	{
		if (ControlRig == nullptr)
		{
			return false;
		}
		UAnimationDataSourceRegistry* Registry = ControlRig->GetDataSourceRegistry();
		if (Registry == nullptr || Registry->ContainsSource(UControlRig::OwnerComponent))
		{
			return false;
		}
		USkeleton* FallbackSkeleton = ResolveFallbackOwnerSkeleton(ModuleInstance, PreferredSkeleton);
		if (FallbackSkeleton == nullptr)
		{
			return false;
		}
		return Registry->RegisterDataSource(UControlRig::OwnerComponent, FallbackSkeleton);
	}

	bool TryRegisterOwnerWorldTransform(UControlRig* ControlRig, FAnimNextModuleInstance* ModuleInstance)
	{
		if (ControlRig == nullptr || ModuleInstance == nullptr)
		{
			return false;
		}
		UAnimationDataSourceRegistry* Registry = ControlRig->GetDataSourceRegistry();
		if (Registry == nullptr || Registry->ContainsSource(URigVMWorldTransformDataSource::Key))
		{
			return false;
		}
		FUAFMeshTransformComponent* MeshTransformComponent = ModuleInstance->TryGetComponent<FUAFMeshTransformComponent>();
		if (MeshTransformComponent == nullptr)
		{
			return false;
		}

		URigVMWorldTransformDataSource* WorldTransformDataSource = MeshTransformComponent->GetWorldTransformDataSource();
		if (WorldTransformDataSource == nullptr)
		{
			return false;
		}
		return Registry->RegisterDataSource(URigVMWorldTransformDataSource::Key, WorldTransformDataSource);
	}

	FTransform GetMeshTransform(FAnimNextModuleInstance* ModuleInstance, const USceneComponent* FallbackMeshComponent)
	{
		if (ModuleInstance != nullptr)
		{
			if (const FUAFMeshTransformComponent* MeshTransformComponent = ModuleInstance->TryGetComponent<FUAFMeshTransformComponent>())
			{
				return MeshTransformComponent->GetMeshTransform();
			}
		}
		return FallbackMeshComponent != nullptr ? FallbackMeshComponent->GetComponentTransform() : FTransform::Identity;
	}
}
