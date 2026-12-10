// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieSceneMarkedFrame.h"
#include "MovieSceneSequenceID.h"
#include "Widgets/SCompoundWidget.h"

class FSequencer;
class ISequencer;
class SBox;
class SWindow;
class UMovieScene;

namespace UE::Sequencer
{

class FSequencerSelection;
class SMarkedFrameDetails;

/**
 * Non-modal pop-out window for adding or editing a marked frame. The property panel is a hosted
 * SMarkedFrameDetails editing the mark in the MovieScene live, exactly like the sidebar. Adding
 * commits the new mark before the window opens, so closing keeps the edits and reverting is undo.
 */
class SMarkedFrameEdit : public SCompoundWidget
{
public:
	/** @return True when the dialog can open: an interactive Slate session only. The Open functions no-op
	 * when this is false. Callers branching on the dialog's availability check it themselves. */
	static bool CanOpenDialog();

	static void OpenDialog(const TSharedRef<FSequencer>& InSequencer, const int32 InMarkedFrameIndex);
	static void OpenDialogForNew(const TSharedRef<FSequencer>& InSequencer, const FMovieSceneMarkedFrame& InMarkedFrame);

	/** Index of the mark the open edit dialog for the given Sequencer is editing. Returns INDEX_NONE
	 * when no dialog is open, the dialog is already closing, or its details panel is not built yet. */
	static int32 GetOpenDialogMarkedFrameIndex(const TSharedRef<FSequencer>& InSequencer);

	SLATE_BEGIN_ARGS(SMarkedFrameEdit)
		: _MarkedFrameIndex(INDEX_NONE)
		, _IsAdding(false)
	{}
		SLATE_ARGUMENT(int32, MarkedFrameIndex)
		SLATE_ARGUMENT(bool, IsAdding)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FSequencer>& InSequencer);

	virtual ~SMarkedFrameEdit() override;

	//~ Begin SWidget
	virtual bool SupportsKeyboardFocus() const override;
	virtual FReply OnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	//~ End SWidget

	void SetWindow(const TSharedRef<SWindow>& InWindow);

private:
	/** @return The Sequencer's open edit dialog when it is valid, not pending close, and has built its details panel */
	static TSharedPtr<SMarkedFrameEdit> FindValidOpenDialog(const TSharedRef<FSequencer>& InSequencer);

	static void OpenDialogInternal(const TSharedRef<FSequencer>& InSequencer, const int32 InMarkedFrameIndex, const bool bInAdding);

	/** Close the open dialog for the given Sequencer, going through CloseWindow so its pending selection work stops */
	static void CloseOpenDialog(const TSharedRef<FSequencer>& InSequencer);

	static void RegisterOpenDialog(const TSharedRef<FSequencer>& InSequencer, const TSharedRef<SMarkedFrameEdit>& InDialog);

	static FText GetActionMarkedFrameTypeText(const bool bInAdding, const bool bInRange);

	/** Window title reflecting the current add/edit action and mark-vs-range state (updates live as the checkbox toggles) */
	FText GetWindowTitle() const;

	/** Bound to the panel's text-committed event, which the Label and Comment boxes fire on Enter or
	 * Escape. Moves focus to this dialog so a second Enter closes it. */
	void FocusSelfForClose();

	/** Bound to the panel's frame-committed-on-Enter event. Takes focus a tick later if the commit left nothing focused. */
	void FocusSelfForCloseAfterFrameCommit();

	EActiveTimerReturnType HandleDeferredFocusForClose(const double InCurrentTime, const float InDeltaTime);

	/** Restores keyboard focus when the closing dialog window owns it, so the Sequencer's key bindings (e.g. Add Mark on M)
	 * keep working without clicking back into it */
	void HandleWindowClosed(const TSharedRef<SWindow>& InClosedWindow);

	/** Closes the window when the focused sequence changes, because the panel edits the previously focused scene's marks */
	void HandleActivateSequence(FMovieSceneSequenceIDRef InSequenceID);

	/** Closes the window when the Sequencer itself closes, because the docked Sequencer's tab is not this window's parent */
	void HandleSequencerClosed(TSharedRef<ISequencer> InSequencer);

	/** Build the hosted details panel for MarkedFrameIndex. Used at construction and when retargeting to a newly selected mark. */
	TSharedRef<SMarkedFrameDetails> BuildDetailsWidget(const bool bInAutoFocusLabel);

	/** Follows the timeline's mark selection. A single-mark selection retargets the dialog to that mark. */
	void HandleMarkedFrameSelectionChanged();

	/** Re-selects the edited mark after the selection was emptied (e.g. by scrubbing), keeping it selected while the dialog is open */
	EActiveTimerReturnType HandleDeferredReselectEditedMark(const double InCurrentTime, const float InDeltaTime);

	/** Retargets the dialog to a newly selected mark once the selection has settled, deferred out of the selection broadcast */
	EActiveTimerReturnType HandleDeferredRetargetToSelectedMark(const double InCurrentTime, const float InDeltaTime);

	UMovieScene* GetFocusedMovieScene() const;

	FReply OnClose();

	void CloseWindow();

	TWeakPtr<FSequencer> WeakSequencer;
	TWeakPtr<FSequencerSelection> WeakSequencerSelection;
	TWeakPtr<SWindow> WeakWindow;

	/** The widget focused before the dialog opened, restored by HandleWindowClosed when the closing
	 * window owns the focus */
	TWeakPtr<SWidget> WeakPreviouslyFocusedWidget;

	/** Handle for the sequence-activated subscription driving HandleActivateSequence, removed on destruction */
	FDelegateHandle ActivateSequenceHandle;

	/** Handle for the sequencer-closed subscription driving HandleSequencerClosed, removed on destruction */
	FDelegateHandle CloseEventHandle;

	int32 MarkedFrameIndex = INDEX_NONE;
	bool bIsAdding = false;

	/** True once a close was requested. Window destruction is deferred, so pending selection work must not run. */
	bool bClosePending = false;

	/** The box hosting the details panel, so a retarget can swap in a panel for the newly selected mark */
	TSharedPtr<SBox> DetailsHost;

	/** The hosted property panel, editing the mark in the MovieScene live */
	TSharedPtr<SMarkedFrameDetails> DetailsWidget;
};

} // namespace UE::Sequencer
