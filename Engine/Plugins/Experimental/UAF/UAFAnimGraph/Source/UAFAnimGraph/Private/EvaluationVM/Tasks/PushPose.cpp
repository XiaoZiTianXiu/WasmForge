// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EvaluationVM/Tasks/PushPose.h"
#include "EvaluationVM/EvaluationVM.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PushPose)

DEFINE_STAT(STAT_AnimNext_Task_PushPose);

FAnimNextPushPoseTask::FAnimNextPushPoseTask(const FAnimNextGraphLODPose* InGraphPose)
	: GraphPose(InGraphPose)
{
}

FAnimNextPushPoseTask FAnimNextPushPoseTask::Make(const FAnimNextGraphLODPose* InGraphPose)
{
	return FAnimNextPushPoseTask(InGraphPose);
}

FAnimNextPushPoseTask& FAnimNextPushPoseTask::operator=(const FAnimNextPushPoseTask& Other)
{
	GraphPose = Other.GraphPose;
	return *this;
}

void FAnimNextPushPoseTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	using namespace UE::UAF;

	SCOPE_CYCLE_COUNTER(STAT_AnimNext_Task_PushPose);

	FKeyframeState Keyframe = VM.MakeUninitializedKeyframe(GraphPose->LODPose.IsAdditive());
	// CopyFrom transparently remaps if the source skeleton differs from the target (cross-skeleton input).
	Keyframe.CopyFrom(*GraphPose);
	VM.PushValue(KEYFRAME_STACK_NAME, MakeUnique<FKeyframeState>(MoveTemp(Keyframe)));
}
