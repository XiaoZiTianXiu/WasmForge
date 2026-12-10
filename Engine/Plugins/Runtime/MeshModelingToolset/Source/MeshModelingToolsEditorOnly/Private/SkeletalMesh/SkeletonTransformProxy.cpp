// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "SkeletalMesh/SkeletonTransformProxy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SkeletonTransformProxy)

FTransform USkeletonTransformProxy::GetTransform() const
{
	return SharedTransform;
}

void USkeletonTransformProxy::Initialize(const FTransform& InTransform, const EToolContextCoordinateSystem& InTransformMode)
{
	Objects.Reset();
	SharedTransform = InitialSharedTransform = InTransform;
	TransformMode = InTransformMode;
}

void USkeletonTransformProxy::UpdateSharedTransform()
{
	// nothing to do
}

void USkeletonTransformProxy::UpdateObjects()
{
	const FTransform OffsetTransform = SharedTransform.GetRelativeTransform(InitialSharedTransform);
	const FVector DeltaTranslation = OffsetTransform.GetTranslation();
	const FQuat DeltaRotation = OffsetTransform.GetRotation();
	const bool bApplyLocal = TransformMode == EToolContextCoordinateSystem::Local;
	
	for (FRelativeObject& Object : Objects)
	{
		if (bApplyLocal)
		{
			Object.SetTransformFunc(OffsetTransform * Object.StartTransform);
		}
		else
		{
			FTransform Transform = Object.StartTransform;
			Transform.SetRotation(DeltaRotation * Transform.GetRotation());
			Transform.SetTranslation(DeltaTranslation + Transform.GetTranslation());
			Object.SetTransformFunc(Transform);
		}
	}
}

bool USkeletonTransformProxy::IsValid() const
{
	return !Objects.IsEmpty();
}
