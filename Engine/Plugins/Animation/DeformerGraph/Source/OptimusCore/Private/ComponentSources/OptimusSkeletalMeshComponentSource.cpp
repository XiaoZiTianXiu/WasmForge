// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OptimusSkeletalMeshComponentSource.h"

#include "Components/SkeletalMeshComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OptimusSkeletalMeshComponentSource)


#define LOCTEXT_NAMESPACE "OptimusSkeletalMeshComponentSource"


TSubclassOf<UActorComponent> UOptimusSkeletalMeshComponentSource::GetComponentClass() const
{
	return USkeletalMeshComponent::StaticClass();
}


FText UOptimusSkeletalMeshComponentSource::GetDisplayName() const
{
	return LOCTEXT("SkeletalMeshComponent", "Skeletal Mesh Component");
}


#undef LOCTEXT_NAMESPACE
