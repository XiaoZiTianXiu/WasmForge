// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"
#include "MovieSceneSequenceTickManagerClient.generated.h"


class FMovieSceneEntitySystemRunner;

/**
 * Interface for objects that are to be ticked by the tick manager.
 */
UINTERFACE(MinimalAPI)
class UMovieSceneSequenceTickManagerClient
	: public UInterface
{
public:
	GENERATED_BODY()
};

class IMovieSceneSequenceTickManagerClient
{
public:
	GENERATED_BODY()

	virtual void TickFromSequenceTickManager(float DeltaSeconds, FMovieSceneEntitySystemRunner* Runner) = 0;
};
