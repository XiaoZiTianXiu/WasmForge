// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Misc/FrameNumber.h"
#include "Misc/Optional.h"
#include "SequencerWidgetsDelegates.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

#define UE_API SEQUENCER_API

class FSequencer;
class FText;
class ISequencer;
class UMovieScene;
class UMovieSceneSequence;
struct FFrameRate;
struct FMovieSceneMarkedFrame;

namespace UE::Sequencer
{

class FSequencerSelection;

struct FSequencerNearestMarkedFrame
{
	TOptional<FFrameNumber> Time;
	int32 MarkedFrameIndex = INDEX_NONE;
};

/** A marked frame's drag-relevant state, its frame value and its sorted index. Captured when a slider
 * drag begins, so a drag that ends with both unchanged can be cancelled instead of depositing a no-op
 * transaction. The index matters because same-start-frame marks can swap order on a drag that returns
 * to its start value, and cancelling a transaction restores nothing. */
struct FMarkedFrameDragState
{
	/** Record the drag start frame and sorted index to compare against at drag end */
	UE_API void Capture(const FFrameNumber InFrame, const int32 InMarkedFrameIndex);

	/** @return True when the frame and sorted index both match the captured drag start state */
	UE_API bool IsUnchanged(const FFrameNumber InFrame, const int32 InMarkedFrameIndex) const;

	FFrameNumber Frame = 0;
	int32 MarkedFrameIndex = INDEX_NONE;
};

/**
 * Helper class to manage marked frames across a sequence hierarchy.
 */
class FSequencerMarkedFrameHelper
{
public:
	/**
	 * Determines if marked frames in the given movie scene can be edited. False when the movie scene
	 * is read-only or its marked frames are locked.
	 *
	 * @param InMovieScene A pointer to the UMovieScene being checked. If null, editing is not allowed.
	 * @param bInShowError Specifies whether to show an error message if editing is not allowed. A null
	 *        movie scene returns false with no error shown.
	 * @return True if the marked frames can be edited
	 */
	static UE_API bool CanEditMarkedFrames(const UMovieScene* const InMovieScene, const bool bInShowError = true);

	/** As above, resolving the marked frames of the sequencer's focused sequence. Also false for a
	 * read-only sequencer, with bInShowError surfacing that error. */
	static bool CanEditMarkedFrames(const ISequencer& InSequencer, const bool bInShowError = true);

	/**
	 * Determines if marked frames can be added to or deleted from the given movie scene. Unlike
	 * CanEditMarkedFrames this ignores the marked frames lock, which only prevents moving and editing
	 * existing marks and mark ranges.
	 *
	 * @param InMovieScene A pointer to the UMovieScene being checked. If null, adding and deleting is not allowed.
	 * @param bInShowError Specifies whether to show an error message if adding and deleting is not
	 *        allowed. A null movie scene returns false with no error shown.
	 * @return True if marked frames can be added and deleted
	 */
	static UE_API bool CanAddDeleteMarkedFrames(const UMovieScene* const InMovieScene, const bool bInShowError = true);

	/** As above, resolving the marked frames of the sequencer's focused sequence. Also false for a
	 * read-only sequencer, with bInShowError surfacing that error. */
	static bool CanAddDeleteMarkedFrames(const ISequencer& InSequencer, const bool bInShowError = true);

#if WITH_EDITORONLY_DATA
	/**
	 * Pick a default custom color for a marked frame. The result is the first preset color not already
	 * used by another mark's custom color, or a golden-ratio-generated color when every preset is
	 * taken. The generation pass is bounded, so with an extremely large number of custom-colored marks
	 * the returned color can already be in use.
	 */
	static FLinearColor FindUnusedMarkedFrameColor(const UMovieScene& InMovieScene, const TConstArrayView<FLinearColor> InPresetColors);
#endif

	/** Find the nearest local or global marked frame time in the specified direction */
	static FSequencerNearestMarkedFrame FindNearestMarkedFrame(const UMovieScene& InMovieScene
		, const TConstArrayView<FMovieSceneMarkedFrame>& InGlobalMarkedFrames, const FFrameNumber InCurrentTime, const bool bInForwards);

	/** Move the focused sequence's playhead to the nearest local or global marked frame in the given
	 * direction. Marks of the focused sequence are selected, whereas landing on a global mark from a
	 * subsequence clears the mark selection. Sets the selection range to the stepped-to mark range when
	 * the Sync Selection Range to Mark Range setting is enabled. Used by the Step to Next / Previous
	 * Marked Frame commands. */
	static void StepToMarkedFrame(FSequencer& InSequencer, const bool bInForwards);

	/**
	 * Sorts the movie scene's marked frames and remaps the Sequencer's index-based mark selection through the sort.
	 * The selection is only remapped when the edited movie scene is the sequencer's focused one.
	 *
	 * @param InMarkedFrameIndex The edited mark's index, or INDEX_NONE when there is no single edited mark
	 * @return The edited mark's index after sorting, or INDEX_NONE when InMarkedFrameIndex was INDEX_NONE or invalid
	 */
	static UE_API int32 SortMarkedFramesAndRemapSelection(ISequencer& InSequencer, UMovieScene& InMovieScene, const int32 InMarkedFrameIndex);

	/** Adds the marked frame inside one transaction, replaces the mark selection with the new mark,
	 * and notifies the Sequencer. Returns the new mark's sorted index. */
	static UE_API int32 AddMarkedFrame(ISequencer& InSequencer
		, UMovieScene& InMovieScene, const FMovieSceneMarkedFrame& InMarkedFrame, const FText& InTransactionText);

	/** Make the marked frame the only selected one. False when the index is not a valid marked frame
	 * of the sequencer's focused movie scene or the selection is unavailable. An already-selected
	 * mark keeps the existing selection, including a multi-selection, so no selection events fire. */
	static bool SelectMarkedFrame(ISequencer& InSequencer, const int32 InMarkedFrameIndex);

	/** Empties the Sequencer's index-based mark selection when the edited movie scene is its focused one.
	 * Call after deleting a marked frame. The delete shifts every index after it, so the selection
	 * no longer names the marks the user selected. */
	static UE_API void EmptyMarkedFrameSelection(ISequencer& InSequencer, const UMovieScene& InMovieScene);

	/** Deletes the given marked frame indices inside one transaction. Remaps the indices through a sort
	 * first, deletes the highest index first, skips stale indices, then empties the mark selection and
	 * notifies the Sequencer. */
	static UE_API void DeleteMarkedFramesByIndices(ISequencer& InSequencer
		, UMovieScene& InMovieScene, TArray<int32> InIndices, const FText& InTransactionText);

	/** @return Whether the marked frame matches the type filter (all, single marks only, or mark ranges only) */
	static UE_API bool DoesMarkedFrameMatchType(const FMovieSceneMarkedFrame& InMarkedFrame, const EMarkedFrameType InMarkedFrameType);

	/** @return Indices of the marked frames matching the type filter whose start frame is the given frame,
	 * in stored order. A mark range that only ends on that frame is not one of them, since it starts elsewhere. */
	static TArray<int32> FindMarkedFrameIndicesAtStartFrame(const UMovieScene& InMovieScene
		, const FFrameNumber InFrameNumber, const EMarkedFrameType InMarkedFrameType);

	/** Deletes the marked frames matching the type filter, either all of them or only the selected ones,
	 * inside one transaction. Shows an error notification when the marks are not editable. */
	static UE_API void DeleteMarkedFramesByType(ISequencer& InSequencer
		, UMovieScene& InMovieScene, const EMarkedFrameType InMarkedFrameType, const bool bInSelectedOnly);

	/** Minimum mark range length of one display frame in ticks, never less than one tick */
	static UE_API FFrameNumber GetMinMarkRangeLength(const UMovieScene& InMovieScene);

	/** GetMinMarkRangeLength for callers that already hold the two rates */
	static FFrameNumber GetMinMarkRangeLength(const FFrameRate& InDisplayRate, const FFrameRate& InTickResolution);

	/** Ticks per display-rate frame of the focused sequence, the standard frame spinbox delta */
	static UE_API double GetDisplayRateDeltaFrameCount(const ISequencer& InSequencer);

	/** One display frame of the focused sequence in ticks, rounded, never less than one tick */
	static FFrameNumber GetOneDisplayFrameInTicks(const ISequencer& InSequencer);

	/** Calls InVisit once per selected mark or mark range, passing its start frame and end frame. A
	 * mark range passes its real bounds. A single-frame mark passes an end widened to one display
	 * frame after its start, so it still contributes a width when callers combine the visited bounds. */
	static void VisitSelectedMarkedFrameBounds(const FSequencerSelection& InSelection, const UMovieScene& InMovieScene
		, const FFrameNumber InOneDisplayFrame, const TFunctionRef<void(FFrameNumber, FFrameNumber)>& InVisit);

	/** Toggles the focused movie scene's marks and mark ranges lock inside a transaction, with the
	 * standard read-only error when the scene cannot be edited */
	static void ToggleMarkedFramesLocked(ISequencer& InSequencer);

	/** Animates the view range to the mark range's bounds. Does nothing for a single-frame mark. */
	static void SetViewRangeFromMarkRange(ISequencer& InSequencer, const FMovieSceneMarkedFrame& InMarkRange);

	/** Sets the selection range to the mark range's bounds. Does nothing for a single-frame mark. */
	static void SetSelectionRangeFromMarkRange(FSequencer& InSequencer, const FMovieSceneMarkedFrame& InMarkRange);

	/** Sets the selection range to the mark range's bounds when the Sync Selection Range to Mark Range
	 * setting is on. Does nothing for a single-frame mark, a read-only sequence, or a selection range that
	 * already matches. */
	static void SyncSelectionRangeToMarkRange(FSequencer& InSequencer, const FMovieSceneMarkedFrame& InMarkRange);

	/** Selects all keys inside the mark range's bounds. Does nothing for a single-frame mark. */
	static void SelectAllKeysInMarkRange(FSequencer& InSequencer, const FMovieSceneMarkedFrame& InMarkRange);

	/** Find all marked frames in a sequence hierarchy, relative to the Sequencer's currently focused sequence */
	static void FindGlobalMarkedFrames(ISequencer& InSequencer
		, TArray<FMovieSceneMarkedFrame>& OutGlobalMarkedFrames
		, const EMarkedFrameType InFilter = EMarkedFrameType::All);

	/** Clear the setting to show marked frames globally across an entire sequence hierarchy */
	static void ClearGlobalMarkedFrames(ISequencer& InSequencer);

	/** Sets globally show marked frames to false */
	static void ClearGlobalMarkedFrames(UMovieSceneSequence* const InSequence);

private:
	/** The Sequencer's selection, when the edited movie scene is its focused one. The mark selection
	 * indexes the focused scene's marks, so it only applies to that scene. */
	static TSharedPtr<FSequencerSelection> GetSequencerSelection(ISequencer& InSequencer, const UMovieScene& InMovieScene);

	/** The sequencer's view model selection, or null when the view model is unavailable. Performs no
	 * focused-scene scoping. Callers applying mark indices check the scene themselves. */
	static TSharedPtr<FSequencerSelection> GetViewModelSelection(ISequencer& InSequencer);
};

} // namespace UE::Sequencer

#undef UE_API
