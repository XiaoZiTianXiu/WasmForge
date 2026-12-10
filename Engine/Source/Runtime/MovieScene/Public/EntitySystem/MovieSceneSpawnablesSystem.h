// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/MovieSceneEntitySystem.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "MovieSceneSpawnablesSystem.generated.h"

class UObject;
struct FMovieSceneAnimTypeID;

UCLASS(MinimalAPI)
class UMovieSceneSpawnablesSystem : public UMovieSceneEntitySystem
{
public:

	GENERATED_BODY()

	UMovieSceneSpawnablesSystem(const FObjectInitializer& ObjInit);

	MOVIESCENE_API static FMovieSceneAnimTypeID GetAnimTypeID();

private:

	virtual void OnRun(FSystemTaskPrerequisites& InPrerequisites, FSystemSubsequentTasks& Subsequents) override final;
};



