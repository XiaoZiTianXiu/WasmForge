// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Systems/MovieScenePropertySystem.h"
#include "MovieScene3DTransformPropertySystem.generated.h"


UCLASS(MinimalAPI)
class UMovieScene3DTransformPropertySystem : public UMovieScenePropertySystem
{
public:

	GENERATED_BODY()

	MOVIESCENETRACKS_API UMovieScene3DTransformPropertySystem(const FObjectInitializer& ObjInit);

	MOVIESCENETRACKS_API virtual void OnRun(FSystemTaskPrerequisites& InPrerequisites, FSystemSubsequentTasks& Subsequents) override;
};
