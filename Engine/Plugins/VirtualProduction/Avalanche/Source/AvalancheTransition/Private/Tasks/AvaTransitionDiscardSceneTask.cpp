// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/AvaTransitionDiscardSceneTask.h"
#include "AvaTransitionContext.h"
#include "StateTreeExecutionContext.h"

EStateTreeRunStatus FAvaTransitionDiscardSceneTask::EnterState(FStateTreeExecutionContext& InContext, const FStateTreeTransitionResult& InTransition) const
{
	FAvaTransitionContext& TransitionContext = InContext.GetExternalData(TransitionContextHandle);

	if (FAvaTransitionScene* TransitionScene = TransitionContext.GetTransitionScene())
	{
		TransitionScene->SetFlags(EAvaTransitionSceneFlags::NeedsDiscard);
		return EStateTreeRunStatus::Succeeded;
	}

	return EStateTreeRunStatus::Failed;
}
