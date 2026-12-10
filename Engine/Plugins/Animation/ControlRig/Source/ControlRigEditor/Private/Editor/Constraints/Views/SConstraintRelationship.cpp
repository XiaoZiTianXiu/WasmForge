// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConstraintRelationship.h"

#include "ConstraintsManager.h"
#include "ControlRigEditorStyle.h"
#include "DetailLayoutBuilder.h"
#include "Editor/Constraints/Data/ConstraintInfo.h"
#include "Editor/Constraints/Views/ConstraintLabelUtils.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SConstraintRelationship"

namespace UE::ControlRigEditor
{
void SConstraintRelationship::Construct(const FArguments& InArgs)
{
	Constraint = InArgs._Constraint;
	IsActive = InArgs._IsActive;
	IsSelected = InArgs._IsSelected;

	const int8 Type = InArgs._Constraint ? FConstraintInfo::GetType(InArgs._Constraint->GetClass()) : 0;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(this, &SConstraintRelationship::GetBackgroundBrush)
		.ToolTipText(this, &SConstraintRelationship::GetToolTipText)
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
				.Image(FConstraintInfo::GetBrush(static_cast<uint8>(Type)))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]

			// Child (constrained) label.
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(FMargin(0.f, 2.f))
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(this, &SConstraintRelationship::GetChildLabelText)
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

			// Parent (constraining) label.
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(FMargin(0.f, 2.f, 4.f, 2.f))
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(this, &SConstraintRelationship::GetParentLabelText)
			]
		]
	];
}

const FSlateBrush* SConstraintRelationship::GetBackgroundBrush() const
{
	const FName ActiveSelected("ControlRig.Constraints.RelationshipBackground.Active.Selected");
	const FName ActiveUnselected("ControlRig.Constraints.RelationshipBackground.Active.Unselected");
	const FName InactiveSelected("ControlRig.Constraints.RelationshipBackground.Inactive.Selected");
	const FName InactiveUnselected("ControlRig.Constraints.RelationshipBackground.Inactive.Unselected");

	const bool bIsSelected = IsSelected.Get(false);

	FName BrushName;
	if (IsActive.Get(false))
	{
		BrushName = bIsSelected ? ActiveSelected : ActiveUnselected;
	}
	else
	{
		BrushName = bIsSelected ? InactiveSelected : InactiveUnselected;
	}

	return FControlRigEditorStyle::Get().GetBrush(BrushName);
}

FText SConstraintRelationship::GetToolTipText() const
{
	const UTickableConstraint* ConstraintPin = Constraint.Get();
	if (!ConstraintPin)
	{
		return FText::GetEmpty();
	}

	const FText ChildLabel = FText::FromString(ConstraintLabelUtils::GetChildLabel(ConstraintPin));
	const FText ParentLabel = FText::FromString(ConstraintLabelUtils::GetParentLabel(ConstraintPin));

	const FText StateText = IsActive.Get(false)
		? LOCTEXT("Active", "Constraint is active.")
		: LOCTEXT("Inactive", "Constraint is inactive.");

	return FText::Format(
		LOCTEXT("ToolTipFormat", "{0} (child) is constrained to {1} (parent).\n{2}"),
		ChildLabel, ParentLabel, StateText);
}

FText SConstraintRelationship::GetChildLabelText() const
{
	return FText::FromString(ConstraintLabelUtils::GetChildLabel(Constraint.Get()));
}

FText SConstraintRelationship::GetParentLabelText() const
{
	return FText::FromString(ConstraintLabelUtils::GetParentLabel(Constraint.Get()));
}
}

#undef LOCTEXT_NAMESPACE
