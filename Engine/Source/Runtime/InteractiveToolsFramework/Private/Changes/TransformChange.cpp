// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Changes/TransformChange.h"
#include "Components/SceneComponent.h"

FComponentWorldTransformChange::FComponentWorldTransformChange()
{
	FromWorldTransform = ToWorldTransform = FTransform::Identity;
}

FComponentWorldTransformChange::FComponentWorldTransformChange(const FTransform& From, const FTransform& To)
{
	FromWorldTransform = From;
	ToWorldTransform = To;
}

void FComponentWorldTransformChange::Apply(UObject* Object)
{
	USceneComponent* SceneComponent = CastChecked<USceneComponent>(Object);
	SceneComponent->SetWorldTransform(ToWorldTransform);

	if (OnChangeAppliedFunc)
	{
		OnChangeAppliedFunc(this, Object, true);
	}
}

void FComponentWorldTransformChange::Revert(UObject* Object)
{
	USceneComponent* SceneComponent = CastChecked<USceneComponent>(Object);
	SceneComponent->SetWorldTransform(FromWorldTransform);

	if (OnChangeAppliedFunc)
	{
		OnChangeAppliedFunc(this, Object, false);
	}
}


FString FComponentWorldTransformChange::ToString() const
{
	return FString("Transform Change");
}

