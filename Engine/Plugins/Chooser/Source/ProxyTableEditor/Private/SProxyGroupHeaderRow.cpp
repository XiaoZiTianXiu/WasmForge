// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SProxyGroupHeaderRow.h"

#include "ProxyTable.h"
#include "ProxyTableEditor.h"
#include "ScopedTransaction.h"
#include "SProxyRowHandle.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"

#define LOCTEXT_NAMESPACE "ProxyTableEditor"

namespace UE::ProxyTableEditor
{

void SProxyGroupHeaderRow::Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTableView)
{
	Row = InArgs._Entry;
	Editor = InArgs._Editor;

	STableRow<TSharedPtr<FProxyTableEditor::FProxyTableRow>>::Construct(
		STableRow<TSharedPtr<FProxyTableEditor::FProxyTableRow>>::FArguments()
		.Content()
		[
			SNew(SOverlay)
			+ SOverlay::Slot().Padding(0.0f)
			[
				SNew(SColorBlock)
				.Color(FLinearColor(0.3f, 0.5f, 0.8f, 0.15f))
				.Size(FVector2D::ZeroVector)
				.Visibility(EVisibility::HitTestInvisible)
			]
			+ SOverlay::Slot()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
				[
					SNew(SProxyRowHandle)
					.Editor(Editor)
					.Row(Row)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0)
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "NoBorder")
					.ContentPadding(FMargin(2))
					.OnClicked_Lambda([this]() -> FReply
					{
						ToggleExpansion();
						return FReply::Handled();
					})
					[
						SNew(SImage)
						.Image_Lambda([this]()
						{
							return FAppStyle::Get().GetBrush(IsItemExpanded() ? "TreeArrow_Expanded" : "TreeArrow_Collapsed");
						})
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
				[
					SAssignNew(InlineTextBlock, SInlineEditableTextBlock)
					.Text_Lambda([this]() { return FText::FromString(Row->GroupName); })
					.Font(FAppStyle::Get().GetFontStyle("NormalFontBold"))
					.OnTextCommitted_Lambda([this](const FText& NewText, ETextCommit::Type)
					{
						Editor->RenameGroup(Row->GroupIndex, NewText.ToString());
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						return FText::Format(LOCTEXT("GroupCount", "({0})"), FText::AsNumber(Row->Children.Num()));
					})
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
			+ SOverlay::Slot().VAlign(VAlign_Top)
			[
				SNew(SSeparator).SeparatorImage(FCoreStyle::Get().GetBrush("FocusRectangle"))
				.Visibility_Lambda([this]() { return bDragActive && bDropAbove ? EVisibility::Visible : EVisibility::Hidden; })
			]
			+ SOverlay::Slot().VAlign(VAlign_Bottom)
			[
				SNew(SSeparator).SeparatorImage(FCoreStyle::Get().GetBrush("FocusRectangle"))
				.Visibility_Lambda([this]() { return bDragActive && !bDropAbove ? EVisibility::Visible : EVisibility::Hidden; })
			]
		],
		OwnerTableView
	);

	// Hide the default STableRow expander arrow — we placed a custom one after the drag handle.
	SetExpanderArrowVisibility(EVisibility::Collapsed);

	// Store reference for F2 rename, keyed by stable GroupId.
	Editor->GroupNameWidgets.Add(Row->GroupId, InlineTextBlock);
}

void SProxyGroupHeaderRow::EnterRenameMode()
{
	if (InlineTextBlock.IsValid())
	{
		InlineTextBlock->EnterEditingMode();
	}
}

FReply SProxyGroupHeaderRow::OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	// If the double-click lands on the group name text, enter rename mode instead of toggling expansion.
	if (InlineTextBlock.IsValid())
	{
		const FGeometry TextGeometry = InlineTextBlock->GetCachedGeometry();
		if (TextGeometry.IsUnderLocation(InMouseEvent.GetScreenSpacePosition()))
		{
			InlineTextBlock->EnterEditingMode();
			return FReply::Handled();
		}
	}

	// Anywhere else on the row: fall through to the default expansion toggle.
	return STableRow<TSharedPtr<FProxyTableEditor::FProxyTableRow>>::OnMouseButtonDoubleClick(InMyGeometry, InMouseEvent);
}

// Drop handling — accepts row drags to add rows to this group, and group drags to reorder groups.
void SProxyGroupHeaderRow::OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (DragDropEvent.GetOperationAs<FProxyRowDragDropOp>().IsValid())
	{
		bDragActive = true;
		const float CenterY = MyGeometry.AbsolutePosition.Y + MyGeometry.Size.Y * 0.5f;
		bDropAbove = DragDropEvent.GetScreenSpacePosition().Y < CenterY;
	}
}

void SProxyGroupHeaderRow::OnDragLeave(const FDragDropEvent& DragDropEvent)
{
	bDragActive = false;
	bDropAbove = false;
}

FReply SProxyGroupHeaderRow::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (DragDropEvent.GetOperationAs<FProxyRowDragDropOp>().IsValid())
	{
		const float CenterY = MyGeometry.AbsolutePosition.Y + MyGeometry.Size.Y * 0.5f;
		bDropAbove = DragDropEvent.GetScreenSpacePosition().Y < CenterY;
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SProxyGroupHeaderRow::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	const bool bWasDropAbove = bDropAbove;
	bDragActive = false;
	bDropAbove = false;
	TSharedPtr<FProxyRowDragDropOp> Operation = DragDropEvent.GetOperationAs<FProxyRowDragDropOp>();
	if (!Operation.IsValid())
	{
		return FReply::Unhandled();
	}

	UProxyTable* TargetTable = Editor->GetProxyTable();
	if (!TargetTable)
	{
		return FReply::Unhandled();
	}

	// Handle group reorder drag.
	if (Operation->bIsGroupDrag)
	{
		if (!TargetTable->Groups.IsValidIndex(Operation->SourceGroupIndex))
		{
			return FReply::Unhandled();
		}

		const int32 TargetGroupPosition = bWasDropAbove ? Row->GroupIndex : Row->GroupIndex + 1;
		if (TargetGroupPosition == Operation->SourceGroupIndex || TargetGroupPosition == Operation->SourceGroupIndex + 1)
		{
			return FReply::Handled();
		}

		const FScopedTransaction Transaction(LOCTEXT("Reorder Group", "Reorder Group"));
		TargetTable->Modify(true);

		FProxyTableGroup MovedGroup = MoveTemp(TargetTable->Groups[Operation->SourceGroupIndex]);
		TargetTable->Groups.RemoveAt(Operation->SourceGroupIndex);
		int32 AdjustedTarget = TargetGroupPosition;
		if (AdjustedTarget > Operation->SourceGroupIndex)
		{
			AdjustedTarget--;
		}
		AdjustedTarget = FMath::Clamp(AdjustedTarget, 0, TargetTable->Groups.Num());
		TargetTable->Groups.Insert(MoveTemp(MovedGroup), AdjustedTarget);

		TargetTable->PostEditChange();
		Editor->UpdateTableRows(/*bForceRebuild=*/true);
		return FReply::Handled();
	}

	// Handle row drop onto group header — add rows to this group.
	if (Operation->Entries.IsEmpty())
	{
		return FReply::Unhandled();
	}

	UProxyTable* OpSourceTable = Operation->SourceTable.Get();
	if (!OpSourceTable)
	{
		return FReply::Unhandled();
	}

	const FScopedTransaction Transaction(LOCTEXT("Move Rows to Group", "Move Rows to Group"));
	TargetTable->Modify(true);

	if (OpSourceTable == TargetTable)
	{
		// Same-table: move entries, then update group membership.
		TArray<FGuid> MovedGuids;
		MovedGuids.Reserve(Operation->Entries.Num());
		for (const FProxyEntry& Entry : Operation->Entries)
		{
			MovedGuids.Add(Entry.GetGuid());
		}

		// Remove and re-insert entries at end.
		TArray<int32> SortedDescending = Operation->SourceRowIndices;
		SortedDescending.Sort([](int32 A, int32 B) { return A > B; });
		for (int32 SourceIndex : SortedDescending)
		{
			if (TargetTable->Entries.IsValidIndex(SourceIndex))
			{
				TargetTable->Entries.RemoveAt(SourceIndex);
			}
		}
		const int32 InsertAt = TargetTable->Entries.Num();
		TargetTable->Entries.Insert(Operation->Entries, InsertAt);

		Editor->MoveRowsToGroup(MovedGuids, Row->GroupIndex, 0);
	}
	else
	{
		// Cross-table: insert entries and add to group.
		const int32 InsertAt = TargetTable->Entries.Num();
		TargetTable->Entries.Insert(Operation->Entries, InsertAt);

		TArray<FGuid> NewGuids;
		NewGuids.Reserve(Operation->Entries.Num());
		for (const FProxyEntry& Entry : Operation->Entries)
		{
			NewGuids.Add(Entry.GetGuid());
		}
		Editor->MoveRowsToGroup(NewGuids, Row->GroupIndex, 0);
	}

	TargetTable->PostEditChange();
	Editor->UpdateTableRows(/*bForceRebuild=*/true);

	TArray<FGuid> SelectGuids;
	SelectGuids.Reserve(Operation->Entries.Num());
	for (const FProxyEntry& Entry : Operation->Entries)
	{
		SelectGuids.Add(Entry.GetGuid());
	}
	Editor->SelectByGuids(SelectGuids);
	return FReply::Handled();
}

}

#undef LOCTEXT_NAMESPACE
