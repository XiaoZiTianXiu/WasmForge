// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class IDetailsView;
class SHorizontalBox;
class SWidgetSwitcher;
struct FConstrainable;

namespace UE::ControlRigEditor
{
class FActorPickingViewModel;
class FConstraintCreationViewModel;
class FConstraintsAutoModeViewModel;
class FConstraintsDetailsViewModel;
class FPickConstraintTargetWorkflow;

/**
 * Effectively displays a vertical layout of:
 * - Create Constraint section: base info child, parent, creation time (frame), constraint type. 
 * - Constraint Options sections: shows more constraint options depending on the selected constraint type.
 * - Add constraint button
 * 
 * This is partially implemented by using a IDetailsView.
 */
class SConstraintCreationForm : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SConstraintCreationForm) {}
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		const TSharedRef<FConstraintCreationViewModel>& InViewModel,
		const TSharedRef<FConstraintsAutoModeViewModel>& InAutoModeViewModel,
		const TSharedRef<FActorPickingViewModel>& InActorPickingViewModel,
		const TSharedRef<FConstraintsDetailsViewModel>& InDetailsViewModel
		);

private:

	/** Manages the logic for this widget. */
	TSharedPtr<FConstraintCreationViewModel> ViewModel;

	/** Drives the auto mode buttons injected into the main details view. */
	TSharedPtr<FConstraintsAutoModeViewModel> AutoModeViewModel;

	/** Authority for the objects shown in the options details view (edited constraints or the creation options). */
	TSharedPtr<FConstraintsDetailsViewModel> DetailsViewModel;

	/** Fills the child / parent targets from the selection; passed to the target picker customizations. */
	TSharedPtr<FActorPickingViewModel> ActorPickingViewModel;

	/** Drives picking a child target in the viewport when the Add Constraint button is used without a child set. */
	TSharedPtr<FPickConstraintTargetWorkflow> ChildPickerWorkflow;

	/** Displays the Create Constraint and Constraint Options sections. */
	TSharedPtr<IDetailsView> MainDetailsView;
	/** Displays the constraint options. */
	TSharedPtr<IDetailsView> OptionsDetailsView;
	/** Switches between the options details view and the message shown when incompatible constraints are selected. */
	TSharedPtr<SWidgetSwitcher> OptionsSwitcher;

	/** Creates the details views. */
	void SetUpDetailsViews();
	void RegisterConstraintTypeCustomizations() const;
	
	/** Refreshes OptionsDetailsView with the objects the details view model currently targets. */
	void RefreshConstraintOptions() const;

	/** Builds the bottom button row containing the Add Constraint button. */
	TSharedRef<SHorizontalBox> MakeButtonsRow();

	/** Handles clicking the Add Constraint button: creates the constraint when a child is set, otherwise starts the child picker. */
	FReply OnCreateConstraintClicked() const;
	/** @return Whether a constraint can currently be added (a parent has been set). Drives the button's enabled state. */
	bool CanCreateConstraint() const;
	/** @return The tooltip describing what the Add Constraint button will do in the current state. */
	FText GetCreateConstraintTooltip() const;

	/** Creates the constraint from a child picked in the viewport (does not store the child in the options object). */
	void OnChildPicked(const FConstrainable& InChild) const;
};
}


