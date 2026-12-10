// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Systems/MovieScenePropertySystem.h"
#include "MovieSceneIntegerPropertySystem.generated.h"

UCLASS(MinimalAPI)
class UMovieSceneIntegerPropertySystem : public UMovieScenePropertySystem
{
	GENERATED_BODY()

	UMovieSceneIntegerPropertySystem(const FObjectInitializer& ObjInit);

	MOVIESCENETRACKS_API virtual void OnRun(FSystemTaskPrerequisites& InPrerequisites, FSystemSubsequentTasks& Subsequents) override;
};
