// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "PCapPropLiveLinkAnimInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCapPropLiveLinkAnimInstance)

/*------------------------------------------------------------------------------
	Anim Instance Proxy.
------------------------------------------------------------------------------*/


void FPCapPropLiveLinkAnimInstanceProxy::Initialize(UAnimInstance* InAnimInstance)
{
	FAnimInstanceProxy::Initialize(InAnimInstance);
	FAnimationInitializeContext InitContext(this);
	PoseNode.Initialize_AnyThread(InitContext);
}

void FPCapPropLiveLinkAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	Super::PreUpdate(InAnimInstance, DeltaSeconds);

	if(PoseNode.HasPreUpdate())
	{
		PoseNode.PreUpdate(InAnimInstance);
	}
}

bool FPCapPropLiveLinkAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	PoseNode.Evaluate_AnyThread(Output);
	
	return true;
}

void FPCapPropLiveLinkAnimInstanceProxy::UpdateAnimationNode(const FAnimationUpdateContext& InContext)
{
	UpdateCounter.Increment();

	PoseNode.Update_AnyThread(InContext);
}

/*------------------------------------------------------------------------------
	Anim Instance
------------------------------------------------------------------------------*/
FAnimInstanceProxy* UPCapPropLiveLinkAnimInstance::CreateAnimInstanceProxy()
{
	return new FPCapPropLiveLinkAnimInstanceProxy(this);
}

void UPCapPropLiveLinkAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	Super::DestroyAnimInstanceProxy(InProxy);
}
