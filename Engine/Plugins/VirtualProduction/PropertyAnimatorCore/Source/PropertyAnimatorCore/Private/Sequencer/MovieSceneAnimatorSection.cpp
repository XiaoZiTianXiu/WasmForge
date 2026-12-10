// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/MovieSceneAnimatorSection.h"

UMovieSceneAnimatorSection::UMovieSceneAnimatorSection()
	: UMovieSceneSection()
{
	bSupportsInfiniteRange = false;
	EvalOptions.CompletionMode = EMovieSceneCompletionMode::RestoreState;
}

void UMovieSceneAnimatorSection::SetEvalTimeMode(EMovieSceneAnimatorEvalTimeMode InMode)
{
	EvalTimeMode = InMode;
}

void UMovieSceneAnimatorSection::SetCustomStartTime(double InTime)
{
	CustomStartTime = InTime;
}

void UMovieSceneAnimatorSection::SetCustomEndTime(double InTime)
{
	CustomEndTime = InTime;
}
