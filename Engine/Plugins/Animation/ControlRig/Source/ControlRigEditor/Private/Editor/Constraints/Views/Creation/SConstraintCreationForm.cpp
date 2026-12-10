// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConstraintCreationForm.h"

#include "Editor/Constraints/Commands/CommandTooltipUtils.h"
#include "Editor/Constraints/Commands/ControlRigConstraintsCommands.h"
#include "Editor/Constraints/Customizations/ConstraintCreationOptionsCustomization.h"
#include "Editor/Constraints/Customizations/FlattenedConstraintDetailCustomization.h"
#include "Editor/Constraints/Customizations/Type/ConstrainableArrayDetailsCustomization.h"
#include "Editor/Constraints/Customizations/Type/ConstrainableDetailsCustomization.h"
#include "Editor/Constraints/Customizations/Type/FilterOptionPerAxisDetailsCustomization.h"
#include "Editor/Constraints/Data/Constrainable.h"
#include "Editor/Constraints/Data/ConstraintCreationMainOptionsObject.h"
#include "Editor/Constraints/Data/ConstraintInfo.h"
#include "Editor/Constraints/ViewModels/ConstraintsDetailsViewModel.h"
#include "Editor/Constraints/ViewModels/Creation/ActorPickingViewModel.h"
#include "Editor/Constraints/ViewModels/Creation/ConstraintCreationViewModel.h"
#include "Editor/Constraints/Views/Picking/PickConstraintTargetWorkflow.h"
#include "IDetailsView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "SPositiveActionButton.h"
#include "Transform/TransformConstraint.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SCreateConstraint"

namespace UE::ControlRigEditor
{
void SConstraintCreationForm::Construct(
	const FArguments& InArgs,
	const TSharedRef<FConstraintCreationViewModel>& InViewModel,
	const TSharedRef<FConstraintsAutoModeViewModel>& InAutoModeViewModel,
	const TSharedRef<FActorPickingViewModel>& InActorPickingViewModel,
	const TSharedRef<FConstraintsDetailsViewModel>& InDetailsViewModel
	)
{
	ViewModel = InViewModel;
	AutoModeViewModel = InAutoModeViewModel;
	ActorPickingViewModel = InActorPickingViewModel;
	DetailsViewModel = InDetailsViewModel;
	DetailsViewModel->OnDetailsViewObjectsChanged().AddSP(this, &SConstraintCreationForm::RefreshConstraintOptions);

	// Used when the button is clicked without a child set: pick a child in the viewport, then create the constraint.
	ChildPickerWorkflow = MakeShared<FPickConstraintTargetWorkflow>(FOnConstrainableChanged::CreateSP(this, &SConstraintCreationForm::OnChildPicked));

	SetUpDetailsViews();
	
	ChildSlot
	[
		SNew(SVerticalBox)

		+SVerticalBox::Slot()
		.FillContentHeight(1.f)
		[
			SNew(SScrollBox)
			.ScrollBarRightClickDragAllowed(true)

			+SScrollBox::Slot()
			[
				SNew(SVerticalBox)
				+SVerticalBox::Slot()
				.AutoHeight()
				[
					MainDetailsView.ToSharedRef()
				]

				+SVerticalBox::Slot()
				.FillContentHeight(1.f)
				[
					SAssignNew(OptionsSwitcher, SWidgetSwitcher)
					// Index 0: editable options. Index 1: message shown when incompatible constraint types are selected together.
					.WidgetIndex_Lambda([this]{ return DetailsViewModel->HasCompatibleEditedObjects() ? 0 : 1; })

					+SWidgetSwitcher::Slot()
					[
						OptionsDetailsView.ToSharedRef()
					]

					+SWidgetSwitcher::Slot()
					[
						SNew(SBox)
						.Padding(16.f)
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.AutoWrapText(true)
							.Justification(ETextJustify::Center)
							.Text_Lambda([this]{ return DetailsViewModel->GetIncompatibleEditedObjectsText(); })
						]
					]
				]
			]
		]
		
		+SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 2.f)
		[
			MakeButtonsRow()
		]
	];
}

TSharedRef<SHorizontalBox> SConstraintCreationForm::MakeButtonsRow()
{
	return SNew(SHorizontalBox)

		+SHorizontalBox::Slot()
		.FillWidth(1.f)
		[
			SNew(SPositiveActionButton)
			.Text(LOCTEXT("AddConstraint", "Add Constraint"))
			.IsEnabled(this, &SConstraintCreationForm::CanCreateConstraint)
			.ToolTip(CreateToolTip(
				TAttribute<FText>(this, &SConstraintCreationForm::GetCreateConstraintTooltip),
				FControlRigConstraintsCommands::Get().CreateConstraint))
			.OnClicked(this, &SConstraintCreationForm::OnCreateConstraintClicked)
		];
}

void SConstraintCreationForm::SetUpDetailsViews()
{
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = false;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bShowScrollBar = false;

	MainDetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	OptionsDetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);

	// Display each per-axis filter as a single row of X / Y / Z checkboxes instead of the default expandable struct.
	// Instanced so it only affects this view, leaving any other panel displaying FFilterOptionPerAxis untouched.
	OptionsDetailsView->RegisterInstancedCustomPropertyTypeLayout(
		FFilterOptionPerAxis::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FFilterOptionPerAxisDetailsCustomization::MakeInstance)
		);

	// Replace the default struct layout of the parent FControlRig_Constrainable member with a single target picker.
	// Instanced so it only affects this view, leaving any other panel displaying FControlRig_Constrainable untouched.
	MainDetailsView->RegisterInstancedCustomPropertyTypeLayout(
		FControlRig_Constrainable::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FConstrainableDetailsCustomization::MakeInstance, ActorPickingViewModel.ToSharedRef())
		);

	// Replace the default layout of the child FControlRig_ConstrainableArray member with a multi target picker.
	MainDetailsView->RegisterInstancedCustomPropertyTypeLayout(
		FControlRig_ConstrainableArray::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FConstrainableArrayDetailsCustomization::MakeInstance, ActorPickingViewModel.ToSharedRef())
		);

	// Replace the constraint Type enum drop-down with a single row of icon buttons (one per constraint type), and inject
	// the auto mode buttons driven by the auto mode view model.
	MainDetailsView->RegisterInstancedCustomPropertyLayout(
		UControlRig_ConstraintCreationMainOptionsObject::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FConstraintCreationOptionsCustomization::MakeInstance, ViewModel.ToSharedRef(), AutoModeViewModel.ToSharedRef())
		);

	// Flatten the constraint's per-property categories (Offset, Axis Filter, ...) into a single "Constraint Options" category. 
	RegisterConstraintTypeCustomizations();
	
	MainDetailsView->SetObject(ViewModel->GetConstraintCreationOptions());
	RefreshConstraintOptions();
}

void SConstraintCreationForm::RegisterConstraintTypeCustomizations() const
{
	for (UTickableTransformConstraint* Constraint : FConstraintInfo::GetConfigurableConstraints())
	{
		OptionsDetailsView->RegisterInstancedCustomPropertyLayout(
			Constraint->GetClass(),
			FOnGetDetailCustomizationInstance::CreateStatic(&FFlattenedConstraintDetailCustomization::MakeInstance, DetailsViewModel.ToSharedRef())
		);
	}
}

void SConstraintCreationForm::RefreshConstraintOptions() const
{
	// Incompatible selections show the explanatory message instead, so avoid multi-editing objects of different classes.
	if (DetailsViewModel->HasCompatibleEditedObjects())
	{
		OptionsDetailsView->SetObjects(DetailsViewModel->GetDetailsViewObjects());
	}
	else
	{
		OptionsDetailsView->SetObjects(TArray<UObject*>());
	}
}

FReply SConstraintCreationForm::OnCreateConstraintClicked() const
{
	if (ViewModel->AreChildrenSet())
	{
		// Children already set: create a constraint per child straight from the configured options.
		ViewModel->CreateConstraintFromChildren();
	}
	else
	{
		// No child yet: let the user pick one in the viewport. OnChildPicked creates the constraint once a child is picked.
		ChildPickerWorkflow->BeginActorPicking();
	}

	return FReply::Handled();
}

bool SConstraintCreationForm::CanCreateConstraint() const
{
	return ViewModel->IsParentSet();
}

FText SConstraintCreationForm::GetCreateConstraintTooltip() const
{
	if (!ViewModel->IsParentSet())
	{
		return LOCTEXT("AddConstraint_NoParent_Tooltip", "Select a parent first.");
	}

	if (ViewModel->AreChildrenSet())
	{
		return FText::Format(
			LOCTEXT("AddConstraint_FromChildren_Tooltip", "Add constraints from '{0}' to '{1}'."),
			ViewModel->GetChildLabel(),
			ViewModel->GetParentLabel());
	}

	return FText::Format(
		LOCTEXT("AddConstraint_PickChild_Tooltip", "Pick a child in the viewport to constrain to '{0}'."),
		ViewModel->GetParentLabel());
}

void SConstraintCreationForm::OnChildPicked(const FConstrainable& InChild) const
{
	if (ViewModel->CanConstraint(InChild))
	{
		ViewModel->CreateConstraint(InChild);
	}
}
}

#undef LOCTEXT_NAMESPACE
