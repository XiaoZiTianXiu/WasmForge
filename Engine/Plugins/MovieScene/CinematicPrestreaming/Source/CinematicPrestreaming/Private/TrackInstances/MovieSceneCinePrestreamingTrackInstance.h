// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/TrackInstance/MovieSceneTrackInstance.h"
#include "MovieSceneCinePrestreamingTrackInstance.generated.h"

UCLASS()
class UMovieSceneCinePrestreamingTrackInstance : public UMovieSceneTrackInstance
{
	GENERATED_BODY()

protected:
	/** UMovieSceneTrackInstance interface */
	void OnInputAdded(const FMovieSceneTrackInstanceInput& InInput) override;
	void OnInputRemoved(const FMovieSceneTrackInstanceInput& InInput) override;
	void OnAnimate() override;
};
