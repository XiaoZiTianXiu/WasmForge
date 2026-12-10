// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FleshGeneratorComponent.h"


//
// UFleshGeneratorComponent
//


UFleshGeneratorComponent::UFleshGeneratorComponent(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
}

UFleshGeneratorComponent::~UFleshGeneratorComponent() = default;

void UFleshGeneratorComponent::TickComponent(float DeltaTime, enum ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    UActorComponent::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UFleshGeneratorComponent::Pose(USkeletalGeneratorComponent& InSkeletalComponent, const TArray<FTransform>& InComponentSpaceTransforms)
{
	if (!ensure(InComponentSpaceTransforms.Num() == InSkeletalComponent.GetComponentSpaceTransforms().Num()))
	{
		return;
	}
	InSkeletalComponent.GetEditableComponentSpaceTransforms() = InComponentSpaceTransforms;
	InSkeletalComponent.FlipSpaceBuffer();
	InSkeletalComponent.FinalizeBoneTransform();

	InSkeletalComponent.UpdateBounds();
    if (IsInGameThread())
    {
		InSkeletalComponent.MarkRenderTransformDirty();
		InSkeletalComponent.MarkRenderDynamicDataDirty();
    }
}

//
// USkeletalGeneratorComponent
//

USkeletalGeneratorComponent::USkeletalGeneratorComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

USkeletalGeneratorComponent::~USkeletalGeneratorComponent() = default;

void USkeletalGeneratorComponent::FlipSpaceBuffer()
{
	bNeedToFlipSpaceBaseBuffers = true;

}
