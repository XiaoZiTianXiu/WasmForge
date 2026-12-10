// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConstraintsEdition.h"

#include "ControlRigEditorStyle.h"
#include "Creation/SConstraintCreationForm.h"
#include "Editor/Constraints/Commands/CommandTooltipUtils.h"
#include "Editor/Constraints/Commands/ControlRigConstraintsCommands.h"
#include "Editor/Constraints/ViewModels/ConstraintsViewModels.h"
#include "Editor/Constraints/ViewModels/List/ConstraintsListViewModel.h"
#include "Editor/Constraints/ViewModels/Visualization/ConstraintsVisualizationInteropViewModel.h"
#include "Editor/Constraints/Views/List/SConstraintList.h"
#include "EditMode/ControlRigEditModeSettings.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SConstraintsEdition"

namespace UE::ControlRigEditor::ConstraintsEditionDetail
{
static FText GetVisualizationToggleToolTipText(const TSharedRef<FConstraintsVisualizationInteropViewModel>& InViewModel)
{
	return InViewModel->IsVisualizationEnabled()
		? LOCTEXT("VisualizationOnTooltip", "Constraint visualization is on. Click to stop drawing the constraints in the viewport.")
		: LOCTEXT("VisualizationOffTooltip", "Constraint visualization is off. Click to draw the constraints in the viewport.");
}

static TSharedRef<SWidget> MakeVisualizationToggleButton(const TSharedRef<FConstraintsVisualizationInteropViewModel>& InViewModel)
{
	const TAttribute<FText> ToolTipText = TAttribute<FText>::CreateLambda(
		[InViewModel]{ return GetVisualizationToggleToolTipText(InViewModel); });

	return SNew(SBox)
		.WidthOverride(16.f)
		.HeightOverride(16.f)
		[
			SNew(SCheckBox)
			.Style(&FControlRigEditorStyle::Get().GetWidgetStyle<FCheckBoxStyle>("ControlRig.Constraints.VisualizationToggle"))
			.ToolTip(CreateToolTip(ToolTipText, FControlRigConstraintsCommands::Get().ToggleConstraintsVisualization))
			.IsChecked_Lambda([InViewModel]
			{
				return InViewModel->IsVisualizationEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged_Lambda([InViewModel](ECheckBoxState InState)
			{
				InViewModel->SetVisualizationEnabled(InState == ECheckBoxState::Checked);
			})
		];
}

static TSharedRef<SWidget> MakeVisualizationSettingsButton(const TSharedRef<FConstraintsVisualizationInteropViewModel>& InViewModel)
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ContentPadding(0.f)
		.IsFocusable(false)
		.ToolTipText(LOCTEXT("VisualizationSettingsTooltip", "Open the Control Rig Edit Mode settings to configure the constraint visualization."))
		.OnClicked_Lambda([InViewModel]
		{
			InViewModel->OpenVisualizationSettings();
			return FReply::Handled();
		})
		[
			SNew(SImage)
			.Image(FAppStyle::GetBrush("Icons.Settings"))
			.ColorAndOpacity(FSlateColor::UseForeground())
		];
}

static TSharedRef<SWidget> MakeActiveConstraintsHeader(const TSharedRef<FConstraintsVisualizationInteropViewModel>& InViewModel)
{
	return SNew(SHorizontalBox)

		+SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ActiveConstraints", "Active Constraints"))
			.Font(FAppStyle::Get().GetFontStyle("ExpandableArea.TitleFont"))
		]

		+SHorizontalBox::Slot()
		.FillWidth(1.f)
		[
			SNew(SSpacer)
		]

		+SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 2.f, 0.f, 2.f)
		[
			MakeVisualizationToggleButton(InViewModel)
		]

		+SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 2.f, 4.f, 2.f)
		[
			MakeVisualizationSettingsButton(InViewModel)
		];
}
}

namespace UE::ControlRigEditor
{
void SConstraintsEdition::Construct(const FArguments& InArgs, const FConstraintsViewModels& InViewModels)
{
	ListViewModel = InViewModels.ListViewModel;
	ListViewModel->OnListChanged().AddSP(this, &SConstraintsEdition::OnListChanged);
	bHadAnyConstraints = ListViewModel->HasAnyConstraints();

	ChildSlot
	[
		SNew(SSplitter)
		.Orientation(Orient_Vertical)
		// Each drag only updates the settings in memory; flushing them once the drag ends spares an ini write per frame.
		.OnSplitterFinishedResizing_Lambda([]{ UControlRigEditModeSettings::Get()->SaveConfig(); })

		// The slot proportions live in the edit mode settings so the panes come back the way the user left them.
		// Handling OnSlotResized ourselves keeps the settings the single source of truth: a splitter whose slot has a
		// resize handler stops writing the dragged size back into the slot, so the value attribute below stays in charge.
		+SSplitter::Slot()
		.Value_Lambda([]
		{
			return UControlRigEditModeSettings::Get()->LastUIStates.ConstraintsEditionState.ConstraintListHeightFraction;
		})
		.OnSlotResized_Lambda([](float InFraction)
		{
			UControlRigEditModeSettings::Get()->LastUIStates.ConstraintsEditionState.ConstraintListHeightFraction = InFraction;
		})
		.SizeRule_Lambda([this](){ return ListArea->IsExpanded() ? SSplitter::ESizeRule::FractionOfParent : SSplitter::ESizeRule::SizeToContent; })
		[
			SAssignNew(ListArea, SExpandableArea)
			.AreaTitle(LOCTEXT("ActiveConstraints", "Active Constraints"))
			.InitiallyCollapsed(!bHadAnyConstraints)
			.BorderImage(FAppStyle::Get().GetBrush("DetailsView.CategoryTop"))
			.HeaderContent()
			[
				ConstraintsEditionDetail::MakeActiveConstraintsHeader(InViewModels.VisualizationInteropViewModel)
			]
			.BodyContent()
			[
				SNew(SBox)
				.Padding(4.f)
				[
					SNew(SConstraintList, InViewModels.ListViewModel, InViewModels.DetailsViewModel, InViewModels.BakeViewModel, InViewModels.ViewportSelectionViewModel)
					.OnRequestShow(this, &SConstraintsEdition::OnRequestShowListArea)
				]
			]
		]

		+SSplitter::Slot()
		.Value_Lambda([]
		{
			return UControlRigEditModeSettings::Get()->LastUIStates.ConstraintsEditionState.CreationFormHeightFraction;
		})
		.OnSlotResized_Lambda([](float InFraction)
		{
			UControlRigEditModeSettings::Get()->LastUIStates.ConstraintsEditionState.CreationFormHeightFraction = InFraction;
		})
		[
			SNew(SConstraintCreationForm, InViewModels.CreationViewModel, InViewModels.AutoModeViewModel, InViewModels.ActorPickingViewModel, InViewModels.DetailsViewModel)
		]
	];
}

void SConstraintsEdition::OnRequestShowListArea() const
{
	if (!ListArea->IsExpanded())
	{
		ListArea->SetExpanded(true);
	}
}

void SConstraintsEdition::OnListChanged()
{
	const bool bHasAnyConstraints = ListViewModel->HasAnyConstraints();
	if (bHasAnyConstraints != bHadAnyConstraints)
	{
		bHadAnyConstraints = bHasAnyConstraints;
		ListArea->SetExpanded(bHasAnyConstraints);
	}
}
}

#undef LOCTEXT_NAMESPACE
