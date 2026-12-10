// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tracks/MovieSceneAudioTrack.h"

#include "MetaHumanPerformanceMovieSceneAudioTrack.generated.h"

/**
 * Implements a UMovieSceneAudioTrack customized for the MetaHumanPerformance plugin
 */
UCLASS(MinimalAPI)
class UMetaHumanPerformanceMovieSceneAudioTrack :
	 public UMovieSceneAudioTrack
 {
	GENERATED_BODY()

public:

	UMetaHumanPerformanceMovieSceneAudioTrack(const FObjectInitializer& InObjectInitializer);

	//~ UMovieSceneTrack interface
	virtual UMovieSceneSection* CreateNewSection() override;
};