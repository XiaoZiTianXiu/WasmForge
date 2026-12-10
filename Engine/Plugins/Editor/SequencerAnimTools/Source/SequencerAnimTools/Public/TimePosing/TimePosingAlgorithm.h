// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Channels/MovieSceneChannelData.h"
#include "Containers/ArrayView.h"
#include "KeyParams.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameTime.h"
#include "Misc/Optional.h"
#include "TimePosing/TimePosingData.h"

namespace UE::AIE::TimePosing::Private
{
	/**
	 * (Re)write a key at each of the four anchors (FarLeft, MiddleLeft, MiddleRight, FarRight) on
	 * InChannel at the channel's current pre-delta value. Callers invoke this only after the
	 * playhead key has been rewound to its pre-drag value, so evaluating any anchor here yields the
	 * pre-pose baseline. The anchor key is written unconditionally (not skipped when one already
	 * exists) so an authored value sitting on an anchor frame is reset to the baseline - the seal is
	 * always re-pinned when the flag is on.
	 *
	 * Every anchor is sampled up front, before any key is written, because writing one changes what
	 * Evaluate returns at nearby frames - sampling first keeps every anchor's value and interpolation
	 * read from the same original curve. AddKeyToChannel adopts the previous key's interpolation via
	 * GetInterpolationMode (falling back to InDefaultInterpolation when the channel has no earlier
	 * key) for a new key, and updates value-in-place (preserving interpolation) for an existing one;
	 * it also dedups the collapsed-middle case (MiddleLeft == MiddleRight) onto a single key.
	 *
	 * Callers run ApplyTimePosingDelta immediately afterwards, which folds the weighted pose delta
	 * into these keys (the far anchors sit at weight 0 and stay pinned to the pre-delta value, sealing
	 * the pose; the middles receive the full delta) and re-solves tangents via AutoSetTangents.
	 */
	template<typename ChannelType>
	void EnsureBoundaryKeys(ChannelType* InChannel, const UTimePosingData& InData, EMovieSceneKeyInterpolation InDefaultInterpolation)
	{
		using CurveValueType = typename ChannelType::CurveValueType;

		if (!InChannel)
		{
			return;
		}

		const EAnchor Anchors[] = { EAnchor::FarLeft, EAnchor::MiddleLeft, EAnchor::MiddleRight, EAnchor::FarRight };
		constexpr int32 NumAnchors = UE_ARRAY_COUNT(Anchors);

		FFrameNumber AnchorFrames[NumAnchors];
		CurveValueType Baselines[NumAnchors] = {};
		EMovieSceneKeyInterpolation Interps[NumAnchors] = {};

		// Pass 1: sample the baseline value and interpolation from the original curve, before any
		// write can perturb Evaluate / GetInterpolationMode at a neighboring anchor. Unqualified so ADL
		// picks the concrete FMovieScene{Float,Double}Channel overloads (which read the previous key),
		// not the generic UE::MovieScene fallback template.
		for (int32 Index = 0; Index < NumAnchors; ++Index)
		{
			AnchorFrames[Index] = InData.GetAnchorTime(Anchors[Index]);
			CurveValueType Value{};
			InChannel->Evaluate(FFrameTime(AnchorFrames[Index]), Value);
			Baselines[Index] = Value;
			Interps[Index] = GetInterpolationMode(InChannel, AnchorFrames[Index], InDefaultInterpolation);
		}

		// Pass 2: write every anchor. AddKeyToChannel resets an existing key's value (keeping its
		// interpolation) and adds a missing one with the sampled interpolation.
		for (int32 Index = 0; Index < NumAnchors; ++Index)
		{
			AddKeyToChannel(InChannel, AnchorFrames[Index], Baselines[Index], Interps[Index]);
		}
	}
}

namespace UE::AIE::TimePosing
{
	/**
	 * Apply Time Posing falloff to a contiguous range of channels.
	 *
	 * For each channel in InChannels[InStartChannelIndex .. InEndChannelIndex] (both inclusive),
	 * iterates the keys whose time falls within [FarLeft, FarRight], computes the falloff weight
	 * at the key's time, multiplies it by InFullDelta, and adds the result to the existing key
	 * value. After all keys on a given channel are updated, AutoSetTangents() is called once on
	 * that channel so auto-tangent keys re-evaluate.
	 *
	 * Keys whose time is outside the range, or at the boundary where ComputeWeight returns unset,
	 * are skipped untouched. If no key on a channel is modified, AutoSetTangents() is not invoked
	 * for that channel.
	 *
	 * The caller is responsible for:
	 *  - Calling Modify() on the owning UMovieSceneSection(s) inside a FScopedTransaction
	 *  - Ensuring the channel pointers in InChannels remain valid for the duration of the call
	 *  - Including the concrete channel header (e.g. Channels/MovieSceneFloatChannel.h) at the
	 *    instantiation site so the template resolves AutoSetTangents() / GetData().
	 *
	 * When bInSetKeyOnBoundaries is true, each processed channel first has its four anchor keys
	 * (re)written at the pre-delta value (see Private::EnsureBoundaryKeys), using InDefaultInterpolation
	 * as the fallback interpolation. Those keys are written before the delta pass below, so they are
	 * weighted and updated in the same loop.
	 *
	 * @tparam ChannelType FMovieSceneFloatChannel or FMovieSceneDoubleChannel (anything that
	 *                     exposes GetData()->GetTimes()/GetValues() and AutoSetTangents()).
	 */
	template<typename ChannelType>
	void ApplyTimePosingDelta(
		TArrayView<ChannelType*> InChannels,
		int32 InStartChannelIndex,
		int32 InEndChannelIndex,
		double InFullDelta,
		const UTimePosingData& InData,
		bool bInSetKeyOnBoundaries = false,
		EMovieSceneKeyInterpolation InDefaultInterpolation = EMovieSceneKeyInterpolation::SmartAuto)
	{
		using ChannelValueType = typename ChannelType::ChannelValueType;   // FMovieSceneFloatValue / FMovieSceneDoubleValue
		using CurveValueType = typename ChannelType::CurveValueType;       // float / double

		const int32 NumChannels = InChannels.Num();
		if (NumChannels == 0 || InFullDelta == 0.0)
		{
			return;
		}

		const int32 StartInclusive = FMath::Max(InStartChannelIndex, 0);
		const int32 EndInclusive = FMath::Min(InEndChannelIndex, NumChannels - 1);

		for (int32 ChannelIdx = StartInclusive; ChannelIdx <= EndInclusive; ++ChannelIdx)
		{
			ChannelType* Channel = InChannels[ChannelIdx];
			if (!Channel)
			{
				continue;
			}

			if (bInSetKeyOnBoundaries)
			{
				// (Re)write the anchor keys before sampling Times/Values so the delta pass below
				// weights and folds the pose into them alongside the pre-existing keys.
				Private::EnsureBoundaryKeys(Channel, InData, InDefaultInterpolation);
			}

			TMovieSceneChannelData<ChannelValueType> ChannelData = Channel->GetData();
			TArrayView<const FFrameNumber> Times = ChannelData.GetTimes();
			TArrayView<ChannelValueType> Values = ChannelData.GetValues();

			bool bAnyModified = false;
			for (int32 KeyIdx = 0; KeyIdx < Times.Num(); ++KeyIdx)
			{
				const TOptional<double> Weight = InData.ComputeWeight(Times[KeyIdx]);
				if (!Weight.IsSet())
				{
					// Key is at/outside the falloff range; leave it alone.
					continue;
				}

				Values[KeyIdx].Value += static_cast<CurveValueType>(*Weight * InFullDelta);
				bAnyModified = true;
			}

			if (bAnyModified)
			{
				Channel->AutoSetTangents();
			}
		}
	}
}
