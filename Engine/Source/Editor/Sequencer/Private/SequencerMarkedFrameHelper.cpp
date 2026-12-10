// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerMarkedFrameHelper.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "Evaluation/MovieSceneSequenceTransform.h"
#include "Evaluation/MovieSceneTimeArray.h"
#include "HAL/PlatformCrt.h"
#include "ISequencer.h"
#include "Math/Range.h"
#include "Math/UnrealMathSSE.h"
#include "Misc/AssertionMacros.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameTime.h"
#include "MovieScene.h"
#include "MovieSceneFrameMigration.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSequenceID.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "ScopedTransaction.h"
#include "Sequencer.h"
#include "SequencerSettings.h"
#include "SequencerUtilities.h"
#include "Templates/Tuple.h"
#include "Templates/UnrealTemplate.h"

#define LOCTEXT_NAMESPACE "SequencerMarkedFrameHelper"

namespace UE::SequencerPrivate
{

/** Requantizes a transformed mark range to whole frames. Orders the two times, floors the start, ceils
 * the end, and keeps the range at least one frame wide so a transform cannot collapse it. */
static void SetRangeFromTransformedTimes(FMovieSceneMarkedFrame& InOutMarkedFrame
	, const FFrameTime& InTimeA, const FFrameTime& InTimeB)
{
	const FFrameTime LowerTime = FMath::Min(InTimeA, InTimeB);
	const FFrameTime UpperTime = FMath::Max(InTimeA, InTimeB);

	const FFrameNumber StartFrame = LowerTime.FloorToFrame();
	const FFrameNumber EndFrame = FMath::Max(UpperTime.CeilToFrame(), StartFrame + 1);

	InOutMarkedFrame.SetRange(StartFrame, EndFrame);
}

/** The movie scene of the sequencer's focused sequence, or null if there is no focused sequence */
static UMovieScene* GetFocusedMovieScene(const ISequencer& InSequencer)
{
	const UMovieSceneSequence* const FocusedSequence = InSequencer.GetFocusedMovieSceneSequence();
	return FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
}

/** The shared sequencer-level read-only gate of the ISequencer permission overloads. The error is surfaced
 * here because a read-only sequencer subsumes a read-only movie scene, which would otherwise silently swallow it. */
static bool IsSequencerWritable(const ISequencer& InSequencer, const bool bInShowError)
{
	if (InSequencer.IsReadOnly())
	{
		if (bInShowError)
		{
			FSequencerUtilities::ShowReadOnlyError();
		}

		return false;
	}

	return true;
}

/** Recursively gathers marked frames from a sequence and its sub-sequences into root-time entries */
static void FindGlobalMarkedFrames(const ISequencer& InSequencer
	, const FMovieSceneSequenceHierarchy* const InSequenceHierarchy
	, FMovieSceneSequenceIDRef InFocusedSequenceID
	, FMovieSceneSequenceIDRef InSequenceID
	, const TRange<FFrameNumber>& InGatherRange
	, const FMovieSceneInverseSequenceTransform& InSequenceToRootTransform
	, const FMovieSceneTransformBreadcrumbs& InStartBreadcrumbs
	, const FMovieSceneTransformBreadcrumbs& InEndBreadcrumbs
	, const EMarkedFrameType InFilter
	, TMovieSceneTimeArray<FMovieSceneMarkedFrame>& OutTimestampedGlobalMarkedFrames)
{
	// Find the current sequence in the hierarchy.
	const FMovieSceneSubSequenceData* const SequenceSubData = InSequenceHierarchy ? InSequenceHierarchy->FindSubData(InSequenceID) : nullptr;
	const UMovieSceneSequence* const Sequence = SequenceSubData ? SequenceSubData->GetSequence() : InSequencer.GetRootMovieSceneSequence();
	const UMovieScene* const MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (UNLIKELY(!ensure(MovieScene)))
	{
		return;
	}

	// Get the marked frames of the current sequence if it's not the focused sequence.
	if (InSequenceID != InFocusedSequenceID && MovieScene->GetGloballyShowMarkedFrames())
	{
		const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
		for (const FMovieSceneMarkedFrame& MarkedFrame : MarkedFrames)
		{
			if (UE::Sequencer::FSequencerMarkedFrameHelper::DoesMarkedFrameMatchType(MarkedFrame, InFilter) && MarkedFrame.OverlapsRange(InGatherRange))
			{
				// Iterate all mappings in the root
				if (MarkedFrame.IsRange())
				{
					auto VisitMarkedFrameRange = [&OutTimestampedGlobalMarkedFrames, &MarkedFrame](const TRange<FFrameTime>& InRootRange)
					{
						if (!InRootRange.GetLowerBound().IsOpen() && !InRootRange.GetUpperBound().IsOpen())
						{
							const FFrameTime RootStartTime = InRootRange.GetLowerBoundValue();
							const FFrameTime RootEndTime = InRootRange.GetUpperBoundValue();

							const FFrameTime RootLowerTime = FMath::Min(RootStartTime, RootEndTime);

							FMovieSceneMarkedFrame RootMarkedFrame = MarkedFrame;
							SetRangeFromTransformedTimes(RootMarkedFrame, RootStartTime, RootEndTime);

							OutTimestampedGlobalMarkedFrames.Add(RootLowerTime, RootMarkedFrame);
						}
						return true;
					};

					InSequenceToRootTransform.TransformFiniteRangeWithinRange(
						TRange<FFrameTime>(FFrameTime(MarkedFrame.GetStartFrame()), FFrameTime(MarkedFrame.GetEndFrame())),
						VisitMarkedFrameRange,
						InStartBreadcrumbs,
						InEndBreadcrumbs
					);
				}
				else
				{
					auto VisitMarkedFrame = [&OutTimestampedGlobalMarkedFrames, &MarkedFrame](const FFrameTime InRootTime)
					{
						FMovieSceneMarkedFrame RootMarkedFrame = MarkedFrame;
						RootMarkedFrame.SetRangeStartAndEnd(InRootTime.FrameNumber);
						OutTimestampedGlobalMarkedFrames.Add(InRootTime, RootMarkedFrame);
						return true;
					};

					InSequenceToRootTransform.TransformTimeWithinRange(MarkedFrame.GetStartFrame(), VisitMarkedFrame, InStartBreadcrumbs, InEndBreadcrumbs);
				}
			}
		}
	}

	// Dive into the current sequence's sub-sequences.
	const FMovieSceneSequenceHierarchyNode* const SequenceNode = InSequenceHierarchy ? InSequenceHierarchy->FindNode(InSequenceID) : nullptr;
	if (ensure(SequenceNode))
	{
		for (const FMovieSceneSequenceID ChildID : SequenceNode->Children)
		{
			const FMovieSceneSubSequenceData* const ChildSubData = InSequenceHierarchy->FindSubData(ChildID);
			if (UNLIKELY(!ensure(ChildSubData)))
			{
				continue;
			}

			const UMovieSceneSequence* const ChildSequence = ChildSubData->GetSequence();
			const UMovieScene* const ChildMovieScene = ChildSequence ? ChildSequence->GetMovieScene() : nullptr;
			if (UNLIKELY(!ensure(ChildMovieScene)))
			{
				continue;
			}

			// Gather marked frames in this "window".
			FindGlobalMarkedFrames(
				InSequencer,
				InSequenceHierarchy,
				InFocusedSequenceID,
				ChildID,
				ChildSubData->PlayRange.Value,
				ChildSubData->RootToSequenceTransform.Inverse(),
				ChildSubData->StartTimeBreadcrumbs,
				ChildSubData->EndTimeBreadcrumbs,
				InFilter,
				OutTimestampedGlobalMarkedFrames
			);
		}
	}
}

} // namespace UE::SequencerPrivate

namespace UE::Sequencer
{

void FMarkedFrameDragState::Capture(const FFrameNumber InFrame, const int32 InMarkedFrameIndex)
{
	Frame = InFrame;
	MarkedFrameIndex = InMarkedFrameIndex;
}

bool FMarkedFrameDragState::IsUnchanged(const FFrameNumber InFrame, const int32 InMarkedFrameIndex) const
{
	return InFrame == Frame && InMarkedFrameIndex == MarkedFrameIndex;
}

bool FSequencerMarkedFrameHelper::CanEditMarkedFrames(const UMovieScene* const InMovieScene, const bool bInShowError)
{
	if (!CanAddDeleteMarkedFrames(InMovieScene, bInShowError))
	{
		return false;
	}

	if (InMovieScene->AreMarkedFramesLocked())
	{
		if (bInShowError)
		{
			FSequencerUtilities::ShowMarkedFramesLockedError();
		}
		return false;
	}

	return true;
}

bool FSequencerMarkedFrameHelper::CanEditMarkedFrames(const ISequencer& InSequencer, const bool bInShowError)
{
	return SequencerPrivate::IsSequencerWritable(InSequencer, bInShowError)
		&& CanEditMarkedFrames(SequencerPrivate::GetFocusedMovieScene(InSequencer), bInShowError);
}

bool FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(const UMovieScene* const InMovieScene, const bool bInShowError)
{
	if (!InMovieScene)
	{
		return false;
	}

	if (InMovieScene->IsReadOnly())
	{
		if (bInShowError)
		{
			FSequencerUtilities::ShowReadOnlyError();
		}
		return false;
	}

	return true;
}

bool FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(const ISequencer& InSequencer, const bool bInShowError)
{
	return SequencerPrivate::IsSequencerWritable(InSequencer, bInShowError)
		&& CanAddDeleteMarkedFrames(SequencerPrivate::GetFocusedMovieScene(InSequencer), bInShowError);
}

#if WITH_EDITORONLY_DATA

FLinearColor FSequencerMarkedFrameHelper::FindUnusedMarkedFrameColor(const UMovieScene& InMovieScene, const TConstArrayView<FLinearColor> InPresetColors)
{
	TArray<FLinearColor> UsedColors;
	for (const FMovieSceneMarkedFrame& MarkedFrame : InMovieScene.GetMarkedFrames())
	{
		if (MarkedFrame.bUseCustomColor)
		{
			UsedColors.Add(MarkedFrame.CustomColor);
		}
	}

	for (const FLinearColor& PresetColor : InPresetColors)
	{
		if (!UsedColors.Contains(PresetColor))
		{
			return PresetColor;
		}
	}

	// Every preset is taken, so generate distinct hues via the golden-ratio sequence until one is
	// unused. A collision requires an exact float match, so this finds a free color within a few
	// attempts. The loop is bounded for safety.
	constexpr float GoldenRatioConjugate = 0.6180339887f;

	const float Alpha = InPresetColors.IsEmpty() ? 0.4f : InPresetColors[0].A;

	float Hue = FMath::Frac(UsedColors.Num() * GoldenRatioConjugate);
	FLinearColor Candidate;

	for (int32 Attempt = 0; Attempt < 256; ++Attempt)
	{
		Candidate = FLinearColor(Hue * 360.f, 0.65f, 0.95f).HSVToLinearRGB().CopyWithNewOpacity(Alpha);
		if (!UsedColors.Contains(Candidate))
		{
			return Candidate;
		}
		Hue = FMath::Frac(Hue + GoldenRatioConjugate);
	}

	return Candidate;
}

#endif

FSequencerNearestMarkedFrame FSequencerMarkedFrameHelper::FindNearestMarkedFrame(const UMovieScene& InMovieScene
	, const TConstArrayView<FMovieSceneMarkedFrame>& InGlobalMarkedFrames, const FFrameNumber InCurrentTime, const bool bInForwards)
{
	FSequencerNearestMarkedFrame Result;

	auto ConsiderEdge = [&Result, InCurrentTime, bInForwards](const FFrameNumber InEdgeTime, const int32 InMarkedFrameIndex)
	{
		if ((bInForwards && InEdgeTime <= InCurrentTime) || (!bInForwards && InEdgeTime >= InCurrentTime))
		{
			return;
		}

		if (!Result.Time.IsSet()
			|| FMath::Abs(InEdgeTime - InCurrentTime) < FMath::Abs(Result.Time.GetValue() - InCurrentTime))
		{
			Result.Time = InEdgeTime;
			Result.MarkedFrameIndex = InMarkedFrameIndex;
		}
	};

	// Both edges of a mark range are stops, matching snapping and nearest-key behavior
	auto ConsiderMarkedFrame = [&ConsiderEdge](const FMovieSceneMarkedFrame& InMarkedFrame, const int32 InMarkedFrameIndex)
	{
		ConsiderEdge(InMarkedFrame.GetStartFrame(), InMarkedFrameIndex);
		if (InMarkedFrame.IsRange())
		{
			ConsiderEdge(InMarkedFrame.GetEndFrame(), InMarkedFrameIndex);
		}
	};

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InMovieScene.GetMarkedFrames();
	for (int32 MarkedFrameIndex = 0; MarkedFrameIndex < MarkedFrames.Num(); ++MarkedFrameIndex)
	{
		ConsiderMarkedFrame(MarkedFrames[MarkedFrameIndex], MarkedFrameIndex);
	}

	for (const FMovieSceneMarkedFrame& GlobalMarkedFrame : InGlobalMarkedFrames)
	{
		// Global marked frames are not addressable by a focused-sequence index
		ConsiderMarkedFrame(GlobalMarkedFrame, INDEX_NONE);
	}

	return Result;
}

void FSequencerMarkedFrameHelper::StepToMarkedFrame(FSequencer& InSequencer, const bool bInForwards)
{
	UMovieScene* const FocusedMovieScene = SequencerPrivate::GetFocusedMovieScene(InSequencer);
	if (!FocusedMovieScene)
	{
		return;
	}

	const FFrameTime CurrentFrameTime = InSequencer.GetLocalTime().Time;
	const FFrameNumber CurrentTime = bInForwards ? CurrentFrameTime.RoundToFrame() : CurrentFrameTime.FloorToFrame();
	const TArray<FMovieSceneMarkedFrame> GlobalMarkedFrames = InSequencer.GetGlobalMarkedFrames();
	const FSequencerNearestMarkedFrame NearestMarkedFrame = FindNearestMarkedFrame(*FocusedMovieScene, GlobalMarkedFrames, CurrentTime, bInForwards);
	if (!NearestMarkedFrame.Time.IsSet())
	{
		return;
	}

	InSequencer.SetLocalTimeDirectly(NearestMarkedFrame.Time.GetValue());

	// A global mark has no focused-sequence index to select. Still clear the previous mark selection
	// so a mark the playhead just stepped away from does not stay selected.
	FSequencerSelection& Selection = InSequencer.GetSelection();
	Selection.MarkedFrames.Empty();
	if (NearestMarkedFrame.MarkedFrameIndex == INDEX_NONE)
	{
		return;
	}

	Selection.MarkedFrames.Select(NearestMarkedFrame.MarkedFrameIndex);

	// Re-read the marks, since setting the local time above evaluates the sequence and can leave the
	// captured index stale
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = FocusedMovieScene->GetMarkedFrames();
	if (MarkedFrames.IsValidIndex(NearestMarkedFrame.MarkedFrameIndex))
	{
		SyncSelectionRangeToMarkRange(InSequencer, MarkedFrames[NearestMarkedFrame.MarkedFrameIndex]);
	}
}

int32 FSequencerMarkedFrameHelper::SortMarkedFramesAndRemapSelection(ISequencer& InSequencer, UMovieScene& InMovieScene, const int32 InMarkedFrameIndex)
{
	FMarkedFrameSelection* TimelineMarkSelection = nullptr;
	TArray<int32> Indices;

	// The mark selection indexes the focused scene's marks. Only remap it when that is the edited scene.
	const TSharedPtr<FSequencerSelection> SequencerSelection = GetSequencerSelection(InSequencer, InMovieScene);
	if (SequencerSelection.IsValid())
	{
		TimelineMarkSelection = &SequencerSelection->MarkedFrames;
		Indices = TimelineMarkSelection->GetSelected().Array();
	}

	const TArray<int32> PreSortIndices = Indices;
	const int32 EditedIndexPosition = InMarkedFrameIndex != INDEX_NONE ? Indices.Add(InMarkedFrameIndex) : INDEX_NONE;

	InMovieScene.SortMarkedFramesAndRemapIndices(Indices);

	if (TimelineMarkSelection)
	{
		bool bSelectionChanged = false;
		for (int32 Index = 0; Index < PreSortIndices.Num(); ++Index)
		{
			if (Indices[Index] != PreSortIndices[Index])
			{
				bSelectionChanged = true;
				break;
			}
		}

		if (bSelectionChanged)
		{
			// Undoing the edit that forced this remap also restores which marks were selected
			SequencerSelection->TransactMarkSelection(InSequencer, InMovieScene);

			TimelineMarkSelection->Empty();
			for (int32 Index = 0; Index < PreSortIndices.Num(); ++Index)
			{
				if (Indices[Index] != INDEX_NONE)
				{
					TimelineMarkSelection->Select(Indices[Index]);
				}
			}
		}
	}

	return EditedIndexPosition != INDEX_NONE ? Indices[EditedIndexPosition] : INDEX_NONE;
}

TSharedPtr<FSequencerSelection> FSequencerMarkedFrameHelper::GetViewModelSelection(ISequencer& InSequencer)
{
	const TSharedPtr<FSequencerEditorViewModel> ViewModel = InSequencer.GetViewModel();
	return ViewModel.IsValid() ? ViewModel->GetSelection() : nullptr;
}

TSharedPtr<FSequencerSelection> FSequencerMarkedFrameHelper::GetSequencerSelection(ISequencer& InSequencer, const UMovieScene& InMovieScene)
{
	// The mark selection indexes the focused scene's marks, so it only applies to that scene
	if (SequencerPrivate::GetFocusedMovieScene(InSequencer) != &InMovieScene)
	{
		return nullptr;
	}

	return GetViewModelSelection(InSequencer);
}

int32 FSequencerMarkedFrameHelper::AddMarkedFrame(ISequencer& InSequencer
	, UMovieScene& InMovieScene, const FMovieSceneMarkedFrame& InMarkedFrame, const FText& InTransactionText)
{
	const FScopedTransaction Transaction(InTransactionText);
	InMovieScene.Modify();

	const int32 NewMarkedFrameIndex = InMovieScene.AddMarkedFrame(InMarkedFrame);

	if (const TSharedPtr<FSequencerSelection> SequencerSelection = GetSequencerSelection(InSequencer, InMovieScene))
	{
		// Undoing the add also restores which marks were selected
		SequencerSelection->TransactMarkSelection(InSequencer, InMovieScene);

		FMarkedFrameSelection& MarkedFrameSelection = SequencerSelection->MarkedFrames;
		MarkedFrameSelection.Empty();
		if (NewMarkedFrameIndex != INDEX_NONE)
		{
			MarkedFrameSelection.Select(NewMarkedFrameIndex);
		}
	}

	InSequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	return NewMarkedFrameIndex;
}

bool FSequencerMarkedFrameHelper::SelectMarkedFrame(ISequencer& InSequencer, const int32 InMarkedFrameIndex)
{
	const UMovieScene* const FocusedMovieScene = SequencerPrivate::GetFocusedMovieScene(InSequencer);
	if (!FocusedMovieScene || !FocusedMovieScene->GetMarkedFrames().IsValidIndex(InMarkedFrameIndex))
	{
		return false;
	}

	const TSharedPtr<FSequencerSelection> SequencerSelection = GetViewModelSelection(InSequencer);
	if (!SequencerSelection)
	{
		return false;
	}

	FMarkedFrameSelection& MarkedFrameSelection = SequencerSelection->MarkedFrames;
	if (!MarkedFrameSelection.IsSelected(InMarkedFrameIndex))
	{
		MarkedFrameSelection.Empty();
		MarkedFrameSelection.Select(InMarkedFrameIndex);
	}

	return true;
}

void FSequencerMarkedFrameHelper::EmptyMarkedFrameSelection(ISequencer& InSequencer, const UMovieScene& InMovieScene)
{
	if (const TSharedPtr<FSequencerSelection> SequencerSelection = GetSequencerSelection(InSequencer, InMovieScene))
	{
		SequencerSelection->MarkedFrames.Empty();
	}
}

void FSequencerMarkedFrameHelper::DeleteMarkedFramesByIndices(ISequencer& InSequencer
	, UMovieScene& InMovieScene, TArray<int32> InIndices, const FText& InTransactionText)
{
	if (InIndices.IsEmpty())
	{
		return;
	}

	const FScopedTransaction Transaction(InTransactionText);
	InMovieScene.Modify();

	// Undoing the delete also restores which marks were selected
	if (const TSharedPtr<FSequencerSelection> SequencerSelection = GetSequencerSelection(InSequencer, InMovieScene))
	{
		SequencerSelection->TransactMarkSelection(InSequencer, InMovieScene);
	}

	// Remap through a sort first. DeleteMarkedFrame re-sorts, invalidating indices captured against an unsorted array.
	InMovieScene.SortMarkedFramesAndRemapIndices(InIndices);

	// Delete the highest index first so that removing one does not shift the indices still to be removed
	InIndices.Sort([](const int32 InA, const int32 InB)
		{
			return InA > InB;
		});

	// The selection can hold stale indices (it is not pruned when the array shrinks, e.g. on undo).
	// DeleteMarkedFrame would silently skip them, but skipping knowingly here keeps that explicit.
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InMovieScene.GetMarkedFrames();
	for (const int32 Index : InIndices)
	{
		if (MarkedFrames.IsValidIndex(Index))
		{
			InMovieScene.DeleteMarkedFrame(Index);
		}
	}

	EmptyMarkedFrameSelection(InSequencer, InMovieScene);
	InSequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
}

bool FSequencerMarkedFrameHelper::DoesMarkedFrameMatchType(const FMovieSceneMarkedFrame& InMarkedFrame, const EMarkedFrameType InMarkedFrameType)
{
	return InMarkedFrameType == EMarkedFrameType::All
		|| InMarkedFrame.IsRange() == (InMarkedFrameType == EMarkedFrameType::FrameRange);
}

TArray<int32> FSequencerMarkedFrameHelper::FindMarkedFrameIndicesAtStartFrame(const UMovieScene& InMovieScene
	, const FFrameNumber InFrameNumber, const EMarkedFrameType InMarkedFrameType)
{
	TArray<int32> MarkedFrameIndices;

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InMovieScene.GetMarkedFrames();
	for (int32 Index = 0; Index < MarkedFrames.Num(); ++Index)
	{
		const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[Index];
		if (MarkedFrame.GetStartFrame() == InFrameNumber
			&& DoesMarkedFrameMatchType(MarkedFrame, InMarkedFrameType))
		{
			MarkedFrameIndices.Add(Index);
		}
	}

	return MarkedFrameIndices;
}

static FText GetDeleteMarkedFramesTransactionText(const EMarkedFrameType InMarkedFrameType, const bool bInSelectedOnly)
{
	if (bInSelectedOnly)
	{
		return InMarkedFrameType == EMarkedFrameType::All
			? LOCTEXT("DeleteSelectedMarkedFramesTransaction", "Delete Selected Marks and Mark Ranges")
			: InMarkedFrameType == EMarkedFrameType::FrameRange
				? LOCTEXT("DeleteSelectedMarkRangesTransaction", "Delete Selected Mark Ranges")
				: LOCTEXT("DeleteSelectedMarksTransaction", "Delete Selected Marks");
	}

	return InMarkedFrameType == EMarkedFrameType::All
		? LOCTEXT("DeleteAllMarkedFramesTransaction", "Delete All Marks and Mark Ranges")
		: InMarkedFrameType == EMarkedFrameType::FrameRange
			? LOCTEXT("DeleteAllMarkRangesTransaction", "Delete All Mark Ranges")
			: LOCTEXT("DeleteAllMarksTransaction", "Delete All Marks");
}

void FSequencerMarkedFrameHelper::DeleteMarkedFramesByType(ISequencer& InSequencer
	, UMovieScene& InMovieScene, const EMarkedFrameType InMarkedFrameType, const bool bInSelectedOnly)
{
	if (!CanAddDeleteMarkedFrames(&InMovieScene))
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InMovieScene.GetMarkedFrames();

	TArray<int32> Indices;
	if (bInSelectedOnly)
	{
		const TSharedPtr<FSequencerSelection> SequencerSelection = GetSequencerSelection(InSequencer, InMovieScene);
		if (!SequencerSelection.IsValid())
		{
			return;
		}

		bool bAnySelectedValid = false;
		for (const int32 MarkedFrameIndex : SequencerSelection->MarkedFrames.GetSelected())
		{
			if (!MarkedFrames.IsValidIndex(MarkedFrameIndex))
			{
				continue;
			}

			bAnySelectedValid = true;
			if (DoesMarkedFrameMatchType(MarkedFrames[MarkedFrameIndex], InMarkedFrameType))
			{
				Indices.Add(MarkedFrameIndex);
			}
		}

		// The selection can hold stale indices (it is not pruned when the array shrinks, e.g. on undo).
		// When nothing selected is valid anymore there is nothing to delete, but the dead selection
		// still needs clearing.
		if (!bAnySelectedValid)
		{
			SequencerSelection->MarkedFrames.Empty();
			return;
		}
	}
	else
	{
		for (int32 MarkedFrameIndex = 0; MarkedFrameIndex < MarkedFrames.Num(); ++MarkedFrameIndex)
		{
			if (DoesMarkedFrameMatchType(MarkedFrames[MarkedFrameIndex], InMarkedFrameType))
			{
				Indices.Add(MarkedFrameIndex);
			}
		}
	}

	DeleteMarkedFramesByIndices(InSequencer, InMovieScene, MoveTemp(Indices), GetDeleteMarkedFramesTransactionText(InMarkedFrameType, bInSelectedOnly));
}

FFrameNumber FSequencerMarkedFrameHelper::GetMinMarkRangeLength(const UMovieScene& InMovieScene)
{
	return GetMinMarkRangeLength(InMovieScene.GetDisplayRate(), InMovieScene.GetTickResolution());
}

FFrameNumber FSequencerMarkedFrameHelper::GetMinMarkRangeLength(const FFrameRate& InDisplayRate, const FFrameRate& InTickResolution)
{
	return FMath::Max(FFrameRate::TransformTime(FFrameTime(1), InDisplayRate, InTickResolution).CeilToFrame(), FFrameNumber(1));
}

double FSequencerMarkedFrameHelper::GetDisplayRateDeltaFrameCount(const ISequencer& InSequencer)
{
	return InSequencer.GetFocusedTickResolution().AsDecimal() * InSequencer.GetFocusedDisplayRate().AsInterval();
}

FFrameNumber FSequencerMarkedFrameHelper::GetOneDisplayFrameInTicks(const ISequencer& InSequencer)
{
	const int64 RoundedDisplayRateDeltaFrameCount = FMath::RoundToInt(GetDisplayRateDeltaFrameCount(InSequencer));
	return FFrameNumber(FMath::Max(1, static_cast<int32>(RoundedDisplayRateDeltaFrameCount)));
}

void FSequencerMarkedFrameHelper::VisitSelectedMarkedFrameBounds(const FSequencerSelection& InSelection
	, const UMovieScene& InMovieScene, const FFrameNumber InOneDisplayFrame
	, const TFunctionRef<void(FFrameNumber, FFrameNumber)>& InVisit)
{
	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = InMovieScene.GetMarkedFrames();
	for (const int32 MarkIndex : InSelection.MarkedFrames)
	{
		if (!MarkedFrames.IsValidIndex(MarkIndex))
		{
			continue;
		}

		const FMovieSceneMarkedFrame& MarkedFrame = MarkedFrames[MarkIndex];
		const FFrameNumber StartFrame = MarkedFrame.GetStartFrame();
		const FFrameNumber EndFrame = MarkedFrame.GetEndFrame();
		const FFrameNumber EffectiveEndFrame = (EndFrame > StartFrame) ? EndFrame : (StartFrame + InOneDisplayFrame);
		InVisit(StartFrame, EffectiveEndFrame);
	}
}

void FSequencerMarkedFrameHelper::ToggleMarkedFramesLocked(ISequencer& InSequencer)
{
	UMovieScene* const FocusedMovieScene = SequencerPrivate::GetFocusedMovieScene(InSequencer);
	if (!FocusedMovieScene)
	{
		return;
	}

	if (FocusedMovieScene->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ToggleMarkedFramesLocked", "Toggle marks and mark ranges lock"));

	FocusedMovieScene->Modify();
	FocusedMovieScene->SetMarkedFramesLocked(!FocusedMovieScene->AreMarkedFramesLocked());
}

void FSequencerMarkedFrameHelper::SetViewRangeFromMarkRange(ISequencer& InSequencer, const FMovieSceneMarkedFrame& InMarkRange)
{
	if (!InMarkRange.IsRange())
	{
		return;
	}

	const FFrameRate TickResolution = InSequencer.GetFocusedTickResolution();
	const double RangeStart = InMarkRange.GetStartFrame() / TickResolution;
	const double RangeEnd = InMarkRange.GetEndFrame() / TickResolution;
	InSequencer.SetViewRange(TRange<double>(RangeStart, RangeEnd), EViewRangeInterpolation::Animated);
}

void FSequencerMarkedFrameHelper::SetSelectionRangeFromMarkRange(FSequencer& InSequencer, const FMovieSceneMarkedFrame& InMarkRange)
{
	if (!InMarkRange.IsRange())
	{
		return;
	}

	InSequencer.SetSelectionRange(TRange<FFrameNumber>(InMarkRange.GetStartFrame(), InMarkRange.GetEndFrame()));
}

void FSequencerMarkedFrameHelper::SyncSelectionRangeToMarkRange(FSequencer& InSequencer, const FMovieSceneMarkedFrame& InMarkRange)
{
	const USequencerSettings* const Settings = InSequencer.GetSequencerSettings();
	if (!Settings
		|| !Settings->GetSyncSelectionRangeToMarkRange()
		|| InSequencer.IsReadOnly()
		|| !InMarkRange.IsRange())
	{
		return;
	}

	// Skip the no-op so a repeated click or a step onto the same range does not deposit an undo transaction
	const TRange<FFrameNumber> MarkRange(InMarkRange.GetStartFrame(), InMarkRange.GetEndFrame());
	if (InSequencer.GetSelectionRange() == MarkRange)
	{
		return;
	}

	SetSelectionRangeFromMarkRange(InSequencer, InMarkRange);
}

void FSequencerMarkedFrameHelper::SelectAllKeysInMarkRange(FSequencer& InSequencer, const FMovieSceneMarkedFrame& InMarkRange)
{
	if (!InMarkRange.IsRange())
	{
		return;
	}

	const TRange<FFrameNumber> MarkRange(InMarkRange.GetStartFrame(), InMarkRange.GetEndFrame());
	InSequencer.SelectInSelectionRange(MarkRange, /*bInSelectKeys=*/true, /*bInSelectSections=*/false, /*bInSelectMarkers=*/false);
}

void FSequencerMarkedFrameHelper::FindGlobalMarkedFrames(ISequencer& Sequencer
	, TArray<FMovieSceneMarkedFrame>& OutGlobalMarkedFrames
	, const EMarkedFrameType InFilter)
{
	// Gather globally visible marked frames across the entire hierarchy. The focused sequence is excluded because its marks are already local.
	UMovieSceneSequence* FocusedMovieSequence = Sequencer.GetFocusedMovieSceneSequence();
	const FMovieSceneSequenceID FocusedMovieSequenceID = Sequencer.GetFocusedTemplateID();

	UMovieSceneSequence* RootMovieSequence = Sequencer.GetRootMovieSceneSequence();

	if (!FocusedMovieSequence || !RootMovieSequence)
	{
		return;
	}

	// Get the sequence hierarchy so that we can iterate it.
	const FMovieSceneRootEvaluationTemplateInstance& EvalTemplate = Sequencer.GetEvaluationTemplate();
	const FMovieSceneSequenceHierarchy* SequenceHierarchy = EvalTemplate.GetHierarchy();
	if (!SequenceHierarchy)
	{
		return;
	}
	
	// All the marked frames will be added using their root time, but we want to actually display them in the time space of whatever
	// is the currently focused sequence. We therefore add the inverse time transform of the focused sequence at the top of the
	// transform stack if the focused sequence isn't the root sequence (which has no time transform).

	TMovieSceneTimeArray<FMovieSceneMarkedFrame> TimestampedGlobalMarkedFrames;

	// Grab the marked frames from the root sequence, and recursively across the whole hierarchy.
	SequencerPrivate::FindGlobalMarkedFrames(
		Sequencer,
		SequenceHierarchy,
		FocusedMovieSequenceID,
		MovieSceneSequenceID::Root,
		TRange<FFrameNumber>::All(),
		FMovieSceneInverseSequenceTransform(),
		FMovieSceneTransformBreadcrumbs(),
		FMovieSceneTransformBreadcrumbs(),
		InFilter,
		TimestampedGlobalMarkedFrames
	);

	FMovieSceneSequenceTransform RootToFocusedTransform;
	if (const FMovieSceneSubSequenceData* SubData = SequenceHierarchy->FindSubData(FocusedMovieSequenceID))
	{
		RootToFocusedTransform = SubData->RootToSequenceTransform;
	}

	// Export the modified timestamped entries.
	for (const TMovieSceneTimeArrayEntry<FMovieSceneMarkedFrame>& Entry : TimestampedGlobalMarkedFrames.GetEntries())
	{
		FMovieSceneMarkedFrame MarkedFrame = Entry.Datum;

		if (MarkedFrame.IsRange())
		{
			const FFrameTime FocusedStartTime = RootToFocusedTransform.TransformTime(MarkedFrame.GetStartFrame());
			const FFrameTime FocusedEndTime = RootToFocusedTransform.TransformTime(MarkedFrame.GetEndFrame());

			UE::SequencerPrivate::SetRangeFromTransformedTimes(MarkedFrame, FocusedStartTime, FocusedEndTime);
		}
		else
		{
			const FFrameNumber FocusedFrame = RootToFocusedTransform.TransformTime(Entry.RootTime).FrameNumber;

			MarkedFrame.SetRangeStartAndEnd(FocusedFrame);
		}

		OutGlobalMarkedFrames.Add(MarkedFrame);
	}
}

void FSequencerMarkedFrameHelper::ClearGlobalMarkedFrames(ISequencer& Sequencer)
{
	const FMovieSceneRootEvaluationTemplateInstance& EvalTemplate = Sequencer.GetEvaluationTemplate();

	ClearGlobalMarkedFrames(EvalTemplate.GetRootSequence());

	if (const FMovieSceneSequenceHierarchy* const SequenceHierarchy = EvalTemplate.GetHierarchy())
	{
		for (const TTuple<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : SequenceHierarchy->AllSubSequenceData())
		{
			ClearGlobalMarkedFrames(Pair.Value.GetSequence());
		}
	}
}

void FSequencerMarkedFrameHelper::ClearGlobalMarkedFrames(UMovieSceneSequence* const InSequence)
{
	if (UMovieScene* const MovieScene = InSequence ? InSequence->GetMovieScene() : nullptr)
	{
		MovieScene->SetGloballyShowMarkedFrames(false);
	}
}

} // namespace UE::Sequencer

#undef LOCTEXT_NAMESPACE
