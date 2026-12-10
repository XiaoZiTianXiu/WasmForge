// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tracks/MovieScenePropertyTrack.h"

#include "MovieSceneCameraFramingZoneTrack.generated.h"

UCLASS( MinimalAPI )
class UMovieSceneCameraFramingZoneTrack : public UMovieScenePropertyTrack
{
	GENERATED_BODY()

public:

	UMovieSceneCameraFramingZoneTrack(const FObjectInitializer& Init);
	
	// UMovieSceneTrack interface.
	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	virtual UMovieSceneSection* CreateNewSection() override;
};

