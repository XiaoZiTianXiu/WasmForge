// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/UAFAudioComponent.h"

#include "Component/AnimNextComponent.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAudioComponent)

UUAFAudioComponent::UUAFAudioComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bAllowTickOnDedicatedServer = false;
}

void UUAFAudioComponent::SetBoneTarget(UUAFComponent* InUAFComponent, const FUAFBoneTransformLabelBinding& InBinding, const FTransform& InLocalOffset)
{
	if (!InBinding.LabelReference.IsValid())
	{
		return;
	}

	WeakUAFComponent = InUAFComponent;
	BoneBinding = InBinding;
	LocalOffset = InLocalOffset;

	if (InUAFComponent != nullptr && bUpdateTransformEachTick)
	{
		InUAFComponent->AddComponentSubsequent(this, FRigUnit_AnimNextPostPhysicsEvent::DefaultEventName);
	}

	UpdateTransformFromBoneTarget();

	SetComponentTickEnabled(bUpdateTransformEachTick);
}

void UUAFAudioComponent::OnUnregister()
{
	if (bUpdateTransformEachTick)
	{
		if (UUAFComponent* UAFComponent = WeakUAFComponent.Get())
		{
			UAFComponent->RemoveComponentSubsequent(this, FRigUnit_AnimNextPostPhysicsEvent::DefaultEventName);
		}
	}

	Super::OnUnregister();
}

void UUAFAudioComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	// Update transform before tick so our tick can read the latest transform (Note: Audio currently doesn't read during TickComponent).
	if (bUpdateTransformEachTick)
	{
		UpdateTransformFromBoneTarget();
	}

	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UUAFAudioComponent::UpdateTransformFromBoneTarget()
{
	const UUAFComponent* UAFComponent = WeakUAFComponent.Get();
	if (UAFComponent == nullptr)
	{
		SetComponentTickEnabled(false);
		return;
	}

	FTransform BoneWorld = FTransform::Identity;
	if (!UAFComponent->GetBoneTransformWorld(BoneBinding, BoneWorld))
	{
		return;
	}

	const FTransform Target = LocalOffset * BoneWorld;
	SetWorldLocationAndRotation(Target.GetLocation(), Target.GetRotation());
}
