// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/ActorSkinnedMeshComponentInterface.h"
#include "Components/SkinnedMeshComponent.h"
#include "ComponentReregisterContext.h"

#if WITH_EDITOR
void FActorSkinnedMeshComponentInterface::PostAssetCompilation()
{
	USkinnedMeshComponent::GetSkinnedMeshComponent(this)->PostAssetCompilation();
}

void FActorSkinnedMeshComponentInterface::PostSkeletalHierarchyChange()
{
	FComponentReregisterContext Context(USkinnedMeshComponent::GetSkinnedMeshComponent(this));
}
#endif

USkinnedAsset* FActorSkinnedMeshComponentInterface::GetSkinnedAsset() const
{
	return USkinnedMeshComponent::GetSkinnedMeshComponent(this)->GetSkinnedAsset();
}

IPrimitiveComponent* FActorSkinnedMeshComponentInterface::GetPrimitiveComponentInterface()
{
	return USkinnedMeshComponent::GetSkinnedMeshComponent(this)->GetPrimitiveComponentInterface();
}
