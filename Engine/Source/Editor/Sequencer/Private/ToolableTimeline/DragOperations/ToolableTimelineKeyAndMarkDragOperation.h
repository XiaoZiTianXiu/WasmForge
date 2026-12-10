// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/KeyHelperUtils.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Sequencer.h"
#include "SequencerSelectedKey.h"
#include "ToolableTimeline/DragOperations/KeyDragOperation.h"
#include "ToolableTimeline/DragOperations/ToolableTimelineMarkDragOperation.h"
#include "ToolableTimeline/MouseInputData.h"
#include "ToolableTimeline/ToolableTimeline.h"

namespace UE::Sequencer::ToolableTimeline
{

template <typename TKeyCacheType>
class FToolableTimelineKeyAndMarkDragOperation
{
public:
	FToolableTimelineKeyAndMarkDragOperation(const FMouseInputData& InMouseInput
		, const TSet<FSequencerSelectedKey>& InKeys, const TSet<int32>& InMarkedFrames, const TRange<double>& InViewRange)
	{
		DragSource = EDragSource::Key;
		WeakTimeline = InMouseInput.Timeline;

		KeyDragOperation.Emplace(InMouseInput, InKeys, InViewRange);
		MarkDragOperation.Emplace(InMouseInput, InViewRange, InMarkedFrames);
	}

	FToolableTimelineKeyAndMarkDragOperation(const FMouseInputData& InMouseInput
		, const TRange<double>& InViewRange, const int32 InHitMarkIndex, const bool bInIncludeSelectedKeys)
	{
		DragSource = EDragSource::Mark;
		WeakTimeline = InMouseInput.Timeline;

		// A plain grab of an unselected mark moves only marks, so the selected keys are left out rather
		// than the caller having to clear the user's key selection to keep them still
		TSet<FSequencerSelectedKey> SelectedKeys;
		if (bInIncludeSelectedKeys)
		{
			SelectedKeys = GetSelectedKeys(InMouseInput);
		}

		InitMarkDrag(InMouseInput, InViewRange, InHitMarkIndex, MoveTemp(SelectedKeys));
	}

	/** Mark drag whose moving set is supplied rather than read from the selection, so a range body drag
	 * can carry the range's contents while the user's own selection stays put */
	FToolableTimelineKeyAndMarkDragOperation(const FMouseInputData& InMouseInput
		, const TRange<double>& InViewRange, const int32 InHitMarkIndex
		, TSet<FSequencerSelectedKey> InKeys, const TSet<UMovieSceneSection*>& InSections)
	{
		DragSource = EDragSource::Mark;
		WeakTimeline = InMouseInput.Timeline;

		for (UMovieSceneSection* const Section : InSections)
		{
			CachedSections.Add(Section);
		}

		InitMarkDrag(InMouseInput, InViewRange, InHitMarkIndex, MoveTemp(InKeys));
	}

	void UpdateDrag(const FMouseInputData& InMouseInput)
	{
		if (DragSource == EDragSource::Mark && MarkDragOperation.IsSet())
		{
			MarkDragOperation->UpdateDrag(InMouseInput);
		}
		else if (DragSource == EDragSource::Key && KeyDragOperation.IsSet())
		{
			KeyDragOperation->UpdateDrag(InMouseInput);
		}
	}

	void UpdateMarkDragAndKeys(const FMouseInputData& InMouseInput)
	{
		if (!MarkDragOperation.IsSet())
		{
			return;
		}

		MarkDragOperation->UpdateDrag(InMouseInput);

		const FFrameTime TotalKeyDelta = MarkDragOperation->GetTotalDraggedMarkDelta();

		// Skip the key-cache rebuild/apply when the delta is unchanged since we last applied it, mirroring the
		// LastAppliedSectionDelta guard in ApplySectionDelta. Unset counts as zero so a drag that has not
		// produced a delta yet skips the pointless zero-delta apply.
		if (KeyDragOperation.IsSet()
			&& LastAppliedKeyDelta.Get(FFrameTime(0)) != TotalKeyDelta)
		{
			LastAppliedKeyDelta = TotalKeyDelta;

			FMultiChannelKeyCache<TKeyCacheType>& ChannelCache = KeyDragOperation->GetChannelCache();

			ReattachReplacedChannels(InMouseInput.Timeline, ChannelCache);

			// The mark drag already snapped TotalKeyDelta, so keys ride it uniformly and keep their
			// sub-frame offsets, matching the full view's whole-frame key transform
			ChannelCache.RecomputeForDrag(InMouseInput.Timeline, TotalKeyDelta, /*bInSnapKeys=*/false);
			ChannelCache.ApplyKeyTimes(InMouseInput.Timeline, /*bInNotifyMovieSceneDataChanged=*/false);
		}

		ApplySectionDelta(InMouseInput.Timeline, TotalKeyDelta, EPropertyChangeType::Interactive);
	}

	void UpdateMarkedFramesFromKeyDrag(const TSharedRef<FToolableTimeline>& InTimeline, const FFrameTime& InTotalDeltaTime)
	{
		if (MarkDragOperation.IsSet())
		{
			MarkDragOperation->ApplyDelta(InTimeline, InTotalDeltaTime);
		}
	}

	void RestoreInitialKeyAndMarkTimes(const TSharedRef<FToolableTimeline>& InTimeline)
	{
		if (KeyDragOperation.IsSet())
		{
			KeyDragOperation->RestoreInitialKeyTimes(InTimeline);
		}

		if (MarkDragOperation.IsSet())
		{
			// Restore the exact initial times. ApplyDelta would run them through SnapTime, mutating
			// off-grid marks on a cancelled drag.
			MarkDragOperation->RestoreInitialMarkTimes(InTimeline);
		}
		ApplySectionDelta(InTimeline, FFrameTime(0), EPropertyChangeType::Interactive);

		// Keys are back at their initial times, so forget the last applied delta. The next drag update
		// re-applies whenever its delta differs from zero (an unset delta counts as zero).
		LastAppliedKeyDelta.Reset();

		// Sections are back at their initial state, so clear their delta too. Leaving it set would make
		// FinalizeSectionDrag run its end-of-drag pass and mutate tracks for a cancelled drag.
		LastAppliedSectionDelta.Reset();
	}

	/** Returns true when the sort reordered marks, so the caller can rebuild after its transaction closes */
	bool SortMarkedFrames(const TSharedRef<FToolableTimeline>& InTimeline)
	{
		if (!MarkDragOperation.IsSet())
		{
			return false;
		}

		const bool bMarksReordered = MarkDragOperation->SortMarkedFrames(InTimeline);
		FinalizeSectionDrag(InTimeline);
		return bMarksReordered;
	}

	void FinalizeDrag(const TSharedRef<FToolableTimeline>& InTimeline)
	{
		// Marked frames are deliberately NOT sorted here, unlike SortMarkedFrames above. Callers whose
		// drag ends through OnMarkEndDrag get their sort from FSequencer::OnMarkEndDrag, which sorts via
		// SortMarkedFramesAndRemapSelection and remaps the mark selection to the new order. Sorting
		// first would make that remap an identity map and strand the selection on stale indices.
		FinalizeSectionDrag(InTimeline);
	}

	void ResetDrag()
	{
		if (KeyDragOperation.IsSet())
		{
			KeyDragOperation->ResetDrag();
		}
		if (MarkDragOperation.IsSet())
		{
			MarkDragOperation->ResetDrag();
		}

		// Finalize rather than discard the section drag state. The finalize early-outs when there is
		// nothing to apply, and a drag that still has moved sections gets its final ValueSet
		// OnSectionMoved and FixRowIndices pass instead of silently dropping it.
		if (const TSharedPtr<FToolableTimeline> Timeline = WeakTimeline.Pin())
		{
			FinalizeSectionDrag(Timeline.ToSharedRef());
		}
		else
		{
			ResetSectionDragState();
		}
	}

	bool HasDragOp() const
	{
		const FToolableTimelineDragOperation* const DragOperation = GetDragOperation();
		return DragOperation ? DragOperation->HasDragOp() : false;
	}

	bool IsDragging() const
	{
		const FToolableTimelineDragOperation* const DragOperation = GetDragOperation();
		return DragOperation ? DragOperation->IsDragging() : false;
	}

	bool HasCachedKeys() const
	{
		return KeyDragOperation.IsSet() && KeyDragOperation->HasCachedKeys();
	}

	FVector2d GetAccumulatedLocalDelta() const
	{
		const FToolableTimelineDragOperation* const DragOperation = GetDragOperation();
		return DragOperation ? DragOperation->GetAccumulatedLocalDelta() : FVector2d::ZeroVector;
	}

	FFrameTime DragPixelsToTickFrameTime(const FMouseInputData& InMouseInput) const
	{
		const FToolableTimelineDragOperation* const DragOperation = GetDragOperation();
		return DragOperation ? DragOperation->DragPixelsToTickFrameTime(InMouseInput) : FFrameTime(0);
	}

	TRange<FFrameTime> GetInitialDisplayFrameTickRange() const
	{
		const FToolableTimelineDragOperation* const DragOperation = GetDragOperation();
		return DragOperation ? DragOperation->GetInitialDisplayFrameTickRange() : TRange<FFrameTime>();
	}

	FFrameTime ComputeDraggedTickTime(const FFrameRate& InTickResolution
		, const FFrameRate& InDisplayRate, const bool bInSnapToDisplayFrame) const
	{
		const FToolableTimelineDragOperation* const DragOperation = GetDragOperation();
		return DragOperation
			? DragOperation->ComputeDraggedTickTime(InTickResolution, InDisplayRate, bInSnapToDisplayFrame)
			: FFrameTime(0);
	}

	FMultiChannelKeyCache<TKeyCacheType>& GetChannelCache()
	{
		check(KeyDragOperation.IsSet());
		return KeyDragOperation->GetChannelCache();
	}

private:
	enum class EDragSource : uint8
	{
		Key,
		Mark
	};

	/** Shared tail of the two mark drag constructors. Takes the moving keys by value so the section filter
	 * below can prune them in place. */
	void InitMarkDrag(const FMouseInputData& InMouseInput, const TRange<double>& InViewRange
		, const int32 InHitMarkIndex, TSet<FSequencerSelectedKey> InKeys)
	{
		// A moving section already carries its keys, so drop those keys from the key drag
		// or they would move twice per drag update. Keys in locked or read-only sections are
		// dropped too, matching the full view, so the drag cannot move keys whose section cannot move.
		for (TSet<FSequencerSelectedKey>::TIterator It = InKeys.CreateIterator(); It; ++It)
		{
			UMovieSceneSection* const Section = It->Section;
			// IsReadOnly also reports locked sections
			if (Section && (Section->IsReadOnly() || CachedSections.Contains(Section)))
			{
				It.RemoveCurrent();
			}
		}

		if (!InKeys.IsEmpty())
		{
			KeyDragOperation.Emplace(InMouseInput, InKeys, InViewRange);
		}

		MarkDragOperation.Emplace(InMouseInput, InViewRange, InHitMarkIndex);
	}

	/** The drag's own section moves can rebuild the row layout and replace a channel model, which would
	 * drop its keys from the move. Point each dead cache at the model the tree now holds for its channel. */
	static void ReattachReplacedChannels(const TSharedRef<FToolableTimeline>& InTimeline, FMultiChannelKeyCache<TKeyCacheType>& OutChannelCache)
	{
		const TSharedPtr<FSequencer> Sequencer = InTimeline->GetSequencer();
		if (!Sequencer.IsValid())
		{
			return;
		}

		const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
		if (!ViewModel.IsValid())
		{
			return;
		}

		const TSharedRef<FSequencerNodeTree> NodeTree = Sequencer->GetNodeTree();
		const FViewModelPtr RootModel = ViewModel->GetRootModel();
		for (FChannelKeyRangeCache<TKeyCacheType>& Cache : OutChannelCache.ChannelCache)
		{
			// A replaced model can stay alive through widget references, so being alive is not enough.
			// It has to still sit under the root to keep driving the cache.
			const TViewModelPtr<FChannelModel> Channel = Cache.WeakChannelModel.Pin();
			if (!Channel.IsValid() || Channel.AsModel()->GetRoot() != RootModel)
			{
				Cache.WeakChannelModel = KeyHelperUtils::FindChannelModel(*NodeTree, Cache.ChannelIdentity);
			}
		}
	}

	static TSet<FSequencerSelectedKey> GetSelectedKeys(const FMouseInputData& InMouseInput)
	{
		TSet<FSequencerSelectedKey> SelectedKeys = InMouseInput.Timeline->GetKeySelection().GetSelectedKeys();

		if (const TSharedPtr<FSequencer> Sequencer = InMouseInput.Timeline->GetSequencer())
		{
			FSequencerSelectedKey::AppendKeySelection(SelectedKeys, Sequencer->GetSelection().KeySelection);
		}

		return SelectedKeys;
	}

	// Routes every cached section through its outer track. InMutateSection runs per section before its
	// track is notified. The final pass also transacts the tracks and repairs row indices.
	void NotifySectionsMoved(const EPropertyChangeType::Type InChangeType, const bool bInFinal
		, const TFunction<void(UMovieSceneSection&)>& InMutateSection = nullptr)
	{
		TSet<UMovieSceneTrack*> ChangedTracks;
		for (const TWeakObjectPtr<UMovieSceneSection>& WeakSection : CachedSections)
		{
			UMovieSceneSection* const Section = WeakSection.Get();
			if (!Section)
			{
				continue;
			}

			if (InMutateSection)
			{
				InMutateSection(*Section);
			}

			if (UMovieSceneTrack* const Track = Section->GetTypedOuter<UMovieSceneTrack>())
			{
				if (bInFinal)
				{
					Track->Modify();
				}
				Track->OnSectionMoved(*Section, InChangeType);
				ChangedTracks.Add(Track);
			}
		}

		for (UMovieSceneTrack* const Track : ChangedTracks)
		{
			if (bInFinal)
			{
				Track->FixRowIndices();
			}
			Track->UpdateEasing();
		}
	}

	void ApplySectionDelta(const TSharedRef<FToolableTimeline>& InTimeline
		, const FFrameTime& InTotalDeltaTime
		, const EPropertyChangeType::Type InChangeType)
	{
		if (CachedSections.IsEmpty())
		{
			return;
		}

		const FFrameNumber SectionDelta = InTotalDeltaTime.RoundToFrame();
		// MoveSection applies incremental deltas, so move by the difference from the last applied total
		const FFrameNumber IncrementalDelta = SectionDelta - LastAppliedSectionDelta.Get(FFrameNumber(0));
		if (IncrementalDelta == 0)
		{
			return;
		}

		// The first actual movement snapshots the sections. Deferred out of the constructor so a press
		// that never moves records nothing and its transaction is discarded as empty.
		if (!LastAppliedSectionDelta.IsSet())
		{
			for (const TWeakObjectPtr<UMovieSceneSection>& WeakSection : CachedSections)
			{
				if (UMovieSceneSection* const Section = WeakSection.Get())
				{
					Section->SetFlags(RF_Transactional);
					Section->Modify();

					if (UMovieSceneTrack* const Track = Section->GetTypedOuter<UMovieSceneTrack>())
					{
						Track->Modify();
					}
				}
			}
		}

		LastAppliedSectionDelta = SectionDelta;

		NotifySectionsMoved(InChangeType, /*bInFinal=*/false, [IncrementalDelta](UMovieSceneSection& InSection)
			{
				// MoveSection, unlike SetRange, carries the section's keys with it. Grouped sections pulled
				// into the drag can have keys that are not part of the key drag selection.
				InSection.MoveSection(IncrementalDelta);
			});

		if (const TSharedPtr<FSequencer> Sequencer = InTimeline->GetSequencer())
		{
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}
	}

	void ResetSectionDragState()
	{
		CachedSections.Empty();
		LastAppliedSectionDelta.Reset();
		LastAppliedKeyDelta.Reset();
	}

	void FinalizeSectionDrag(const TSharedRef<FToolableTimeline>& InTimeline)
	{
		if (CachedSections.IsEmpty() || !LastAppliedSectionDelta.IsSet())
		{
			ResetSectionDragState();
			return;
		}

		NotifySectionsMoved(EPropertyChangeType::ValueSet, /*bInFinal=*/true);

		ResetSectionDragState();
	}

	const FToolableTimelineDragOperation* GetDragOperation() const
	{
		if (DragSource == EDragSource::Mark && MarkDragOperation.IsSet())
		{
			return &MarkDragOperation.GetValue();
		}
		if (DragSource == EDragSource::Key && KeyDragOperation.IsSet())
		{
			return &KeyDragOperation.GetValue();
		}
		return nullptr;
	}

	EDragSource DragSource = EDragSource::Key;

	TOptional<FKeyDragOperation<TKeyCacheType>> KeyDragOperation;
	TOptional<FToolableTimelineMarkDragOperation> MarkDragOperation;

	TSet<TWeakObjectPtr<UMovieSceneSection>> CachedSections;

	/** The timeline this drag operates on, cached at construction so ResetDrag can finalize the section drag */
	TWeakPtr<FToolableTimeline> WeakTimeline;
	TOptional<FFrameNumber> LastAppliedSectionDelta;
	TOptional<FFrameTime> LastAppliedKeyDelta;
};

} // namespace UE::Sequencer::ToolableTimeline
