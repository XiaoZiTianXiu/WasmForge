// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineAnimDescription.h"

#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Containers/ArrayView.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FrameTime.h"

namespace UE::AnimGenOffline
{
	void BuildAnimDescriptionSegments(const FMovieSceneStringChannel& Keys,
		FFrameRate TickResolution,
		FFrameNumber SectionStartTick,
		FFrameRate ModelFrameRate,
		int32 NumFrames,
		TArray<FString>& OutDescriptions,
		TArray<int32>& OutNumFrames,
		TArray<int32>* OutKeyIndices)
	{
		OutDescriptions.Reset();
		OutNumFrames.Reset();
		if (OutKeyIndices)
		{
			OutKeyIndices->Reset();
		}

		if (NumFrames <= 0)
		{
			return;
		}

		const TMovieSceneChannelData<const FString> ChannelData = Keys.GetData();
		const TArrayView<const FFrameNumber> KeyTimes = ChannelData.GetTimes();
		const TArrayView<const FString> KeyValues = ChannelData.GetValues();
		const int32 NumKeys = KeyTimes.Num();

		if (NumKeys == 0)
		{
			return;
		}

		TArray<int32, TInlineAllocator<16>> SegmentStartFrames;
		SegmentStartFrames.Reserve(NumKeys);
		OutDescriptions.Reserve(NumKeys);
		OutNumFrames.Reserve(NumKeys);
		if (OutKeyIndices)
		{
			OutKeyIndices->Reserve(NumKeys);
		}

		for (int32 KeyIndex = 0; KeyIndex < NumKeys; ++KeyIndex)
		{
			const FFrameNumber& KeyTime = KeyTimes[KeyIndex];
			const FString& KeyValue = KeyValues[KeyIndex];

			const FFrameNumber RelativeFrame = FFrameRate::TransformTime(
				FFrameTime(KeyTime - SectionStartTick), TickResolution, ModelFrameRate).RoundToFrame();
			const int32 FrameIndex = FMath::Max(0, RelativeFrame.Value);

			if (KeyValue.IsEmpty())
			{
				// Empty keys inherit the surrounding context rather than create an empty segment.
				continue;
			}

			if (FrameIndex >= NumFrames)
			{
				continue;
			}

			// Multiple keys snapping to the same grid frame: keep the latest description for that frame.
			if (SegmentStartFrames.Num() > 0 && SegmentStartFrames.Last() == FrameIndex)
			{
				OutDescriptions.Last() = KeyValue;
				if (OutKeyIndices)
				{
					OutKeyIndices->Last() = KeyIndex;
				}
				continue;
			}

			// Every kept key starts a segment, also one with the text of the segment before it, so a key can split a long motion.
			SegmentStartFrames.Add(FrameIndex);
			OutDescriptions.Add(KeyValue);
			if (OutKeyIndices)
			{
				OutKeyIndices->Add(KeyIndex);
			}
		}

		const int32 NumSegments = SegmentStartFrames.Num();
		if (NumSegments == 0)
		{
			return;
		}

		// A first kept key past frame 0 extends back to frame 0, so its description also covers the frames before it.
		if (SegmentStartFrames[0] > 0)
		{
			SegmentStartFrames[0] = 0;
		}

		// Convert start frames to counts per segment. The last segment runs to NumFrames.
		for (int32 SegmentIndex = 0; SegmentIndex < NumSegments - 1; ++SegmentIndex)
		{
			OutNumFrames.Add(SegmentStartFrames[SegmentIndex + 1] - SegmentStartFrames[SegmentIndex]);
		}
		OutNumFrames.Add(NumFrames - SegmentStartFrames[NumSegments - 1]);
	}

	void SplitLongAnimDescriptionSegments(int32 MaxSegmentFrames,
		TArray<FString>& InOutDescriptions,
		TArray<int32>& InOutNumFrames,
		TConstArrayView<int32> SourceKeyIndices,
		TArray<FAnimGenOfflineAnimDescriptionSegmentSource>& OutSources)
	{
		const int32 NumSourceSegments = FMath::Min(InOutDescriptions.Num(), InOutNumFrames.Num());
		const auto GetNumParts = [MaxSegmentFrames](int32 SegmentFrames)
			{
				return MaxSegmentFrames > 0 && SegmentFrames > MaxSegmentFrames ? FMath::DivideAndRoundUp(SegmentFrames, MaxSegmentFrames) : 1;
			};
		int32 NumSegments = 0;
		for (int32 SourceIndex = 0; SourceIndex < NumSourceSegments; ++SourceIndex)
		{
			NumSegments += GetNumParts(InOutNumFrames[SourceIndex]);
		}

		OutSources.Reset(NumSegments);
		TArray<FString> SplitDescriptions;
		TArray<int32> SplitNumFrames;
		const bool bSplitsAny = NumSegments != NumSourceSegments;
		if (bSplitsAny)
		{
			SplitDescriptions.Reserve(NumSegments);
			SplitNumFrames.Reserve(NumSegments);
		}
		for (int32 SourceIndex = 0; SourceIndex < NumSourceSegments; ++SourceIndex)
		{
			const int32 SegmentFrames = InOutNumFrames[SourceIndex];
			const int32 NumParts = GetNumParts(SegmentFrames);
			const int32 PartFrames = SegmentFrames / NumParts;
			const int32 NumLongerParts = SegmentFrames % NumParts;
			for (int32 PartIndex = 0; PartIndex < NumParts; ++PartIndex)
			{
				FAnimGenOfflineAnimDescriptionSegmentSource& Source = OutSources.AddDefaulted_GetRef();
				Source.SourceSegmentIndex = SourceIndex;
				Source.SourceKeyIndex = SourceKeyIndices.IsValidIndex(SourceIndex) ? SourceKeyIndices[SourceIndex] : INDEX_NONE;
				Source.bAutoSplit = NumParts > 1;
				if (bSplitsAny)
				{
					SplitDescriptions.Add(InOutDescriptions[SourceIndex]);
					SplitNumFrames.Add(PartFrames + (PartIndex < NumLongerParts ? 1 : 0));
				}
			}
		}
		if (bSplitsAny)
		{
			InOutDescriptions = MoveTemp(SplitDescriptions);
			InOutNumFrames = MoveTemp(SplitNumFrames);
		}
	}
}
