// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/Constraints/Data/Constrainable.h"
#include "Editor/Constraints/Views/Picking/PickConstraintTargetWorkflow.h"
#include "Styling/SlateColor.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class AActor;
class FUICommandInfo;
class SComboButton;
class SWidget;

/** Delegate fired whenever the picked set of targets changes. */
DECLARE_DELEGATE_OneParam(FOnConstrainablesChanged, const TArray<FConstrainable>& /*InConstrainables*/)

/** Queried to read the current set of targets. */
DECLARE_DELEGATE_RetVal(TArray<FConstrainable>, FOnGetConstrainables)

namespace UE::ControlRigEditor
{
class FActorPickingViewModel;

/**
 * SMultiConstraintsTargetPicker lets the user pick a set of constrainable targets (the children of a constraint) using
 * a combo button, a "use current selection" button and an actor drop target.
 *
 * It mirrors SConstraintsTargetPicker but operates on a multiple targets rather than a single target: the combo button shows a
 * comma-delimited summary (with an ellipsis when it overflows) and a full per-line tooltip. The eyedropper / drop
 * interaction stays single-actor for now (replacing the list); only "use selected" sets the whole current selection.
 *
 * The widget owns nothing: it reads the current targets through OnGetConstrainables and reports changes through
 * OnConstrainablesChanged.
 */
class SMultiConstraintsTargetPicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMultiConstraintsTargetPicker)
		: _SelectTargetText(NSLOCTEXT("SMultiConstraintsTargetPicker", "SelectTarget", "Select Target"))
		, _SelectTargetTooltip(NSLOCTEXT("SMultiConstraintsTargetPicker", "SelectTarget_Tooltip", "Select target actors."))
	{}

		/** Label shown on the left of the picker (e.g. "Child"). */
		SLATE_ARGUMENT(FText, Label)

		/** Text shown on the chooser button when no target has been picked yet (e.g. "Select Child"). */
		SLATE_ARGUMENT(FText, SelectTargetText)

		/** Tooltip shown on the chooser button when no target has been picked yet. */
		SLATE_ARGUMENT(FText, SelectTargetTooltip)

		/** Fired whenever the picked set of targets changes. */
		SLATE_EVENT(FOnConstrainablesChanged, OnConstrainablesChanged)

		/** Queried to read the current targets. The picker is stateless: it displays whatever this returns. */
		SLATE_EVENT(FOnGetConstrainables, OnGetConstrainables)

		/** Optional command whose shortcut is shown on the "use selected" button tooltip. Null shows the plain tooltip. */
		SLATE_ARGUMENT(TSharedPtr<FUICommandInfo>, PickFromSelectionCommand)

		/** Fills the targets from the current selection when "use selected" is invoked (kept consistent with the pick command). */
		SLATE_ARGUMENT(TSharedPtr<FActorPickingViewModel>, ActorPickingViewModel)

	SLATE_END_ARGS()

	/** Constructs this widget with InArgs. */
	void Construct(const FArguments& InArgs);

private:

	/** Parameterized labels / tooltips. */
	FText Label;
	FText SelectTargetText;
	FText SelectTargetTooltip;

	/** Optional command whose shortcut is appended to the "use selected" button tooltip. */
	TSharedPtr<FUICommandInfo> PickFromSelectionCommand;

	/** Fills the child targets from the selection; drives the "use selected" action so it matches the pick command. */
	TSharedPtr<FActorPickingViewModel> ActorPickingViewModel;

	FOnConstrainablesChanged OnConstrainablesChangedDelegate;

	/** Queried to read the current targets (single source of truth). */
	FOnGetConstrainables OnGetConstrainables;

	/** Drives the (single-actor) picking interaction (viewport pick, socket refinement). */
	TSharedPtr<FPickConstraintTargetWorkflow> Workflow;
	/** The chooser combo button. */
	TSharedPtr<SComboButton> ActorSelectionButtons;

	/** Builds the combo button, use selected, and picker buttons. */
	TSharedRef<SWidget> MakeRowContent();

	/** @return The current targets, or an empty list when no getter is bound. */
	TArray<FConstrainable> GetCurrentTargets() const;

	/** Builds the eyedropper button that lets the user pick a target actor directly in the viewport. */
	TSharedRef<SWidget> MakeActorPickerButtonWidget();
	/** Tint for the eyedropper icon: primary color while this widget is picking, foreground otherwise. */
	FSlateColor GetActorPickerIconColor() const;
	/** Enters viewport actor-picking mode; the picked actor replaces the target list. */
	FReply OnPickActorClicked();

	/** Returns the comma-delimited display label for the current targets. */
	FText GetTargetsLabel() const;
	/** Returns a per-line bullet list of the current targets, used as the combo button tooltip. */
	FText GetTargetsTooltip() const;

	/** Widgets used to set the targets without using the picker. */
	TSharedRef<SWidget> OnGetTargetMenuContent();
	TSharedPtr<SComboButton> GetActorChooserWidget();
	TSharedRef<SWidget> GetUseSelectedActorWidget();
	void OnTargetMenuOpenChanged(bool bOpened);

	/** Replaces the whole target list with a single picked target. Bound as the single-actor workflow's result handler. */
	void OnSinglePicked(const FConstrainable& InTarget);

	/** Sets InActor as the sole target, opening a component/socket chooser first when it has sockets. */
	void PickSingleActorOrOpenSockets(AActor* InActor);
};
}
