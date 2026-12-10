// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SClickableConstraintRelationship.h"

#include "ControlRigEditorStyle.h"
#include "DetailLayoutBuilder.h"
#include "Editor/Constraints/Data/ConstraintInfo.h"
#include "Editor/Constraints/ViewModels/Viewport/ConstraintsViewportSelectionViewModel.h"
#include "Editor/Constraints/Views/SClickableLabel.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "SClickableConstraintRelationship"

namespace UE::ControlRigEditor
{
void SClickableConstraintRelationship::Construct(const FArguments& InArgs, const TSharedPtr<FConstraintListItem>& InItem, const TSharedPtr<FConstraintsViewportSelectionViewModel>& InViewportSelectionViewModel)
{
	Item = InItem;
	ViewportSelectionViewModel = InViewportSelectionViewModel;
	IsSelected = InArgs._IsSelected;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(this, &SClickableConstraintRelationship::GetBackgroundBrush)
		.ToolTipText(this, &SClickableConstraintRelationship::GetToolTipText)
		[
			SNew(SHorizontalBox)

			// Constraint type icon.
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(FMargin(8.f, 2.f, 3.f, 2.f))
			[
				SNew(SImage)
				.Image(FConstraintInfo::GetBrush(static_cast<uint8>(Item->Type)))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]

			// Child (constrained) label. Clicking it selects the child actor in the viewport.
			// Both labels give way on a narrow row, shrinking in proportion to their length so the longer name is the
			// first to be ellipsized; the icon and arrow always keep their size.
			+ SHorizontalBox::Slot()
			.FillContentWidth(0.f, 1.f)
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(FMargin(0.f, 2.f))
			[
				SNew(SClickableLabel)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(this, &SClickableConstraintRelationship::GetChildLabelText)
				.ToolTipText(this, &SClickableConstraintRelationship::GetChildLabelTooltip)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.OnClicked(FSimpleDelegate::CreateSP(this, &SClickableConstraintRelationship::SelectChildInViewport))
			]

			// Arrow pointing from the child to its parent.
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(FMargin(4.f, 2.f))
			[
				SNew(SImage)
				.Image(FControlRigEditorStyle::Get().GetBrush("ControlRig.Constraints.ChildToParent"))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]

			// Parent (constraining) label. Clicking it selects the parent actor in the viewport.
			+ SHorizontalBox::Slot()
			.FillContentWidth(0.f, 1.f)
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(FMargin(0.f, 2.f, 4.f, 2.f))
			[
				SNew(SClickableLabel)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(this, &SClickableConstraintRelationship::GetParentLabelText)
				.ToolTipText(this, &SClickableConstraintRelationship::GetParentLabelTooltip)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.OnClicked(FSimpleDelegate::CreateSP(this, &SClickableConstraintRelationship::SelectParentInViewport))
			]
		]
	];
}

const FSlateBrush* SClickableConstraintRelationship::GetBackgroundBrush() const
{
	const FName ActiveSelected("ControlRig.Constraints.RelationshipBackground.Active.Selected");
	const FName ActiveUnselected("ControlRig.Constraints.RelationshipBackground.Active.Unselected");
	const FName InactiveSelected("ControlRig.Constraints.RelationshipBackground.Inactive.Selected");
	const FName InactiveUnselected("ControlRig.Constraints.RelationshipBackground.Inactive.Unselected");

	const bool bIsSelected = IsSelected.Get(false);

	FName BrushName;
	if (Item->IsActive())
	{
		BrushName = bIsSelected ? ActiveSelected : ActiveUnselected;
	}
	else
	{
		BrushName = bIsSelected ? InactiveSelected : InactiveUnselected;
	}

	return FControlRigEditorStyle::Get().GetBrush(BrushName);
}

FText SClickableConstraintRelationship::GetToolTipText() const
{
	if (!Item.IsValid())
	{
		return FText::GetEmpty();
	}

	const FText ChildLabel = FText::FromString(Item->GetChildLabel());
	const FText ParentLabel = FText::FromString(Item->GetParentLabel());

	const FText StateText = Item->IsActive()
		? LOCTEXT("Active", "Constraint is active.")
		: LOCTEXT("Inactive", "Constraint is inactive.");

	return FText::Format(
		LOCTEXT("ToolTipFormat", "{0} (child) is constrained to {1} (parent).\n{2}"),
		ChildLabel, ParentLabel, StateText);
}

FText SClickableConstraintRelationship::GetChildLabelText() const
{
	return Item.IsValid() ? FText::FromString(Item->GetChildLabel()) : FText::GetEmpty();
}

FText SClickableConstraintRelationship::GetParentLabelText() const
{
	return Item.IsValid() ? FText::FromString(Item->GetParentLabel()) : FText::GetEmpty();
}

FText SClickableConstraintRelationship::GetChildLabelTooltip() const
{
	return FText::Format(LOCTEXT("SelectLabelTooltip", "Select {0}.\nHold shift to add to selection."), GetChildLabelText());
}

FText SClickableConstraintRelationship::GetParentLabelTooltip() const
{
	return FText::Format(LOCTEXT("SelectLabelTooltip", "Select {0}.\nHold shift to add to selection."), GetParentLabelText());
}

void SClickableConstraintRelationship::SelectChildInViewport() const
{
	if (Item.IsValid() && ViewportSelectionViewModel.IsValid())
	{
		// Shift adds to the current selection, mirroring shift-clicking in the viewport.
		const bool bAddToSelection = FSlateApplication::Get().GetModifierKeys().IsShiftDown();
		ViewportSelectionViewModel->SelectChildInViewport(Item->Constraint.Get(), bAddToSelection);
	}
}

void SClickableConstraintRelationship::SelectParentInViewport() const
{
	if (Item.IsValid() && ViewportSelectionViewModel.IsValid())
	{
		// Shift adds to the current selection, mirroring shift-clicking in the viewport.
		const bool bAddToSelection = FSlateApplication::Get().GetModifierKeys().IsShiftDown();
		ViewportSelectionViewModel->SelectParentInViewport(Item->Constraint.Get(), bAddToSelection);
	}
}
}

#undef LOCTEXT_NAMESPACE
