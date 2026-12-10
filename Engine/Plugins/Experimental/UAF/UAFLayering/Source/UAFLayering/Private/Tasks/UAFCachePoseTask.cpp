// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.



#include "Tasks/UAFCachePoseTask.h"

#include "EvaluationVM/EvaluationVM.h"
#include "EvaluationVM/KeyframeState.h"

DEFINE_STAT(STAT_AnimNext_Task_CachePose);

FUAFCachePoseTask FUAFCachePoseTask::Make()
{
	return FUAFCachePoseTask();
}

void FUAFCachePoseTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	using namespace UE::UAF;

	SCOPE_CYCLE_COUNTER(STAT_AnimNext_Task_CachePose);

	TUniquePtr<FKeyframeState> PoseToCache;
	const bool bCachedPose = VM.PopValue(KEYFRAME_STACK_NAME, PoseToCache);

	// TODO: Write that pose to a heap allocated property or stack memory
}
