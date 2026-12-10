// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/HLOD/HLODInstancedSkinnedMeshComponent.h"
#include "WorldPartition/HLOD/HLODBuilder.h"

#include "Engine/SkinnedAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HLODInstancedSkinnedMeshComponent)

UHLODInstancedSkinnedMeshComponent::UHLODInstancedSkinnedMeshComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

#if WITH_EDITOR

TUniquePtr<FSkinnedMeshComponentDescriptor> UHLODInstancedSkinnedMeshComponent::AllocateISMComponentDescriptor() const
{
	return MakeUnique<FHLODSkinnedMeshComponentDescriptor>();
}

FHLODSkinnedMeshComponentDescriptor::FHLODSkinnedMeshComponentDescriptor()
{
	ComponentClass = UHLODBuilder::GetInstancedSkinnedMeshComponentClass();
}

void FHLODSkinnedMeshComponentDescriptor::InitFrom(const UInstancedSkinnedMeshComponent* Component, bool bInitBodyInstance)
{
	Super::InitFrom(Component, bInitBodyInstance);

	// Stationnary can be considered as static for the purpose of HLODs
	if (Mobility == EComponentMobility::Stationary)
	{
		Mobility = EComponentMobility::Static;
	}
}


#endif
