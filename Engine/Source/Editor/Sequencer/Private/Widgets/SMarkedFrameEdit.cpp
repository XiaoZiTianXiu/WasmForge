// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SMarkedFrameEdit.h"
#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Sequencer.h"
#include "SequencerMarkedFrameHelper.h"
#include "SPrimaryButton.h"
#include "SSequencer.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Sidebar/SMarkedFrameDetails.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "SMarkedFrameEdit"

namespace UE::Sequencer
{

namespace Private
{

/** The open edit dialog for each Sequencer, so opening a new one can close the previous. Stale entries are compacted on access. */
static TArray<TPair<TWeakPtr<FSequencer>, TWeakPtr<SMarkedFrameEdit>>> OpenMarkedFrameEditDialogs;

/** The view model can be released during teardown while the Sequencer itself is still pinned, so resolve the selection through it */
static TSharedPtr<FSequencerSelection> GetSequencerSelection(const TSharedPtr<FSequencer>& InSequencer)
{
	const TSharedPtr<FSequencerEditorViewModel> ViewModel = InSequencer.IsValid() ? InSequencer->GetViewModel() : nullptr;
	return ViewModel.IsValid() ? ViewModel->GetSelection() : nullptr;
}

/** Walk the list from the end, compacting stale entries seen along the way, and return the index of
 * the given Sequencer's open dialog entry, or INDEX_NONE. Entries below a match are left untouched. */
static int32 FindOpenMarkedFrameEditDialogIndex(const TSharedRef<FSequencer>& InSequencer)
{
	for (int32 Index = OpenMarkedFrameEditDialogs.Num() - 1; Index >= 0; --Index)
	{
		const TSharedPtr<FSequencer> Sequencer = OpenMarkedFrameEditDialogs[Index].Key.Pin();
		const TSharedPtr<SMarkedFrameEdit> Dialog = OpenMarkedFrameEditDialogs[Index].Value.Pin();
		if (!Sequencer.IsValid() || !Dialog.IsValid())
		{
			OpenMarkedFrameEditDialogs.RemoveAt(Index);
			continue;
		}

		if (Sequencer == InSequencer)
		{
			return Index;
		}
	}

	return INDEX_NONE;
}

} // namespace Private

void SMarkedFrameEdit::CloseOpenDialog(const TSharedRef<FSequencer>& InSequencer)
{
	const int32 DialogIndex = Private::FindOpenMarkedFrameEditDialogIndex(InSequencer);
	if (DialogIndex == INDEX_NONE)
	{
		return;
	}

	// Through CloseWindow (not a raw window destroy) so bClosePending stops the dialog's pending selection work
	if (const TSharedPtr<SMarkedFrameEdit> Dialog = Private::OpenMarkedFrameEditDialogs[DialogIndex].Value.Pin())
	{
		Dialog->CloseWindow();
	}

	Private::OpenMarkedFrameEditDialogs.RemoveAt(DialogIndex);
}

void SMarkedFrameEdit::RegisterOpenDialog(const TSharedRef<FSequencer>& InSequencer, const TSharedRef<SMarkedFrameEdit>& InDialog)
{
	Private::OpenMarkedFrameEditDialogs.Add({ TWeakPtr<FSequencer>(InSequencer), TWeakPtr<SMarkedFrameEdit>(InDialog) });
}

TSharedPtr<SMarkedFrameEdit> SMarkedFrameEdit::FindValidOpenDialog(const TSharedRef<FSequencer>& InSequencer)
{
	const int32 DialogIndex = Private::FindOpenMarkedFrameEditDialogIndex(InSequencer);
	if (DialogIndex == INDEX_NONE)
	{
		return nullptr;
	}

	const TSharedPtr<SMarkedFrameEdit> Dialog = Private::OpenMarkedFrameEditDialogs[DialogIndex].Value.Pin();
	return Dialog.IsValid() && !Dialog->bClosePending && Dialog->DetailsWidget.IsValid() ? Dialog : nullptr;
}

int32 SMarkedFrameEdit::GetOpenDialogMarkedFrameIndex(const TSharedRef<FSequencer>& InSequencer)
{
	const TSharedPtr<SMarkedFrameEdit> Dialog = FindValidOpenDialog(InSequencer);
	return Dialog.IsValid() ? Dialog->DetailsWidget->GetMarkedFrameIndex() : INDEX_NONE;
}

void SMarkedFrameEdit::OpenDialog(const TSharedRef<FSequencer>& InSequencer, const int32 InMarkedFrameIndex)
{
	const UMovieSceneSequence* const FocusedSequence = InSequencer->GetFocusedMovieSceneSequence();
	const UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return;
	}

	const TArray<FMovieSceneMarkedFrame>& MarkedFrames = MovieScene->GetMarkedFrames();
	if (!MarkedFrames.IsValidIndex(InMarkedFrameIndex))
	{
		return;
	}

	OpenDialogInternal(InSequencer, InMarkedFrameIndex, /*bInAdding=*/false);
}

void SMarkedFrameEdit::OpenDialogForNew(const TSharedRef<FSequencer>& InSequencer, const FMovieSceneMarkedFrame& InMarkedFrame)
{
	if (!CanOpenDialog())
	{
		return;
	}

	const UMovieSceneSequence* const FocusedSequence = InSequencer->GetFocusedMovieSceneSequence();
	UMovieScene* const MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!MovieScene || !FSequencerMarkedFrameHelper::CanAddDeleteMarkedFrames(MovieScene, /*bInShowError=*/false))
	{
		return;
	}

	// Close any open dialog before the selection changes below, so it doesn't retarget onto the new
	// mark just to be destroyed by OpenDialogInternal a moment later
	CloseOpenDialog(InSequencer);

	// Live editing means there is nothing to commit when the dialog closes, so the add itself happens
	// here as its own undoable transaction. The dialog then edits the new mark in place, exactly like
	// the sidebar.
	const int32 NewMarkedFrameIndex = FSequencerMarkedFrameHelper::AddMarkedFrame(*InSequencer, *MovieScene
		, InMarkedFrame, GetActionMarkedFrameTypeText(/*bInAdding=*/true, InMarkedFrame.IsRange()));

	if (NewMarkedFrameIndex != INDEX_NONE)
	{
		OpenDialogInternal(InSequencer, NewMarkedFrameIndex, /*bInAdding=*/true);
	}
}

bool SMarkedFrameEdit::CanOpenDialog()
{
	return !GIsRunningUnattendedScript
		&& !IsRunningCommandlet()
		&& FSlateApplication::IsInitialized()
		&& !FApp::IsUnattended(); // Returns true for GIsAutomationTesting
}

void SMarkedFrameEdit::OpenDialogInternal(const TSharedRef<FSequencer>& InSequencer, const int32 InMarkedFrameIndex, const bool bInAdding)
{
	if (!CanOpenDialog())
	{
		return;
	}

	// Re-invoking edit on the mark already being edited focuses the existing dialog instead of recreating it
	const TSharedPtr<SMarkedFrameEdit> ExistingDialog = FindValidOpenDialog(InSequencer);
	if (ExistingDialog.IsValid() && ExistingDialog->DetailsWidget->GetMarkedFrameIndex() == InMarkedFrameIndex)
	{
		if (const TSharedPtr<SWindow> Window = ExistingDialog->WeakWindow.Pin())
		{
			Window->BringToFront();
			return;
		}
	}

	// One dialog per Sequencer. Retargeting an open dialog is done by closing it and opening the new one.
	CloseOpenDialog(InSequencer);

	FSlateApplication& SlateApplication = FSlateApplication::Get();

	const TSharedRef<SMarkedFrameEdit> EditWidget = SNew(SMarkedFrameEdit, InSequencer)
		.MarkedFrameIndex(InMarkedFrameIndex)
		.IsAdding(bInAdding);

	// Captured before the dialog takes keyboard focus, and restored by HandleWindowClosed so the
	// Sequencer's key bindings (e.g. Add Mark on M) keep working without clicking back into it
	EditWidget->WeakPreviouslyFocusedWidget = SlateApplication.GetUserFocusedWidget(0);

	const TSharedRef<SWindow> DialogWindow = SNew(SWindow)
		.Title(MakeAttributeSP(EditWidget, &SMarkedFrameEdit::GetWindowTitle))
		.SupportsMaximize(false)
		.SupportsMinimize(false)
		.SizingRule(ESizingRule::Autosized);

	EditWidget->SetWindow(DialogWindow);
	// The Label box is focused once it lays out by SMarkedFrameDetails::FocusLabelTextBox (an active timer), so there
	// is nothing focusable to hand SetWidgetToFocusOnActivate here. The details view builds its rows a tick later.
	DialogWindow->SetContent(EditWidget);

	DialogWindow->GetOnWindowClosedEvent().AddSP(EditWidget, &SMarkedFrameEdit::HandleWindowClosed);

	// Non-modal. Parenting to the Sequencer's window keeps the dialog above it and closes it with it.
	const TSharedRef<SWidget> SequencerWidget = InSequencer->GetUnderlyingSequencerWidget();
	if (const TSharedPtr<SWindow> SequencerWindow = SlateApplication.FindWidgetWindow(SequencerWidget))
	{
		SlateApplication.AddWindowAsNativeChild(DialogWindow, SequencerWindow.ToSharedRef());
	}
	else
	{
		SlateApplication.AddWindow(DialogWindow);
	}

	RegisterOpenDialog(InSequencer, EditWidget);
}

FText SMarkedFrameEdit::GetActionMarkedFrameTypeText(const bool bInAdding, const bool bInRange)
{
	if (bInAdding)
	{
		return bInRange ? LOCTEXT("AddMarkRangeActionText", "Add Mark Range") : LOCTEXT("AddMarkActionText", "Add Mark");
	}

	return bInRange ? LOCTEXT("EditMarkRangeActionText", "Edit Mark Range") : LOCTEXT("EditMarkActionText", "Edit Mark");
}

void SMarkedFrameEdit::Construct(const FArguments& InArgs, const TSharedRef<FSequencer>& InSequencer)
{
	WeakSequencer = InSequencer;

	MarkedFrameIndex = InArgs._MarkedFrameIndex;
	bIsAdding = InArgs._IsAdding;

	// The panel edits the focused scene's marks, so close on any sequence activation. The broadcast
	// can also fire for a re-activation, where closing is the safe choice because the mark indices
	// the dialog holds can no longer be trusted.
	ActivateSequenceHandle = InSequencer->OnActivateSequence().AddSP(this, &SMarkedFrameEdit::HandleActivateSequence);

	// The dialog's window is a native child of the editor's main window when the Sequencer is docked,
	// so closing the Sequencer tab does not destroy it. Close with the Sequencer instead.
	CloseEventHandle = InSequencer->OnCloseEvent().AddSP(this, &SMarkedFrameEdit::HandleSequencerClosed);

	// Follow the timeline's mark selection so the dialog always edits the selected mark
	const TSharedPtr<FSequencerSelection> SequencerSelection = Private::GetSequencerSelection(InSequencer);
	if (SequencerSelection.IsValid())
	{
		SequencerSelection->MarkedFrames.OnChanged.AddSP(this, &SMarkedFrameEdit::HandleMarkedFrameSelectionChanged);
		WeakSequencerSelection = SequencerSelection;
	}

	static constexpr float RowSpacing = 8.f;
	static constexpr float DoubleRowSpacing = RowSpacing * 2.f;

	ChildSlot
	[
		SNew(SBorder)
		.Padding(0.f)
		.BorderImage(FAppStyle::GetBrush(TEXT("Brushes.Panel")))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(DetailsHost, SBox)
				.MinDesiredWidth(400.f)
				.Padding(0.f, 6.f, 0.f, 0.f)
				[
					BuildDetailsWidget(/*bInAutoFocusLabel=*/true)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(DoubleRowSpacing, DoubleRowSpacing, DoubleRowSpacing, DoubleRowSpacing)
			[
				SNew(SBox)
				.WidthOverride(76.f)
				[
					SNew(SPrimaryButton)
					.Text(LOCTEXT("CloseButton", "Close"))
					.OnClicked(this, &SMarkedFrameEdit::OnClose)
				]
			]
		]
	];
}

SMarkedFrameEdit::~SMarkedFrameEdit()
{
	if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
	{
		Sequencer->OnActivateSequence().Remove(ActivateSequenceHandle);
		Sequencer->OnCloseEvent().Remove(CloseEventHandle);
	}

	// Unsubscribe through the selection itself. FSequencer::GetSelection dereferences the view model,
	// which can be released before this window during teardown.
	if (const TSharedPtr<FSequencerSelection> SequencerSelection = WeakSequencerSelection.Pin())
	{
		SequencerSelection->MarkedFrames.OnChanged.RemoveAll(this);
	}
}

bool SMarkedFrameEdit::SupportsKeyboardFocus() const
{
	return true;
}

FReply SMarkedFrameEdit::OnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();

	// Edits are already committed as they are made, so both keys just close the window
	if (Key == EKeys::Escape || Key == EKeys::Enter)
	{
		return OnClose();
	}

	return SCompoundWidget::OnKeyDown(InGeometry, InKeyEvent);
}

void SMarkedFrameEdit::SetWindow(const TSharedRef<SWindow>& InWindow)
{
	WeakWindow = InWindow;
}

FText SMarkedFrameEdit::GetWindowTitle() const
{
	const bool bIsRange = DetailsWidget.IsValid() && DetailsWidget->IsRange();
	return FText::Format(LOCTEXT("MarkedFrameEditTitleFormat", "Sequencer: {0}")
		, GetActionMarkedFrameTypeText(bIsAdding, bIsRange));
}

void SMarkedFrameEdit::FocusSelfForClose()
{
	// Move focus to the dialog so a second Enter closes it (OnKeyDown -> OnClose)
	FSlateApplication::Get().SetKeyboardFocus(SharedThis(this), EFocusCause::Cleared);
}

void SMarkedFrameEdit::FocusSelfForCloseAfterFrameCommit()
{
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SMarkedFrameEdit::HandleDeferredFocusForClose));
}

EActiveTimerReturnType SMarkedFrameEdit::HandleDeferredFocusForClose(const double InCurrentTime, const float InDeltaTime)
{
	// A typed Enter clears keyboard focus. An arrow-key commit keeps it on the spinbox.
	if (!FSlateApplication::Get().GetKeyboardFocusedWidget().IsValid())
	{
		FocusSelfForClose();
	}
	return EActiveTimerReturnType::Stop;
}

void SMarkedFrameEdit::HandleWindowClosed(const TSharedRef<SWindow>& InClosedWindow)
{
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	// Focus is only restored when the closing dialog owns it. A user focused elsewhere (e.g. another
	// panel they clicked into while the dialog was open) keeps their focus. The window and its content
	// are intact during this broadcast, so the descendant query is reliable.
	if (!InClosedWindow->HasFocusedDescendants())
	{
		return;
	}

	FSlateApplication& SlateApplication = FSlateApplication::Get();

	// The user's previous focus when it can take focus again, or the Sequencer itself when it cannot
	// (e.g. its panel was hidden or dismissed while the dialog was open). SetAllUserFocus fails
	// silently on unreachable widgets, so the restore is verified rather than predicted.
	if (const TSharedPtr<SWidget> PreviouslyFocusedWidget = WeakPreviouslyFocusedWidget.Pin())
	{
		SlateApplication.SetAllUserFocus(PreviouslyFocusedWidget, EFocusCause::Navigation);

		// Containment rather than equality, because a restored widget may forward its focus to a
		// descendant (e.g. a spin box entering text mode)
		if (PreviouslyFocusedWidget->HasAnyUserFocusOrFocusedDescendants())
		{
			return;
		}
	}

	if (const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin())
	{
		SlateApplication.SetAllUserFocus(Sequencer->GetUnderlyingSequencerWidget(), EFocusCause::Navigation);
	}
}

void SMarkedFrameEdit::HandleActivateSequence(FMovieSceneSequenceIDRef InSequenceID)
{
	CloseWindow();
}

void SMarkedFrameEdit::HandleSequencerClosed(TSharedRef<ISequencer> InSequencer)
{
	CloseWindow();
}

TSharedRef<SMarkedFrameDetails> SMarkedFrameEdit::BuildDetailsWidget(const bool bInAutoFocusLabel)
{
	return SAssignNew(DetailsWidget, SMarkedFrameDetails, MarkedFrameIndex, WeakSequencer)
		.Layout(EMarkedFrameDetailsLayout::Dialog)
		.AutoFocusLabel(bInAutoFocusLabel)
		.OnMarkedFrameRemoved(FSimpleDelegate::CreateSP(this, &SMarkedFrameEdit::CloseWindow))
		.OnTextCommittedViaEnter(FSimpleDelegate::CreateSP(this, &SMarkedFrameEdit::FocusSelfForClose))
		.OnFrameCommittedViaEnter(FSimpleDelegate::CreateSP(this, &SMarkedFrameEdit::FocusSelfForCloseAfterFrameCommit));
}

void SMarkedFrameEdit::HandleMarkedFrameSelectionChanged()
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (bClosePending || !Sequencer.IsValid() || !DetailsHost.IsValid())
	{
		return;
	}

	const TSharedPtr<FSequencerSelection> SequencerSelection = Private::GetSequencerSelection(Sequencer);
	if (!SequencerSelection.IsValid())
	{
		return;
	}

	const TSet<int32>& SelectedMarkedFrames = SequencerSelection->MarkedFrames.GetSelected();

	// The edited mark stays selected while the dialog is open. Scrubbing and empty-timeline clicks
	// clear the mark selection, so re-select, deferred out of this selection change broadcast.
	if (SelectedMarkedFrames.IsEmpty())
	{
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SMarkedFrameEdit::HandleDeferredReselectEditedMark));
		return;
	}

	// Follow single-mark selections only. The dialog edits exactly one mark.
	if (SelectedMarkedFrames.Num() != 1)
	{
		return;
	}

	// The panel re-selects its own mark around sorts, so skip echoes of the mark already being edited
	const int32 SelectedMarkedFrameIndex = *SelectedMarkedFrames.CreateConstIterator();
	if (DetailsWidget.IsValid() && DetailsWidget->GetMarkedFrameIndex() == SelectedMarkedFrameIndex)
	{
		return;
	}

	// Retarget deferred out of this broadcast. Selection rewrites select one mark at a time, so a
	// mid-rewrite state can look like a genuine single-mark selection, and a synchronous rebuild here
	// would destroy the details panel while its own edit is still on the stack.
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SMarkedFrameEdit::HandleDeferredRetargetToSelectedMark));
}

EActiveTimerReturnType SMarkedFrameEdit::HandleDeferredRetargetToSelectedMark(const double InCurrentTime, const float InDeltaTime)
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (bClosePending || !Sequencer.IsValid() || !DetailsHost.IsValid())
	{
		return EActiveTimerReturnType::Stop;
	}

	const TSharedPtr<FSequencerSelection> SequencerSelection = Private::GetSequencerSelection(Sequencer);
	if (!SequencerSelection.IsValid())
	{
		return EActiveTimerReturnType::Stop;
	}

	// Re-check now that the selection has settled. A rewrite that ended on a multi-mark selection, or
	// back on the edited mark, retargets nothing.
	const TSet<int32>& SelectedMarkedFrames = SequencerSelection->MarkedFrames.GetSelected();
	if (SelectedMarkedFrames.Num() != 1)
	{
		return EActiveTimerReturnType::Stop;
	}

	const int32 SelectedMarkedFrameIndex = *SelectedMarkedFrames.CreateConstIterator();
	if (DetailsWidget.IsValid() && DetailsWidget->GetMarkedFrameIndex() == SelectedMarkedFrameIndex)
	{
		return EActiveTimerReturnType::Stop;
	}

	// A stale index would build a panel with nothing to edit
	const UMovieScene* const MovieScene = GetFocusedMovieScene();
	if (!MovieScene || !MovieScene->GetMarkedFrames().IsValidIndex(SelectedMarkedFrameIndex))
	{
		return EActiveTimerReturnType::Stop;
	}

	// Retarget to the newly selected mark. Any mark this dialog was adding is already committed, so
	// the title flips to Edit.
	bIsAdding = false;
	MarkedFrameIndex = SelectedMarkedFrameIndex;
	DetailsHost->SetContent(BuildDetailsWidget(/*bInAutoFocusLabel=*/false));

	return EActiveTimerReturnType::Stop;
}

EActiveTimerReturnType SMarkedFrameEdit::HandleDeferredReselectEditedMark(const double InCurrentTime, const float InDeltaTime)
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	if (bClosePending || !Sequencer.IsValid() || !DetailsWidget.IsValid())
	{
		return EActiveTimerReturnType::Stop;
	}

	const TSharedPtr<FSequencerSelection> SequencerSelection = Private::GetSequencerSelection(Sequencer);
	if (!SequencerSelection.IsValid())
	{
		return EActiveTimerReturnType::Stop;
	}

	// Only when the selection is still empty (something else may have been selected within the tick)
	// and the mark still exists. A deleted mark closes the dialog through OnMarkedFrameRemoved.
	FMarkedFrameSelection& MarkedFrameSelection = SequencerSelection->MarkedFrames;
	const int32 EditedMarkedFrameIndex = DetailsWidget->GetMarkedFrameIndex();

	const UMovieScene* const MovieScene = GetFocusedMovieScene();
	if (MovieScene
		&& MovieScene->GetMarkedFrames().IsValidIndex(EditedMarkedFrameIndex)
		&& MarkedFrameSelection.GetSelected().IsEmpty())
	{
		MarkedFrameSelection.Select(EditedMarkedFrameIndex);
	}

	return EActiveTimerReturnType::Stop;
}

UMovieScene* SMarkedFrameEdit::GetFocusedMovieScene() const
{
	const TSharedPtr<FSequencer> Sequencer = WeakSequencer.Pin();
	const UMovieSceneSequence* const FocusedSequence = Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
	return FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
}

FReply SMarkedFrameEdit::OnClose()
{
	CloseWindow();

	return FReply::Handled();
}

void SMarkedFrameEdit::CloseWindow()
{
	bClosePending = true;

	if (const TSharedPtr<SWindow> Window = WeakWindow.Pin())
	{
		Window->RequestDestroyWindow();
	}
}

} // namespace UE::Sequencer

#undef LOCTEXT_NAMESPACE
