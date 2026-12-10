// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UMovieSceneCinematicShotSection;
class UMovieSceneSequence;

class IMovieRendererInterface
{
public:
	virtual ~IMovieRendererInterface()= default;

	/* Render the given movie scene sequence */
	virtual void RenderMovie(UMovieSceneSequence*, const TArray<UMovieSceneCinematicShotSection*>& InSections) = 0;

	/* The display name */
	virtual FString GetDisplayName() const = 0;
};
