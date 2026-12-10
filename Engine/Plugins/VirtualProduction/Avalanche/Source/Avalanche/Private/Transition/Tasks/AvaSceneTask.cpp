// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transition/Tasks/AvaSceneTask.h"
#include "AvaSceneSubsystem.h"
#include "AvaTransitionContext.h"
#include "AvaTransitionUtils.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FAvaSceneTask::Link(FStateTreeLinker& InLinker)
{
	Super::Link(InLinker);
	InLinker.LinkExternalData(SceneSubsystemHandle);
	return true;
}

IAvaSceneInterface* FAvaSceneTask::GetScene(FStateTreeExecutionContext& InContext) const
{
	const UAvaSceneSubsystem& SceneSubsystem       = InContext.GetExternalData(SceneSubsystemHandle);
	const FAvaTransitionContext& TransitionContext = InContext.GetExternalData(TransitionContextHandle);
	const FAvaTransitionScene* TransitionScene     = TransitionContext.GetTransitionScene();

	return TransitionScene ? SceneSubsystem.GetSceneInterface(TransitionScene->GetLevel()) : nullptr;
}
