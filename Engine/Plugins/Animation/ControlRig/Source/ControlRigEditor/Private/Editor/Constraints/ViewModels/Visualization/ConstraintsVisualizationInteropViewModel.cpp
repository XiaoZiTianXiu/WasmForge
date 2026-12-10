// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintsVisualizationInteropViewModel.h"

#include "EditMode/ConstraintVisualization/ConstraintVisualizationManager.h"
#include "EditMode/ConstraintVisualization/Models/ConstraintVisualizationModel.h"
#include "EditMode/ControlRigEditModeSettings.h"
#include "Editor/Constraints/ViewModels/List/ConstraintsListViewModel.h"
#include "ISettingsModule.h"
#include "Modules/ModuleManager.h"

namespace UE::ControlRigEditor
{
FConstraintsVisualizationInteropViewModel::FConstraintsVisualizationInteropViewModel(
	FConstraintVisualizationManager& InVisualizationManager,
	const TSharedRef<FConstraintsListViewModel>& InListViewModel
	)
	: VisualizationManager(InVisualizationManager)
	, ListViewModel(InListViewModel)
{
	VisualizationManager.GetVisualizationModel().OnHighlightedItemsChanged().AddRaw(this, &FConstraintsVisualizationInteropViewModel::OnHighlightedItemsChanged);
	ListViewModel->OnSelectionChanged().AddRaw(this, &FConstraintsVisualizationInteropViewModel::OnListSelectionChanged);
}

FConstraintsVisualizationInteropViewModel::~FConstraintsVisualizationInteropViewModel()
{
	VisualizationManager.GetVisualizationModel().OnHighlightedItemsChanged().RemoveAll(this);
	ListViewModel->OnSelectionChanged().RemoveAll(this);
}

bool FConstraintsVisualizationInteropViewModel::IsVisualizationEnabled() const
{
	return UControlRigEditModeSettings::Get()->GetConstraintVisualizationConfig().bShouldVisualize;
}

void FConstraintsVisualizationInteropViewModel::SetVisualizationEnabled(bool bEnabled)
{
	if (bEnabled == IsVisualizationEnabled())
	{
		return;
	}

	// Persist the choice so it is restored next session.
	UControlRigEditModeSettings::Get()->SetConstraintsShouldVisualize(bEnabled);
}

void FConstraintsVisualizationInteropViewModel::ToggleVisualization()
{
	SetVisualizationEnabled(!IsVisualizationEnabled());
}

void FConstraintsVisualizationInteropViewModel::OpenVisualizationSettings()
{
	ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");
	if (!SettingsModule)
	{
		return;
	}

	const UControlRigEditModeSettings* Settings = UControlRigEditModeSettings::Get();
	SettingsModule->ShowViewer(Settings->GetContainerName(), Settings->GetCategoryName(), Settings->GetSectionName());
}

void FConstraintsVisualizationInteropViewModel::OnHighlightedItemsChanged()
{
	if (bIsUpdatingHighlights)
	{
		return;
	}

	const TGuardValue<bool> Guard(bIsUpdatingHighlights, true);

	const TArray<TWeakObjectPtr<UTickableConstraint>>& Highlighted = VisualizationManager.GetVisualizationModel().GetHighlightedConstraints();
	ListViewModel->SelectItems(Highlighted);

	// The list applies a view-model-driven selection silently, so report it here: clicking a visualization is a user
	// selecting a constraint, and listeners (e.g. the viewport child selection) should see it as one.
	ListViewModel->NotifySelectionChange(Highlighted);
}

void FConstraintsVisualizationInteropViewModel::OnListSelectionChanged(TConstArrayView<TWeakObjectPtr<UTickableConstraint>> InSelectedConstraints)
{
	if (bIsUpdatingHighlights)
	{
		return;
	}

	const TGuardValue<bool> Guard(bIsUpdatingHighlights, true);

	FConstraintVisualizationModel& Model = VisualizationManager.GetVisualizationModel();
	Model.ClearHighlightedConstraints();
	for (const TWeakObjectPtr<UTickableConstraint>& Constraint : InSelectedConstraints)
	{
		Model.SetConstraintHighlighted(Constraint.Get(), true);
	}
}
}
