// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimeSources/PropertyAnimatorCoreWorldTimeSource.h"

#include "Engine/World.h"

bool UPropertyAnimatorCoreWorldTimeSource::UpdateEvaluationData(FPropertyAnimatorCoreTimeSourceEvaluationData& OutData)
{
	const UWorld* World = GetWorld();

	if (!World)
	{
		return false;
	}

	OutData.TimeElapsed = World->GetTimeSeconds();

	return World->IsEditorWorld()
		|| World->IsPreviewWorld()
		|| (World->IsGameWorld() && World->HasBegunPlay());
}
