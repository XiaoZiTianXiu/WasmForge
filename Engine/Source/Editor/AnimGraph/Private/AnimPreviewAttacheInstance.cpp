// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "AnimPreviewAttacheInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimPreviewAttacheInstance)

#define LOCTEXT_NAMESPACE "AnimPreviewAttacheInstance"

void FAnimPreviewAttacheInstanceProxy::Initialize(UAnimInstance* InAnimInstance)
{
	FAnimInstanceProxy::Initialize(InAnimInstance);

	FAnimationInitializeContext InitContext(this);
	CopyPoseFromMesh.bUseAttachedParent = true;
	CopyPoseFromMesh.bCopyCurves = true;
	CopyPoseFromMesh.Initialize_AnyThread(InitContext);
}

void FAnimPreviewAttacheInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);

	CopyPoseFromMesh.PreUpdate(InAnimInstance);
}

void FAnimPreviewAttacheInstanceProxy::UpdateAnimationNode(const FAnimationUpdateContext& InContext)
{
	UpdateCounter.Increment();
	
	CopyPoseFromMesh.Update_AnyThread(InContext);
}

bool FAnimPreviewAttacheInstanceProxy::Evaluate(FPoseContext& Output)
{
	// we cant evaluate on a worker thread here because of the key delegate needing to be fired
	CopyPoseFromMesh.Evaluate_AnyThread(Output);
	return true;
}

UAnimPreviewAttacheInstance::UAnimPreviewAttacheInstance(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	RootMotionMode = ERootMotionMode::RootMotionFromEverything;
	bUseMultiThreadedAnimationUpdate = false;
}

FAnimInstanceProxy* UAnimPreviewAttacheInstance::CreateAnimInstanceProxy()
{
	return new FAnimPreviewAttacheInstanceProxy(this);
}

#undef LOCTEXT_NAMESPACE
