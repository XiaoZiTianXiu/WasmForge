// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "NavLogTypes.h"

namespace NavLogQuery
{
	// Empty (no filter) or a known name, case-insensitive. Lets callers reject typos instead of
	// silently matching nothing.
	bool IsValidEventType(const FString& EventTypeFilter);
	bool IsValidFocusCause(const FString& FocusCauseFilter);

	bool RecordMatchesWidget(const FNavLogRecord& R, const FString& NameFilterLower);
	TArray<FNavLogRecord> FilterEvents(const TArray<FNavLogRecord>& NewestFirst,
		const FString& WidgetNameFilter, const FString& EventTypeFilter,
		const FString& FocusCauseFilter, int32 UserIndex, int32 MaxCount);
	TArray<FNavLogTimelineEntry> BuildTimeline(const TArray<FNavLogRecord>& NewestFirst,
		const FString& EventTypeFilter, const FString& FocusCauseFilter, int32 UserIndex, int32 MaxCount);
	FFocusPathResult ReconstructPath(const TArray<FNavLogRecord>& NewestFirst,
		const FString& WidgetName, int32 OccurrenceFromEnd);

	// Build the full correlated result from an already-located focus record at NewestFirst[FocusIdx].
	// Shared by name-based (ReconstructPath) and seq-based (ReconstructBySeq) entry points.
	FFocusPathResult BuildResultFromFocusIndex(const TArray<FNavLogRecord>& NewestFirst, int32 FocusIdx);

	// Locate the record whose Seq == Seq. FocusReceived -> full correlation; other event types ->
	// the record bare (bFound=true, no linked input/nav). bFound=false if the seq is absent/evicted.
	FFocusPathResult ReconstructBySeq(const TArray<FNavLogRecord>& NewestFirst, int64 Seq);
}
