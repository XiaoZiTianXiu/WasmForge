// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ITimeSlider.h"
#include "AnimatedRange.h"
#include "Misc/FrameTime.h"

FAnimatedRange ITimeSliderController::GetViewRange() const
{
	return FAnimatedRange();
}

FAnimatedRange ITimeSliderController::GetClampRange() const
{
	return FAnimatedRange();
}

TRange<FFrameNumber> ITimeSliderController::GetPlayRange() const
{
	return TRange<FFrameNumber>();
}

TRange<FFrameNumber> ITimeSliderController::GetTimeBounds() const
{
	return TRange<FFrameNumber>();
}

TRange<FFrameNumber> ITimeSliderController::GetSelectionRange() const
{
	return TRange<FFrameNumber>();
}

TArray<TRange<FFrameNumber>> ITimeSliderController::GetMarkedFrameRanges() const
{
	return TArray<TRange<FFrameNumber>>();
}

FFrameTime ITimeSliderController::GetScrubPosition() const
{
	return FFrameTime();
}

void ITimeSliderController::SetScrubPosition(FFrameTime InTime, bool bEvaluate)
{
}

void  ITimeSliderController::SetStoppedPosition(FFrameTime InTime)
{
}

void ITimeSliderController::SetViewRange(double NewRangeMin, double NewRangeMax, EViewRangeInterpolation Interpolation)
{
}

void ITimeSliderController::SetClampRange(double NewRangeMin, double NewRangeMax)
{
}

void ITimeSliderController::RescaleViewRange(const double InOldWidth, const double InNewWidth)
{
	// Reject non finite widths, they would produce a non finite view range
	if (!FMath::IsFinite(InOldWidth) || !FMath::IsFinite(InNewWidth))
	{
		return;
	}

	// Skip sub-pixel widths, a collapsed widget cannot rescale meaningfully
	if (InOldWidth < 1.0 || InNewWidth < 1.0)
	{
		return;
	}

	const TRange<double> OldRange = GetViewRange().GetAnimationTarget();
	if (!OldRange.HasLowerBound() || !OldRange.HasUpperBound() || OldRange.IsEmpty())
	{
		return;
	}

	const TRange<double> ClampRange = GetClampRange();
	if (!ClampRange.HasLowerBound() || !ClampRange.HasUpperBound())
	{
		return;
	}

	// Zoom by the difference in horizontal size
	const double WidthDifference = InNewWidth - InOldWidth;
	const double NewRangeMin = OldRange.GetLowerBoundValue();
	const double NewRangeMax = OldRange.GetUpperBoundValue() + (WidthDifference * OldRange.Size<double>() / InOldWidth);
	// Reject non finite bounds, whether from a non finite stored range or from rescale overflow
	if (!FMath::IsFinite(NewRangeMin) || !FMath::IsFinite(NewRangeMax))
	{
		return;
	}

	const double ClampRangeMin = ClampRange.GetLowerBoundValue();
	const double ClampRangeMax = ClampRange.GetUpperBoundValue();
	if (NewRangeMin < ClampRangeMin || NewRangeMax > ClampRangeMax)
	{
		const double NewClampRangeMin = FMath::Min(NewRangeMin, ClampRangeMin);
		const double NewClampRangeMax = FMath::Max(NewRangeMax, ClampRangeMax);
		SetClampRange(NewClampRangeMin, NewClampRangeMax);
	}

	SetViewRange(NewRangeMin, NewRangeMax, EViewRangeInterpolation::Immediate);
}

void ITimeSliderController::SetPlayRange(FFrameNumber RangeStart, int32 RangeDuration)
{
}

void ITimeSliderController::SetSelectionRange(const TRange<FFrameNumber>& NewRange)
{
}

void ITimeSliderController::SetPlaybackStatus(ETimeSliderPlaybackStatus InStatus)
{
}

ETimeSliderPlaybackStatus ITimeSliderController::GetPlaybackStatus() const
{
	return ETimeSliderPlaybackStatus::Stopped;
}