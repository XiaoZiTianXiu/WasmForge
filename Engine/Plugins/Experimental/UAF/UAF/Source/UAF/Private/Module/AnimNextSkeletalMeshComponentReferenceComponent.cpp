// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/AnimNextSkeletalMeshComponentReferenceComponent.h"

#include "Components/SkeletalMeshComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextSkeletalMeshComponentReferenceComponent)

FAnimNextSkeletalMeshComponentReferenceComponent::FAnimNextSkeletalMeshComponentReferenceComponent()
{
	ComponentType = USkeletalMeshComponent::StaticClass();
}

void FAnimNextSkeletalMeshComponentReferenceComponent::OnBindToInstance()
{
	OnInitializeHelper(StaticStruct());
}

USkeletalMeshComponent* FAnimNextSkeletalMeshComponentReferenceComponent::GetComponent() const
{
	return Cast<USkeletalMeshComponent>(Component);
}
