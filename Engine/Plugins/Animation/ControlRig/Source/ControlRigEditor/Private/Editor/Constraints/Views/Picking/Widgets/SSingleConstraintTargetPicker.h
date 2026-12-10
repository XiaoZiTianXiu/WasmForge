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
class USceneComponent;

namespace UE::ControlRigEditor
{
class FActorPickingViewModel;

/**
 * SConstraintsTargetPicker lets the user pick a constrainable target (an actor, optionally refined to a
 * component/socket) using a combo button, a "use current selection" button and an actor drop target.
 *
 * The widget owns nothing: it reads the current targets through OnGetConstrainable and reports changes through
 * OnConstrainableChanged.
 */
class SSingleConstraintTargetPicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSingleConstraintTargetPicker)
		: _SelectTargetText(NSLOCTEXT("SConstraintsTargetPicker", "SelectTarget", "Select Target"))
		, _SelectTargetTooltip(NSLOCTEXT("SConstraintsTargetPicker", "SelectTarget_Tooltip", "Select a target actor."))
	{}

		/** Label shown on the left of the picker (e.g. "Parent", "Child"). */
		SLATE_ARGUMENT(FText, Label)

		/** Text shown on the chooser button when no target has been picked yet (e.g. "Select Parent"). */
		SLATE_ARGUMENT(FText, SelectTargetText)

		/** Tooltip shown on the chooser button when no target has been picked yet. */
		SLATE_ARGUMENT(FText, SelectTargetTooltip)

		/** Fired whenever the picked target changes. */
		SLATE_EVENT(FOnConstrainableChanged, OnConstrainableChanged)

		/** Queried to read the current target. The picker is stateless: it displays whatever this returns. */
		SLATE_EVENT(FOnGetConstrainable, OnGetConstrainable)

		/** Optional command whose shortcut is shown on the "use selected" button tooltip. Null shows the plain tooltip. */
		SLATE_ARGUMENT(TSharedPtr<FUICommandInfo>, PickFromSelectionCommand)

		/** Fills the target from the current selection when "use selected" is invoked (kept consistent with the pick command). */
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

	/** Fills the parent target from the selection; drives the "use selected" action so it matches the pick command. */
	TSharedPtr<FActorPickingViewModel> ActorPickingViewModel;

	FOnConstrainableChanged OnConstrainableChangedDelegate;
	/** Queried to read the current target (single source of truth). */
	FOnGetConstrainable OnGetConstrainableDelegate;

	/** Drives the picking interaction (viewport pick, socket refinement) and owns the current-target delegates. */
	TSharedPtr<FPickConstraintTargetWorkflow> Workflow;
	/** The chooser combo button. */
	TSharedPtr<SComboButton> ActorSelectionButtons;

	/** Builds the combo button, use selected, and picker buttons. */
	TSharedRef<SWidget> MakeRowContent();

	/** @return The current target, or an empty FConstrainable when no getter is bound. */
	FConstrainable GetCurrentTarget() const;

	/** Builds the eyedropper button that lets the user pick the target actor directly in the viewport. */
	TSharedRef<SWidget> MakeActorPickerButtonWidget();
	/** Tint for the eyedropper icon: primary color while this widget is picking, foreground otherwise. */
	FSlateColor GetActorPickerIconColor() const;
	/** Enters viewport actor-picking mode; the picked actor becomes the target. */
	FReply OnPickActorClicked();

	/** Returns the display label for the current target (actor name, optionally suffixed with the socket). */
	FString GetTargetLabel() const;

	/** Widgets used to set the target without using the picker. */
	TSharedRef<SWidget> OnGetTargetMenuContent();
	TSharedPtr<SComboButton> GetActorChooserWidget();
	TSharedRef<SWidget> GetUseSelectedActorWidget();
	void OnTargetMenuOpenChanged(bool bOpened);
	
	void PickActorOrOpenSockets(AActor* InActor);
};
}