// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Channels/MovieSceneCurveChannelCommon.h"
#include "Curves/RichCurve.h"
#include "Curves/RealCurve.h"

// Transient cache carried between EvaluateTangentAtThisTime and SetTangentsAtThisTime.
// Records the tangent values to restore plus the predecessor key's curve type. Phase-1
// uses TangentMode/InterpMode/bHasPreviousKey to decide whether to inherit the prior
// curve type or force a break; phase-2 (TangentCompensation::CompensateTranslationTangents)
// mutates Tangent/TangentMode/InterpMode in place after running the local->world->local
// compensation for translation channels.
struct FMovieSceneConstraintTangentCacheEntry
{
	FMovieSceneTangentData Tangent;
	// OLD (pre-compensation) channel value at the frame. Captured by EvaluateTangentAtThisTime
	// before the section is modified; needed by CompensateRotationTangents to reconstruct the
	// old rotation (the channels hold the NEW compensated values by the time it runs).
	double                 Value           = 0.0;
	ERichCurveTangentMode  TangentMode     = RCTM_Break;
	ERichCurveInterpMode   InterpMode      = RCIM_Cubic;
	bool                   bHasPreviousKey = false;
};

