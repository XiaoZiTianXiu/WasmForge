// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAutoModeToggleButton.h"

#include "ControlRigEditorStyle.h"
#include "Editor/Constraints/Commands/CommandTooltipUtils.h"
#include "Editor/Constraints/Commands/ControlRigConstraintsCommands.h"
#include "Editor/Constraints/Data/EConstraintSelectionAutoMode.h"
#include "Editor/Constraints/ViewModels/Creation/ConstraintsAutoModeViewModel.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SToolTip.h"

#define LOCTEXT_NAMESPACE "SAutoModeToggleButton"

namespace UE::ControlRigEditor
{
void SAutoModeToggleButton::Construct(const FArguments& InArgs, const TSharedRef<FConstraintsAutoModeViewModel>& InModel)
{
	ViewModel = InModel;

	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(16.f)
		.HeightOverride(16.f)
		[
			SNew(SCheckBox)
			.Style(&FControlRigEditorStyle::Get().GetWidgetStyle<FCheckBoxStyle>("ControlRig.Constraints.CycleAutoModeToggle"))
			.ToolTip(CreateToolTip(
				TAttribute<FText>::CreateSP(this, &SAutoModeToggleButton::GetToolTipText),
				FControlRigConstraintsCommands::Get().ToggleCycle))
			.IsChecked(this, &SAutoModeToggleButton::IsChecked)
			.OnCheckStateChanged(this, &SAutoModeToggleButton::OnCheckStateChanged)
		]
	];
}

ECheckBoxState SAutoModeToggleButton::IsChecked() const
{
	return ViewModel->IsAutoMode(EConstraintSelectionAutoMode::Cycle) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SAutoModeToggleButton::OnCheckStateChanged(ECheckBoxState InCheckBoxState)
{
	const EConstraintSelectionAutoMode NewMode =
		InCheckBoxState == ECheckBoxState::Checked ? EConstraintSelectionAutoMode::Cycle : EConstraintSelectionAutoMode::None;
	ViewModel->SetAutoMode(NewMode);
}

FText SAutoModeToggleButton::GetToolTipText() const
{
	if (ViewModel->IsAutoMode(EConstraintSelectionAutoMode::Cycle))
	{
		return LOCTEXT("CycleOnTooltip", "Cycle selection is on: each new selection becomes the parent and the previously selected target becomes the child. Click to turn off.");
	}

	return LOCTEXT("CycleOffTooltip", "Cycle selection is off. Click to turn on.");
}
}

#undef LOCTEXT_NAMESPACE
