// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimExecutionContext.h"
#include "Animation/AnimNodeBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimExecutionContext)

FAnimExecutionContext::FData::FData(const FAnimationBaseContext& InContext)
{
	Context = const_cast<FAnimationBaseContext*>(&InContext);
	ContextType = EContextType::Base;
}

FAnimExecutionContext::FData::FData(const FAnimationInitializeContext& InContext)
{
	Context = const_cast<FAnimationInitializeContext*>(&InContext);
	ContextType = EContextType::Initialize;
}

FAnimExecutionContext::FData::FData(const FAnimationUpdateContext& InContext)
{
	Context = const_cast<FAnimationUpdateContext*>(&InContext);
	ContextType = EContextType::Update;
}

FAnimExecutionContext::FData::FData(FPoseContext& InContext)
{
	Context = &InContext;
	ContextType = EContextType::Pose;
}

FAnimExecutionContext::FData::FData(FComponentSpacePoseContext& InContext)
{
	Context = &InContext;
	ContextType = EContextType::ComponentSpacePose;
}

FAnimationInitializeContext* FAnimInitializationContext::GetContext() const
{
	return GetInternalContext<FAnimInitializationContext, FAnimationInitializeContext>();
}

FAnimationUpdateContext* FAnimUpdateContext::GetContext() const
{
	return GetInternalContext<FAnimUpdateContext, FAnimationUpdateContext>();
}

FPoseContext* FAnimPoseContext::GetContext() const
{
	return GetInternalContext<FAnimPoseContext, FPoseContext>();
}

FComponentSpacePoseContext* FAnimComponentSpacePoseContext::GetContext() const
{
	return GetInternalContext<FAnimPoseContext, FComponentSpacePoseContext>();
}
