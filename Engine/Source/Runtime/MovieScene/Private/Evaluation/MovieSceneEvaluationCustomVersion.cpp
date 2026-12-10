// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Evaluation/MovieSceneEvaluationCustomVersion.h"
#include "Serialization/CustomVersion.h"

// Register the custom version with core
FCustomVersionRegistration GRegisterMovieSceneEvaluationCustomVersion(FMovieSceneEvaluationCustomVersion::GUID, FMovieSceneEvaluationCustomVersion::LatestVersion, TEXT("MovieSceneEvaluation"));
