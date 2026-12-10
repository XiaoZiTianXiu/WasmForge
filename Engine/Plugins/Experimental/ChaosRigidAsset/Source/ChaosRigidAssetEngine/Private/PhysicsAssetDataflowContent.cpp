// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PhysicsAssetDataflowContent.h"
#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/PhysicsAsset.h"

void UPhysicsAssetDataflowContent::SetActorProperties(TObjectPtr<AActor>& PreviewActor) const
{
	Super::SetActorProperties(PreviewActor);
	OverrideActorProperty(PreviewActor, SkelMesh, TEXT("PreviewMesh"));
	OverrideActorProperty(PreviewActor, PhysAsset, TEXT("PhysicsAsset"));
}

void UPhysicsAssetDataflowContent::SetSkeletalMesh(USkeletalMesh* InMesh)
{
	SkelMesh = InMesh;
}

void UPhysicsAssetDataflowContent::SetPhysicsAsset(UPhysicsAsset* InAsset)
{
	PhysAsset = InAsset;
}
