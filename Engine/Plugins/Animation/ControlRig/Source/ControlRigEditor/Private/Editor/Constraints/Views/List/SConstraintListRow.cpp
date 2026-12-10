// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConstraintListRow.h"

#include "ControlRigEditorStyle.h"
#include "SClickableConstraintRelationship.h"
#include "SConstraintKeyStatus.h"
#include "SConstraintListRowHandle.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "SConstraintListRow"

namespace UE::ControlRigEditor
{
TSharedRef<FConstraintListItemDragDropOp> FConstraintListItemDragDropOp::New(const TSharedPtr<FConstraintListItem>& InItem)
{
	TSharedRef<FConstraintListItemDragDropOp> Operation = MakeShared<FConstraintListItemDragDropOp>();
	Operation->Item = InItem;
	Operation->CurrentHoverText = InItem.IsValid() ? FText::FromString(InItem->GetLabel()) : FText::GetEmpty();
	Operation->SetupDefaults();
	// Show a closed grab hand for the duration of the drag; the cursor resets automatically when the op is destroyed.
	Operation->MouseCursor = EMouseCursor::GrabHandClosed;
	Operation->Construct();
	return Operation;
}

void SConstraintListRow::Construct(
	const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTable,
	const TSharedPtr<FConstraintListItem>& InItem, const TSharedPtr<FConstraintsListViewModel>& InViewModel,
	const TSharedPtr<FConstraintsViewportSelectionViewModel>& InViewportSelectionViewModel
	)
{
	Item = InItem;
	ViewModel = InViewModel;
	ViewportSelectionViewModel = InViewportSelectionViewModel;
	IsSelected = InArgs._IsSelected;
	OnDeleteItem = InArgs._OnDeleteItem;

	STableRow::Construct(
		STableRow::FArguments()
		.Style(&FControlRigEditorStyle::Get(), "ControlRig.Constraints.TableRow")
		.OnCanAcceptDrop(InArgs._OnCanAcceptDrop)
		.OnAcceptDrop(InArgs._OnAcceptDrop)
		.Content()
		[
			SNew(SBox)
			.Padding(2.f)
			[
				MakeRowContent(InArgs)
			]
		],
		InOwnerTable);
}

TSharedRef<SWidget> SConstraintListRow::MakeRowContent(const FArguments& InArgs)
{
	return SNew(SBorder)
	.BorderImage(this, &SConstraintListRow::GetRowBackgroundBrush)
	.Padding(FMargin(4.f, 2.f))
	[
		SNew(SHorizontalBox)

		// Drag handle for reordering.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.HAlign(HAlign_Left)
		.Padding(FMargin(0.f, 0.f, 4.f, 0.f))
		[
			SNew(SConstraintListRowHandle, Item)
		]

		// Constraint relationship: type icon and "Child -> Parent" labels.
		// Absorbs whatever the buttons leave over, so it is the part that gives way on a narrow row.
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		.HAlign(HAlign_Left)
		.Padding(2.f)
		[
			SNew(SClickableConstraintRelationship, Item, ViewportSelectionViewModel)
			.IsSelected(IsSelected)
		]

		// Key / delete buttons. Sized to their content and laid out last, so they stay at the right end of the
		// row and remain reachable no matter how narrow the list gets.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(8.f, 0.f, 0.f, 0.f))
		[
			CreateButtonArea(InArgs)
		]
	];
}

TSharedRef<SWidget> SConstraintListRow::CreateButtonArea(const FArguments& InArgs)
{
	return SNew(SHorizontalBox)

		+SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(2.f)
		[
			SNew(SConstraintKeyStatus, Item, ViewModel)
		]
		
		+SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(2.f)
		[
			SNew(SButton)
			.ButtonStyle(&FControlRigEditorStyle::Get().GetWidgetStyle<FButtonStyle>("ControlRig.Constraints.IconButton"))
			.ContentPadding(FControlRigEditorStyle::Get().GetFloat("ControlRig.Constraints.IconButtonPadding"))
			.ToolTipText(LOCTEXT("DeleteConstraint_Tooltip", "Delete this constraint."))
			.OnClicked(this, &SConstraintListRow::OnDeleteClicked)
			.IsFocusable(false)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Icons.Delete"))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
		];
}

const FSlateBrush* SConstraintListRow::GetRowBackgroundBrush() const
{
	// Selected rows get a primary (blue) outline; everything else uses the default gray outline.
	const FName SelectedBrush("ControlRig.Constraints.RowBackground.Selected");
	const FName DefaultBrush("ControlRig.Constraints.RowBackground");
	return FControlRigEditorStyle::Get().GetBrush(IsItemSelected() ? SelectedBrush : DefaultBrush);
}

FReply SConstraintListRow::OnDeleteClicked()
{
	OnDeleteItem.ExecuteIfBound(Item);
	return FReply::Handled();
}

}

#undef LOCTEXT_NAMESPACE