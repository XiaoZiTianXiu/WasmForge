// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Math/Range.h"
#include "ViewRangeInterpolation.h"

struct FFrameTime;
struct FFrameNumber;
struct FMovieSceneSequenceID;
enum class ENearestKeyOption : uint8;

enum class EMarkedFrameType : uint8
{
	SingleFrame,
	FrameRange,
	All
};

DECLARE_DELEGATE_ThreeParams(FOnScrubPositionChanged, FFrameTime, bool, bool)
DECLARE_DELEGATE_TwoParams(FOnViewRangeChanged, TRange<double>, EViewRangeInterpolation)
DECLARE_DELEGATE_OneParam(FOnTimeRangeChanged, TRange<double>)
DECLARE_DELEGATE_OneParam(FOnFrameRangeChanged, TRange<FFrameNumber>)
DECLARE_DELEGATE_ThreeParams(FOnSetMarkedFrame, int32, FFrameNumber, FFrameNumber)
DECLARE_DELEGATE_OneParam(FOnAddMarkedFrame, FFrameNumber)
DECLARE_DELEGATE_TwoParams(FOnAddMarkedFrameRange, FFrameNumber, FFrameNumber)
DECLARE_DELEGATE_OneParam(FOnDeleteMarkedFrames, EMarkedFrameType)
DECLARE_DELEGATE_RetVal_TwoParams(FFrameNumber, FOnGetNearestKey, FFrameTime, ENearestKeyOption)
DECLARE_DELEGATE_OneParam(FOnScrubPositionParentChanged, FMovieSceneSequenceID)
