// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionCameraLibrary.h"
#include "AvaCameraSubsystem.h"
#include "AvaTransitionContext.h"
#include "Behavior/AvaTransitionBehaviorInstanceCache.h"
#include "Engine/Level.h"
#include "IAvaTransitionNodeInterface.h"

bool UAvaTransitionCameraLibrary::ConditionallyUpdateViewTarget(UObject* InTransitionNode)
{
	IAvaTransitionNodeInterface* NodeInterface = Cast<IAvaTransitionNodeInterface>(InTransitionNode);
	if (!NodeInterface)
	{
		return false;
	}

	const FAvaTransitionContext* TransitionContext = NodeInterface->GetBehaviorInstanceCache().GetTransitionContext();
	if (!TransitionContext)
	{
		return false;
	}

	const FAvaTransitionScene* TransitionScene = TransitionContext->GetTransitionScene();
	if (!TransitionScene)
	{
		return false;
	}

	const ULevel* SceneLevel = TransitionScene->GetLevel();

	UAvaCameraSubsystem* CameraSubsystem = UAvaCameraSubsystem::Get(SceneLevel);
	if (!CameraSubsystem)
	{
		return false;
	}

	return CameraSubsystem->ConditionallyUpdateViewTarget(SceneLevel);
}
