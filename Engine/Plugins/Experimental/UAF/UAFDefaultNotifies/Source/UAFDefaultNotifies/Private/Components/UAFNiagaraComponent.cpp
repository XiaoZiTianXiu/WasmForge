// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/UAFNiagaraComponent.h"

#include "Component/AnimNextComponent.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNiagaraComponent)

UUAFNiagaraComponent::UUAFNiagaraComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UUAFNiagaraComponent::SetBoneTarget(UUAFComponent* InUAFComponent, const FUAFBoneTransformLabelBinding& InBinding, const FTransform& InLocalOffset)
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
}

void UUAFNiagaraComponent::OnUnregister()
{
	// @TODO: Currently we are fire and forget. Some risks exist if bUpdateTransformEachTick is changed mid-fire.
	// Consider fixing those if we ever become more than fire and forget.
	if (bUpdateTransformEachTick)
	{
		if (UUAFComponent* UAFComponent = WeakUAFComponent.Get())
		{
			UAFComponent->RemoveComponentSubsequent(this, FRigUnit_AnimNextPostPhysicsEvent::DefaultEventName);
		}
	}

	Super::OnUnregister();
}

void UUAFNiagaraComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	// Update transform before tick so our tick can read the latest transform.
	if (bUpdateTransformEachTick)
	{
		UpdateTransformFromBoneTarget();
	}

	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UUAFNiagaraComponent::UpdateTransformFromBoneTarget()
{
	const UUAFComponent* UAFComponent = WeakUAFComponent.Get();
	if (UAFComponent == nullptr)
	{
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
