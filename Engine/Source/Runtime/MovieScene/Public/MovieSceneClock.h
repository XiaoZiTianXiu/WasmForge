// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/FrameRate.h"
#include "MovieSceneSignedObject.h"
#include "UObject/Object.h"
#include "MovieSceneClock.generated.h"

struct FMovieSceneTimeController;
struct FMovieSceneSequenceTransform;
struct FMovieSceneSectionTimingParametersFrames;

class UMovieSceneSubSection;

/**
 * 
 */
UCLASS(MinimalAPI)
class UMovieSceneClock : public UMovieSceneSignedObject
{
public:

	GENERATED_BODY()

	MOVIESCENE_API virtual TSharedPtr<FMovieSceneTimeController> MakeTimeController(UObject* PlaybackContext) const;

	virtual bool MakeSubSequenceTransform(const FMovieSceneSectionTimingParametersFrames& Timing, const UMovieSceneSubSection* SubSection, FMovieSceneSequenceTransform& OutTransform) const
	{
		return false;
	}

	virtual void HandleTickResolutionChange(FFrameRate PreviousTickResolution, FFrameRate NewTickResolution)
	{}
};


UCLASS(MinimalAPI)
class UMovieSceneExternalClock : public UMovieSceneClock
{
public:

	GENERATED_BODY()

	MOVIESCENE_API virtual TSharedPtr<FMovieSceneTimeController> MakeTimeController(UObject* PlaybackContext) const override;

	UPROPERTY()
	FSoftObjectPath CustomClockSourcePath;
};


