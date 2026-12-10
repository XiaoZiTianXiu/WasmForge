// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneTrackEvaluationField.h"
#include "MovieSceneTrack.h"
#include "MovieSceneSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneTrackEvaluationField)


FMovieSceneTrackEvaluationData FMovieSceneTrackEvaluationData::FromSection(UMovieSceneSection* InSection)
{
	FMovieSceneTrackEvaluationData NewData;
	NewData.Section = InSection;
	return NewData;
}

FMovieSceneTrackEvaluationData FMovieSceneTrackEvaluationData::FromTrack(UMovieSceneTrack* InTrack)
{
	FMovieSceneTrackEvaluationData NewData;
	NewData.Track = InTrack;
	return NewData;
}
