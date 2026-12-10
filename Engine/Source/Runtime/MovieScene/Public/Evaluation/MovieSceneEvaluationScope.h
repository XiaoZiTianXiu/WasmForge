// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MovieSceneSection.h"
#include "Evaluation/MovieSceneEvaluationKey.h"

struct FMovieSceneEvaluationScope
{
	FMovieSceneEvaluationScope()
		: Key()
		, CompletionMode(EMovieSceneCompletionMode::KeepState)
	{
	}

	FMovieSceneEvaluationScope(const FMovieSceneEvaluationKey& InKey, EMovieSceneCompletionMode InCompletionMode)
		: Key(InKey)
		, CompletionMode(InCompletionMode)
	{
	}

	FMovieSceneEvaluationKey Key;
	EMovieSceneCompletionMode CompletionMode;
};