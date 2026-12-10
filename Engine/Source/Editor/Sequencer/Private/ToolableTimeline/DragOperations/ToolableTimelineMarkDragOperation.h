// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolableTimelineDragOperation.h"

struct FMovieSceneMarkedFrame;

namespace UE::Sequencer::ToolableTimeline
{

class FToolableTimeline;
struct FMouseInputData;

class FToolableTimelineMarkDragOperation : public FToolableTimelineDragOperation
{
public:
	FToolableTimelineMarkDragOperation(const FMouseInputData& InMouseInput
		, const TRange<double>& InViewRange, const TSet<int32>& InMarkedFrames);

	FToolableTimelineMarkDragOperation(const FMouseInputData& InMouseInput
		, const TRange<double>& InViewRange, const int32 InHitMarkIndex);

	//~ Begin FToolableTimelineDragOperation
	virtual void UpdateDrag(const FMouseInputData& InMouseInput) override;
	virtual void ResetDrag() override;
	//~ End FToolableTimelineDragOperation

	FFrameTime GetTotalDraggedMarkDelta() const;

	void ApplyDelta(const TSharedRef<FToolableTimeline>& InTimeline, const FFrameTime& InTotalDeltaTime);

	/** Write the cached initial frame numbers back verbatim, bypassing ApplyDelta's snapping so a
	 * cancelled drag cannot mutate off-grid marks */
	void RestoreInitialMarkTimes(const TSharedRef<FToolableTimeline>& InTimeline);

	bool SortMarkedFrames(const TSharedRef<FToolableTimeline>& InTimeline);

private:
	void CacheMarks(const FMouseInputData& InMouseInput, const int32 InHitMarkIndex, const bool bInFallbackToHitMark);
	void CacheMarks(const FMouseInputData& InMouseInput, const TSet<int32>& InMarkedFrames);

	/** Cache a mark's start frame as both its initial and current drag time. Callers validate the index. */
	void AddMarkToCache(const TArray<FMovieSceneMarkedFrame>& InMarkedFrames, const int32 InMarkIndex);

	/** Whether every cached index still names the mark this drag last wrote */
	bool AreCachedMarksCurrent(const TArray<FMovieSceneMarkedFrame>& InMarkedFrames) const;

	FFrameTime Recompute(const FMouseInputData& InMouseInput
		, const FFrameRate& InTickResolution, const FFrameRate& InDisplayRate, const bool bInSnapEnabled);

	/** Map of the indices of the marks being edited and their initial frame numbers when pressed */
	TMap<int32, FFrameNumber> InitialTimes;
	TMap<int32, FFrameNumber> CurrentTimes;

	FFrameTime TotalDraggedMarkDelta;
	int32 DraggedMarkIndex = INDEX_NONE;
};

} // namespace UE::Sequencer::ToolableTimeline
