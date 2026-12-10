// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/UAFModuleInstanceComponent.h"
#include "Module/AnimNextModuleInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFModuleInstanceComponent)

// FAnimNextModuleInstance and FAnimNextGraphInstance are siblings under FUAFAssetInstance, so neither derives
// from the other. The owner's type must be checked before it is treated as a module: a graph asset can carry a
// module component in its default components, which puts a non-module owner here. An unchecked cast would
// reinterpret unrelated memory and let callers write through whatever happens to sit at the module's offsets.

FAnimNextModuleInstance* FUAFModuleInstanceComponent::GetModuleInstancePtr()
{
	FUAFAssetInstance* AssetInstance = GetAssetInstancePtr();
	if (AssetInstance == nullptr)
	{
		return nullptr;
	}

	return AssetInstance->AsPtr<FAnimNextModuleInstance>();
}

FAnimNextModuleInstance& FUAFModuleInstanceComponent::GetModuleInstance()
{
	return GetAssetInstance().As<FAnimNextModuleInstance>();
}

const FAnimNextModuleInstance& FUAFModuleInstanceComponent::GetModuleInstance() const
{
	return GetAssetInstance().As<FAnimNextModuleInstance>();
}

void FUAFModuleInstanceComponent::PushMeshTransform(const FTransform& InMeshTransform)
{
	if (FAnimNextModuleInstance* ModuleInstance = GetModuleInstancePtr())
	{
		ModuleInstance->SetPendingMeshTransform(InMeshTransform);
	}
}

void FUAFModuleInstanceComponent::PushHostTransform(const FTransform& InHostTransform)
{
	if (FAnimNextModuleInstance* ModuleInstance = GetModuleInstancePtr())
	{
		ModuleInstance->SetPendingHostTransform(InHostTransform);
	}
}
