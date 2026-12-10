// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieScene/MovieSceneCameraFramingZoneTrack.h"
#include "MovieScene/MovieSceneCameraFramingZoneSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneCameraFramingZoneTrack)

UMovieSceneCameraFramingZoneTrack::UMovieSceneCameraFramingZoneTrack(const FObjectInitializer& Init)
	: Super(Init)
{
	EvalOptions.bEvaluateNearestSection_DEPRECATED = EvalOptions.bCanEvaluateNearestSection = true;
	SupportedBlendTypes = FMovieSceneBlendTypeField::All();
}

bool UMovieSceneCameraFramingZoneTrack::SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const
{
	return SectionClass == UMovieSceneCameraFramingZoneSection::StaticClass();
}

UMovieSceneSection* UMovieSceneCameraFramingZoneTrack::CreateNewSection()
{
	return NewObject<UMovieSceneCameraFramingZoneSection>(this, NAME_None, RF_Transactional);
}

