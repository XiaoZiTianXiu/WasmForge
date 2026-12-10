// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieSceneTimeHelpers.h"
#include "Misc/FrameRate.h"

#include "SequencerScriptingRange.generated.h"

class UMovieScene;
class UMovieSceneSequence;


/**
 * A frame range for Sequencer scripting. Ranges returned by functions such as make_range, get_playback_range or
 * compute_effective_range carry their own frame rate. A range built in script has no frame rate: its frames are read in
 * the unit of the function it is passed to (display rate frames for evaluate_keys, the TimeUnit argument for transform).
 */
USTRUCT(BlueprintType)
struct FSequencerScriptingRange
{
	GENERATED_BODY()

	/** Rate that set_start_seconds and set_end_seconds give a range that has no frame rate. */
	static FFrameRate GetSecondsFrameRate()
	{
		return FFrameRate(60000, 1);
	}

	FSequencerScriptingRange()
		: bHasStart(0), bHasEnd(0), InclusiveStart(0), ExclusiveEnd(0), InternalRate(0, 0)
	{}

	/** Whether InclusiveStart and ExclusiveEnd are in a known frame rate; false for a range built in script. */
	bool HasFrameRate() const
	{
		return InternalRate.IsValid();
	}

	static FSequencerScriptingRange FromNative(const TRange<FFrameNumber>& InRange, FFrameRate InputRate)
	{
		FSequencerScriptingRange NewRange;
		NewRange.InternalRate = InputRate;
		NewRange.bHasStart = InRange.GetLowerBound().IsClosed();
		NewRange.bHasEnd   = InRange.GetUpperBound().IsClosed();

		if (NewRange.bHasStart)
		{
			NewRange.InclusiveStart = UE::MovieScene::DiscreteInclusiveLower(InRange).Value;
		}

		if (NewRange.bHasEnd)
		{
			NewRange.ExclusiveEnd = UE::MovieScene::DiscreteExclusiveUpper(InRange).Value;
		}

		return NewRange;
	}

	static FSequencerScriptingRange FromNative(const TRange<FFrameNumber>& InRange, FFrameRate InputRate, FFrameRate InOutputRate)
	{
		FSequencerScriptingRange NewRange;
		NewRange.InternalRate = InOutputRate;
		NewRange.bHasStart = InRange.GetLowerBound().IsClosed();
		NewRange.bHasEnd   = InRange.GetUpperBound().IsClosed();

		if (NewRange.bHasStart)
		{
			NewRange.InclusiveStart = ConvertFrameTime(UE::MovieScene::DiscreteInclusiveLower(InRange), InputRate, InOutputRate).FloorToFrame().Value;
		}

		if (NewRange.bHasEnd)
		{
			NewRange.ExclusiveEnd = ConvertFrameTime(UE::MovieScene::DiscreteExclusiveUpper(InRange), InputRate, InOutputRate).FloorToFrame().Value;
		}

		return NewRange;
	}


	/** Converts to OutputRate, reading the frames of a range without a frame rate as frames at OutputRate. */
	TRange<FFrameNumber> ToNative(FFrameRate OutputRate) const
	{
		return ToNative(OutputRate, OutputRate);
	}

	/** Converts to OutputRate, reading the frames of a range without a frame rate as frames at UnsetRate. */
	TRange<FFrameNumber> ToNative(FFrameRate OutputRate, FFrameRate UnsetRate) const
	{
		TRange<FFrameNumber> Result;
		const FFrameRate SourceRate = HasFrameRate() ? InternalRate : UnsetRate;

		if (bHasStart)
		{
			const FFrameNumber FrameNumber = ConvertFrameTime(InclusiveStart, SourceRate, OutputRate).FloorToFrame();
			Result.SetLowerBound(TRangeBound<FFrameNumber>::Inclusive(FrameNumber));
		}

		if (bHasEnd)
		{
			const FFrameNumber FrameNumber = ConvertFrameTime(ExclusiveEnd, SourceRate, OutputRate).FloorToFrame();
			Result.SetUpperBound(TRangeBound<FFrameNumber>::Exclusive(FrameNumber));
		}

		return Result;
	}

	UPROPERTY(BlueprintReadWrite, Category=Range, meta=(ScriptName="HasStartValue"))
	uint8 bHasStart : 1;

	UPROPERTY(BlueprintReadWrite, Category=Range, meta=(ScriptName="HasEndValue"))
	uint8 bHasEnd : 1;

	UPROPERTY(BlueprintReadWrite, Category=Range)
	int32 InclusiveStart;

	UPROPERTY(BlueprintReadWrite, Category=Range)
	int32 ExclusiveEnd;

	/** Frame rate of InclusiveStart and ExclusiveEnd; invalid for a range built in script. */
	UPROPERTY()
	FFrameRate InternalRate;
};
