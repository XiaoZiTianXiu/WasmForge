// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EvaluationVM/Tasks/TransitionEvaluationTask.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TransitionEvaluationTask)

void FAnimNextTransitionEvaluationTask::Update(
	const TSharedPtr<FAnimNextEvaluationTask>& InFromTask,
	const TSharedPtr<FAnimNextEvaluationTask>& InToTask,
	double InBlendWeight,
	float InDeltaTime)
{
	FromTask = InFromTask;
	ToTask = InToTask;
	BlendWeight = InBlendWeight;
	DeltaTime = InDeltaTime;
}
