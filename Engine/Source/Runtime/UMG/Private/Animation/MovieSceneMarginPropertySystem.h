// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Layout/Margin.h"
#include "Systems/MovieScenePropertySystem.h"
#include "MovieSceneMarginPropertySystem.generated.h"

Expose_TNameOf(FMargin);

UCLASS(MinimalAPI)
class UMovieSceneMarginPropertySystem : public UMovieScenePropertySystem
{
public:

	GENERATED_BODY()
	
	UMG_API UMovieSceneMarginPropertySystem(const FObjectInitializer& ObjInit);

	UMG_API virtual void OnRun(FSystemTaskPrerequisites& InPrerequisites, FSystemSubsequentTasks& Subsequents) override;
};

