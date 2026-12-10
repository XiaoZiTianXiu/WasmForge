// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolableTimelineMarkDragOperation.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MVVM/Selection/Selection.h"
#include "Sequencer.h"
#include "SequencerMarkedFrameHelper.h"
#include "ToolableTimeline/MouseInputData.h"

namespace UE::Sequencer::ToolableTimeline
{

FToolableTimelineMarkDragOperation::FToolableTimelineMarkDragOperation(const FMouseInputData& InMouseInput
	, const TRange<double>& InViewRange, const TSet<int32>& InMarkedFrames)
	: FToolableTimelineDragOperation(InMouseInput, InViewRange)
	, TotalDraggedMarkDelta(FFrameTime(0))
	, DraggedMarkIndex(INDEX_NONE)
{
	CacheMarks(InMouseInput, InMarkedFrames);
}

FToolableTimelineMarkDragOperation::FToolableTimelineMarkDragOperation(const FMouseInputData& InMouseInput
	, const TRange<double>& InViewRange, const int32 InHitMarkIndex)
	: FToolableTimelineDragOperation(InMouseInput, InViewRange)
	, TotalDraggedMarkDelta(FFrameTime(0))
	, DraggedMarkIndex(InHitMarkIndex)
{
	CacheMarks(InMouseInput, InHitMarkIndex, /*bInFallbackToHitMark=*/true);
}

void FToolableTimelineMarkDragOperation::UpdateDrag(const FMouseInputData& InMouseInput)
{
	FToolableTimelineDragOperation::UpdateDrag(InMouseInput);

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = InMouseInput.Timeline->GetTimeSliderController();
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderController->GetTimeSliderArgs().MarkedFrames.Get();

	// The marks can change while the button is held (Delete key, remote edits), and the cached indices
	// would then write onto the wrong marks. Stop the mark writes for the rest of the drag, matching the
	// full view's stale-bounds guard in HandleDragMarkRangeEdge. The empty check keeps the delta frozen
	// on later updates so carried keys and sections stop with the marks instead of tracking the mouse.
	if (CurrentTimes.IsEmpty() || !AreCachedMarksCurrent(MarkedFrames))
	{
		InitialTimes.Empty();
		CurrentTimes.Empty();
		return;
	}

	const FFrameRate TickResolution = TimeSliderController->GetTickResolution();
	const FFrameRate DisplayRate = TimeSliderController->GetDisplayRate();
	const bool bSnapEnabled = TimeSliderController->IsSnapEnabled();

	const FFrameTime NewTotalDraggedMarkDelta = Recompute(InMouseInput, TickResolution, DisplayRate, bSnapEnabled);
	TotalDraggedMarkDelta = NewTotalDraggedMarkDelta;

	for (const TPair<int32, FFrameNumber>& Pair : CurrentTimes)
	{
		TimeSliderController->MoveMarkToFrame(MarkedFrames, Pair.Key, Pair.Value);
	}
}

void FToolableTimelineMarkDragOperation::ResetDrag()
{
	InitialTimes.Empty();
	CurrentTimes.Empty();

	TotalDraggedMarkDelta = FFrameTime(0);
}

FFrameTime FToolableTimelineMarkDragOperation::GetTotalDraggedMarkDelta() const
{
	return TotalDraggedMarkDelta;
}

void FToolableTimelineMarkDragOperation::ApplyDelta(const TSharedRef<FToolableTimeline>& InTimeline
	, const FFrameTime& InTotalDeltaTime)
{
	TotalDraggedMarkDelta = InTotalDeltaTime;

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = InTimeline->GetTimeSliderController();
	const FFrameRate TickResolution = TimeSliderController->GetTickResolution();
	const FFrameRate DisplayRate = TimeSliderController->GetDisplayRate();
	const bool bSnapEnabled = TimeSliderController->IsSnapEnabled();

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderController->GetTimeSliderArgs().MarkedFrames.Get();

	// Stop writing when the marks changed under the drag (see UpdateDrag)
	if (!AreCachedMarksCurrent(MarkedFrames))
	{
		InitialTimes.Empty();
		CurrentTimes.Empty();
		return;
	}

	for (const TPair<int32, FFrameNumber>& Pair : InitialTimes)
	{
		const FFrameTime NewTickTime = SnapTime(FFrameTime(Pair.Value) + TotalDraggedMarkDelta
			, TickResolution, DisplayRate, bSnapEnabled);
		const FFrameNumber NewMarkTime = NewTickTime.FrameNumber;
		CurrentTimes.FindOrAdd(Pair.Key) = NewMarkTime;
		TimeSliderController->MoveMarkToFrame(MarkedFrames, Pair.Key, NewMarkTime);
	}
}

void FToolableTimelineMarkDragOperation::RestoreInitialMarkTimes(const TSharedRef<FToolableTimeline>& InTimeline)
{
	TotalDraggedMarkDelta = FFrameTime(0);

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = InTimeline->GetTimeSliderController();
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderController->GetTimeSliderArgs().MarkedFrames.Get();

	// Stop writing when the marks changed under the drag (see UpdateDrag)
	if (!AreCachedMarksCurrent(MarkedFrames))
	{
		InitialTimes.Empty();
		CurrentTimes.Empty();
		return;
	}

	for (const TPair<int32, FFrameNumber>& Pair : InitialTimes)
	{
		CurrentTimes.FindOrAdd(Pair.Key) = Pair.Value;
		TimeSliderController->MoveMarkToFrame(MarkedFrames, Pair.Key, Pair.Value);
	}
}

bool FToolableTimelineMarkDragOperation::SortMarkedFrames(const TSharedRef<FToolableTimeline>& InTimeline)
{
	if (const TSharedPtr<FSequencer> Sequencer = InTimeline->GetSequencer())
	{
		// Sort through the remap helper so the index-based mark selection follows the new order
		return Sequencer->SortMarkedFramesAndRemapSelection();
	}
	return false;
}

void FToolableTimelineMarkDragOperation::AddMarkToCache(const TArray<FMovieSceneMarkedFrame>& InMarkedFrames, const int32 InMarkIndex)
{
	const FFrameNumber StartFrame = InMarkedFrames[InMarkIndex].GetStartFrame();
	InitialTimes.Add(InMarkIndex, StartFrame);
	CurrentTimes.Add(InMarkIndex, StartFrame);
}

bool FToolableTimelineMarkDragOperation::AreCachedMarksCurrent(const TArray<FMovieSceneMarkedFrame>& InMarkedFrames) const
{
	for (const TPair<int32, FFrameNumber>& Pair : CurrentTimes)
	{
		if (!InMarkedFrames.IsValidIndex(Pair.Key)
			|| InMarkedFrames[Pair.Key].GetStartFrame() != Pair.Value)
		{
			return false;
		}
	}

	return true;
}

void FToolableTimelineMarkDragOperation::CacheMarks(const FMouseInputData& InMouseInput
	, const int32 InHitMarkIndex, const bool bInFallbackToHitMark)
{
	const TSharedPtr<FSequencer> Sequencer = InMouseInput.Timeline->GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	// Cache nothing when marks cannot be edited, so the drag does not spam the marks-locked error from
	// FSequencer::SetMarkedFrame on every mouse move. The full view pre-filters the same way.
	if (!FSequencerMarkedFrameHelper::CanEditMarkedFrames(*Sequencer, /*bInShowError=*/false))
	{
		return;
	}

	const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
	if (!ViewModel.IsValid())
	{
		return;
	}

	const TSharedPtr<FSequencerSelection> SequencerSelection = ViewModel->GetSelection();
	if (!SequencerSelection.IsValid())
	{
		return;
	}

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = InMouseInput.Timeline->GetTimeSliderController();
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderController->GetTimeSliderArgs().MarkedFrames.Get();
	const int32 MarkCount = MarkedFrames.Num();

	InitialTimes.Empty(MarkCount);
	CurrentTimes.Empty(MarkCount);

	bool bAddedAnySelected = false;

	for (const int32 MarkIndex : SequencerSelection->MarkedFrames.GetSelected())
	{
		if (MarkedFrames.IsValidIndex(MarkIndex))
		{
			AddMarkToCache(MarkedFrames, MarkIndex);

			bAddedAnySelected = true;
		}
	}

	if (bInFallbackToHitMark && !bAddedAnySelected && MarkedFrames.IsValidIndex(InHitMarkIndex))
	{
		AddMarkToCache(MarkedFrames, InHitMarkIndex);
	}
}

void FToolableTimelineMarkDragOperation::CacheMarks(const FMouseInputData& InMouseInput, const TSet<int32>& InMarkedFrames)
{
	// Cache nothing when marks cannot be edited, so a key drag carrying selected marks does not spam
	// the marks-locked error from FSequencer::SetMarkedFrame on every mouse move. The full view
	// pre-filters the same way.
	const TSharedPtr<FSequencer> Sequencer = InMouseInput.Timeline->GetSequencer();
	if (!Sequencer.IsValid() || !FSequencerMarkedFrameHelper::CanEditMarkedFrames(*Sequencer, /*bInShowError=*/false))
	{
		return;
	}

	const TSharedRef<FToolableTimeSliderController> TimeSliderController = InMouseInput.Timeline->GetTimeSliderController();
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = TimeSliderController->GetTimeSliderArgs().MarkedFrames.Get();

	InitialTimes.Empty(InMarkedFrames.Num());
	CurrentTimes.Empty(InMarkedFrames.Num());

	for (const int32 MarkIndex : InMarkedFrames)
	{
		if (MarkedFrames.IsValidIndex(MarkIndex))
		{
			AddMarkToCache(MarkedFrames, MarkIndex);
		}
	}
}

FFrameTime FToolableTimelineMarkDragOperation::Recompute(const FMouseInputData& InMouseInput
	, const FFrameRate& InTickResolution, const FFrameRate& InDisplayRate, const bool bInSnapEnabled)
{
	const FFrameTime TotalDeltaTickTime = GetAccumulatedDelta(InMouseInput, bInSnapEnabled);
	FFrameTime ComputedDraggedMarkDelta = TotalDeltaTickTime;

	for (TPair<int32, FFrameNumber>& Pair : CurrentTimes)
	{
		const int32 MarkIndex = Pair.Key;
		const FFrameNumber* const StartFramePtr = InitialTimes.Find(MarkIndex);
		if (!StartFramePtr)
		{
			continue;
		}

		FFrameTime NewTickTime = FFrameTime(*StartFramePtr) + TotalDeltaTickTime;
		NewTickTime = SnapTime(NewTickTime, InTickResolution, InDisplayRate, bInSnapEnabled);

		Pair.Value = NewTickTime.FrameNumber;
		if (MarkIndex == DraggedMarkIndex)
		{
			ComputedDraggedMarkDelta = Pair.Value - *StartFramePtr;
		}
	}

	return ComputedDraggedMarkDelta;
}

} // UE::Sequencer::ToolableTimeline
