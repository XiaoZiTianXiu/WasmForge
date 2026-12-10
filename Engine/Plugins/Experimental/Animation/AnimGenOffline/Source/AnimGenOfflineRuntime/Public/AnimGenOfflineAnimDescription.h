// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"

struct FMovieSceneStringChannel;

// Where the description of the next generation comes from. None means no description support or a section without frames.
enum class EAnimGenOfflineAnimDescriptionSource : uint8
{
	None,
	Text,
	Keys,
	Default
};

// Where one anim description segment comes from, for scripts and the section display.
struct FAnimGenOfflineAnimDescriptionSegmentSource
{
	// The segment the text, the keys or the default gave before long segments were split. The parts of one split share it.
	int32 SourceSegmentIndex = 0;

	// The key of the description channel that starts the source segment, or INDEX_NONE for a text or the default.
	int32 SourceKeyIndex = INDEX_NONE;

	// Whether the segment is one part of a longer segment that was split to fit the longest segment of the generator.
	bool bAutoSplit = false;
};

namespace UE::AnimGenOffline
{
	// Splits NumFrames model frames by the keys of a channel. Keys without text are skipped, every other key starts a segment.
	// OutKeyIndices, when given, gets the channel index of the key that starts each segment. Pure channel math.
	ANIMGENOFFLINERUNTIME_API void BuildAnimDescriptionSegments(const FMovieSceneStringChannel& Keys,
		FFrameRate TickResolution,
		FFrameNumber SectionStartTick,
		FFrameRate ModelFrameRate,
		int32 NumFrames,
		TArray<FString>& OutDescriptions,
		TArray<int32>& OutNumFrames,
		TArray<int32>* OutKeyIndices = nullptr);

	// Splits each segment longer than MaxSegmentFrames into the fewest parts that fit, differing by at most one frame, with its text.
	// SourceKeyIndices holds the first key of each segment or is empty. A MaxSegmentFrames of 0 splits nothing.
	ANIMGENOFFLINERUNTIME_API void SplitLongAnimDescriptionSegments(int32 MaxSegmentFrames,
		TArray<FString>& InOutDescriptions,
		TArray<int32>& InOutNumFrames,
		TConstArrayView<int32> SourceKeyIndices,
		TArray<FAnimGenOfflineAnimDescriptionSegmentSource>& OutSources);
}
