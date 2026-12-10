// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SProxyTableRow.h"

#include "Chooser.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "IObjectChooser.h"
#include "ObjectChooserWidgetFactories.h"
#include "ObjectChooser_Asset.h"
#include "PropertyCustomizationHelpers.h"
#include "ProxyAsset.h"
#include "ProxyTable.h"
#include "ProxyTableEditor.h"
#include "ScopedTransaction.h"
#include "SProxyRowHandle.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SSeparator.h"

#define LOCTEXT_NAMESPACE "ProxyTableEditor"

namespace UE::ProxyTableEditor
{

void SProxyTableRow::Construct(const FArguments& Args, const TSharedRef<STableViewBase>& OwnerTableView)
{
	Row = Args._Entry;
	Editor = Args._Editor;

	SMultiColumnTableRow<TSharedPtr<FProxyTableEditor::FProxyTableRow>>::Construct(
		FSuperRowType::FArguments(),
		OwnerTableView
	);
}

// Wraps a cell with a consistent minimum height (so the row pitch doesn't jump when the
// underlying Value widget switches between its read-only and editable variants on override
// toggle) and a translucent green tint background on InheritedOverridden rows.
//
// Hit-test-invisible so clicks pass through to the underlying widget. SColorBlock's Size
// is forced to zero so it contributes no desired height — only the SBox's MinDesiredHeight
// drives the row pitch.
TSharedRef<SWidget> SProxyTableRow::WrapWithOverrideTint(TSharedRef<SWidget> CellContent) const
{
	const bool bIsOverridden = Row.IsValid() && Row->Kind == FProxyTableEditor::ERowKind::InheritedOverridden;
	return SNew(SBox)
		.MinDesiredHeight(28.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot().Padding(0.0f)
			[
				SNew(SColorBlock)
				.Color(bIsOverridden
					? FLinearColor(0.05f, 0.9f, 0.0f, 0.28f)
					: FLinearColor::Transparent)
				.Size(FVector2D::ZeroVector)
				.Visibility(EVisibility::HitTestInvisible)
			]
			+ SOverlay::Slot().Padding(0.0f)
			[
				CellContent
			]
		];
}

TSharedRef<SWidget> SProxyTableRow::GenerateHandleColumnWidget()
{
	return WrapWithOverrideTint(SNew(SProxyRowHandle).Row(Row).Editor(Editor));
}

TSharedRef<SWidget> SProxyTableRow::GenerateOverrideColumnWidget()
{
	return WrapWithOverrideTint(
		SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0.0f)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ContentPadding(FMargin(2))
			.Visibility_Lambda([this]()
			{
				return (Row.IsValid()
					&& (Row->Kind == FProxyTableEditor::ERowKind::InheritedReadOnly
					 || Row->Kind == FProxyTableEditor::ERowKind::InheritedOverridden))
					? EVisibility::Visible
					: EVisibility::Collapsed;
			})
			.ToolTipText_Lambda([this]()
			{
				return Row.IsValid() && Row->Kind == FProxyTableEditor::ERowKind::InheritedOverridden
					? LOCTEXT("RemoveOverrideTooltip", "Revert this row to its inherited value.")
					: LOCTEXT("OverrideTooltip", "Override this inherited row for local editing. The row stays in place — only its edit state changes.");
			})
			.OnClicked_Lambda([this]() -> FReply
			{
				if (!Row.IsValid())
				{
					return FReply::Handled();
				}
				// If the clicked row isn't already in the multi-selection, narrow selection
				// to just it before acting — matches "click a button to apply this here" muscle memory.
				if (!Editor->IsRowSelected(Row))
				{
					Editor->SelectRow(Row);
				}
				if (Row->Kind == FProxyTableEditor::ERowKind::InheritedReadOnly)
				{
					Editor->OverrideSelectedRows();
				}
				else if (Row->Kind == FProxyTableEditor::ERowKind::InheritedOverridden)
				{
					Editor->RemoveOverrideOnSelectedRows();
				}
				return FReply::Handled();
			})
			.Content()
			[
				SNew(SImage)
				.Image_Lambda([this]()
				{
					return Row.IsValid() && Row->Kind == FProxyTableEditor::ERowKind::InheritedOverridden
						? FAppStyle::Get().GetBrush("Icons.X")
						: FAppStyle::Get().GetBrush("Icons.Plus");
				})
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
		]);
}

TSharedRef<SWidget> SProxyTableRow::GenerateValueColumnWidget()
{
	UProxyTable* PT = Row->ProxyTable.Get();
	if (!PT || !PT->Entries.IsValidIndex(Row->RowIndex))
	{
		return SNullWidget::NullWidget;
	}

	UClass* ObjectType = nullptr;
	if (PT->Entries[Row->RowIndex].Proxy)
	{
		ObjectType = PT->Entries[Row->RowIndex].Proxy->GetOutputObjectType();
	}
	// Value is editable on LocalAddition and InheritedOverridden — read-only only when
	// the row is a pure inherited slot.
	const bool bReadOnly = (Row->Kind == FProxyTableEditor::ERowKind::InheritedReadOnly);
	TSharedPtr<SWidget> ResultWidget = ChooserEditor::FObjectChooserWidgetFactories::CreateWidget( bReadOnly,
		PT, FObjectChooserBase::StaticStruct(),
		PT->Entries[Row->RowIndex].ValueStruct.GetMutableMemory(),
		PT->Entries[Row->RowIndex].ValueStruct.GetScriptStruct(),
		ObjectType,
		FOnStructPicked::CreateLambda([this](const UScriptStruct* ChosenStruct)
		{
			UProxyTable* InnerPT = Row->ProxyTable.Get();
			if (!InnerPT)
			{
				return;
			}
			{
				const FScopedTransaction Transaction(LOCTEXT("Change Value Type", "Change Value Type"));
				InnerPT->Modify(true);
				InnerPT->Entries[Row->RowIndex].ValueStruct.InitializeAs(ChosenStruct);
				InnerPT->PostEditChange();
			}
			ChooserEditor::FObjectChooserWidgetFactories::CreateWidget(false, InnerPT, FObjectChooserBase::StaticStruct(),
					InnerPT->Entries[Row->RowIndex].ValueStruct.GetMutableMemory(),
					InnerPT->Entries[Row->RowIndex].ValueStruct.GetScriptStruct(),
					InnerPT->Entries[Row->RowIndex].Proxy ? InnerPT->Entries[Row->RowIndex].Proxy->GetOutputObjectType() : UObject::StaticClass(),
					FOnStructPicked(), &CacheBorder);
		}),
		&CacheBorder
		);

	if (!ResultWidget.IsValid())
	{
		return SNullWidget::NullWidget;
	}

	return WrapWithOverrideTint(
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			ResultWidget.ToSharedRef()
		]
		+ SOverlay::Slot().Padding(0.0f)
		[
			// Masks the red drag-over border that the inner asset reference widget
			// paints when it doesn't recognize the dragged asset as compatible.
			// Only visible while the cursor is in the "replace" zone of this row.
			SNew(SColorBlock)
			.Color(FLinearColor(0.05f, 0.9f, 0.0f, 0.4f))
			.Size(FVector2D::ZeroVector)
			.Visibility_Lambda([this]() { return bDropOn ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
		]
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SSeparator).SeparatorImage(FCoreStyle::Get().GetBrush("FocusRectangle"))
			.Visibility_Lambda([this]() { return bDragActive && !bDropAbove ? EVisibility::Visible : EVisibility::Hidden; })
		]
		+ SOverlay::Slot().VAlign(VAlign_Top)
		[
			SNew(SSeparator).SeparatorImage(FCoreStyle::Get().GetBrush("FocusRectangle"))
			.Visibility_Lambda([this]() { return bDragActive && bDropAbove ? EVisibility::Visible : EVisibility::Hidden; })
		]);
}

TSharedRef<SWidget> SProxyTableRow::GenerateOldKeyColumnWidget()
{
	// Legacy FName key — only Local Additions can edit it. Overrides carry the
	// inherited identity by design (you Remove Override and add new instead).
	const bool bReadOnly = (Row->Kind != FProxyTableEditor::ERowKind::LocalAddition);
	return WrapWithOverrideTint(SNew(SEditableTextBox)
		.IsEnabled(!bReadOnly)
		.Text_Lambda([this]()
		{
			UProxyTable* PT = Row->ProxyTable.Get();
			return (PT && PT->Entries.Num() > Row->RowIndex) ? FText::FromName(PT->Entries[Row->RowIndex].Key) : FText();
		})
		.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type CommitType)
		{
			UProxyTable* PT = Row->ProxyTable.Get();
			if (PT && PT->Entries.Num() > Row->RowIndex)
			{
				const FScopedTransaction Transaction(LOCTEXT("Edit Proxy Key", "Edit Proxy Key"));
				PT->Modify(true);
				PT->Entries[Row->RowIndex].Key = FName(Text.ToString());
				PT->PostEditChange();
			}
		}));
}

TSharedRef<SWidget> SProxyTableRow::GenerateCommentColumnWidget()
{
	const bool bReadOnly = (Row->Kind == FProxyTableEditor::ERowKind::InheritedReadOnly);
	auto GetCommentText = [this]()
	{
		UProxyTable* PT = Row->ProxyTable.Get();
		return (PT && PT->Entries.IsValidIndex(Row->RowIndex)) ? FText::FromString(PT->Entries[Row->RowIndex].Comment) : FText();
	};

	return WrapWithOverrideTint(SNew(SEditableTextBox)
		.IsEnabled(!bReadOnly)
		.Text_Lambda(GetCommentText)
		.ToolTipText_Lambda(GetCommentText)
		.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type CommitType)
		{
			UProxyTable* PT = Row->ProxyTable.Get();
			if (PT && PT->Entries.IsValidIndex(Row->RowIndex))
			{
				const FScopedTransaction Transaction(LOCTEXT("EditProxyComment", "Edit Proxy Comment"));
				PT->Modify(true);
				PT->Entries[Row->RowIndex].Comment = Text.ToString();
				PT->PostEditChange();
			}
		}));
}

TSharedRef<SWidget> SProxyTableRow::GenerateKeyColumnWidget()
{
	// Proxy is the identity of the entry — locked on both InheritedReadOnly and
	// InheritedOverridden. Changing it on an override would silently re-classify the
	// row as a Local Addition; user must Remove Override first.
	const bool bReadOnly = (Row->Kind != FProxyTableEditor::ERowKind::LocalAddition);
	return WrapWithOverrideTint(SNew(SObjectPropertyEntryBox).IsEnabled(!bReadOnly)
		.AllowedClass(UProxyAsset::StaticClass())
		.ObjectPath_Lambda([this]()
		{
			UProxyTable* PT = Row->ProxyTable.Get();
			return (PT && PT->Entries.Num() > Row->RowIndex) ? PT->Entries[Row->RowIndex].Proxy.GetPath() : FString();
		})
		.OnObjectChanged_Lambda([this](const FAssetData& AssetData)
		{
			UProxyTable* PT = Row->ProxyTable.Get();
			if (PT && PT->Entries.Num() > Row->RowIndex)
			{
				const FScopedTransaction Transaction(LOCTEXT("Edit Proxy Asset", "Edit Proxy Asset"));
				PT->Modify(true);
				PT->Entries[Row->RowIndex].Proxy = Cast<UProxyAsset>(AssetData.GetAsset());
				PT->PostEditChange();

				// ideally just need to rebuild the widget for the "Value" to update the UObject type filtering.
				// For now just trigger a full refresh
				Editor->UpdateTableRows();
			}
		}));
}

TSharedRef<SWidget> SProxyTableRow::GenerateWidgetForColumn(const FName& ColumnName)
{
	static FName Handles = "Handles";
	static FName Key = "Key";
	static FName OldKey = "OldKey";
	static FName Value = "Value";
	static FName OverrideCol = "Override";
	static FName CommentCol = "Comment";

	if (Row->RowIndex >= 0)
	{
		if (ColumnName == Handles)
		{
			return GenerateHandleColumnWidget();
		}
		else if (ColumnName == OverrideCol)
		{
			return GenerateOverrideColumnWidget();
		}
		else if (ColumnName == Value)
		{
			return GenerateValueColumnWidget();
		}
		else if (ColumnName == CommentCol)
		{
			return GenerateCommentColumnWidget();
		}
		else if (ColumnName == OldKey)
		{
			return GenerateOldKeyColumnWidget();
		}
		else if (ColumnName == Key)
		{
			return GenerateKeyColumnWidget();
		}
	}
	else if (Row->RowIndex == SpecialIndex_AddRow && ColumnName == Value)
	{
		return SNew(SOverlay)
			+ SOverlay::Slot()
			[
				Editor->GetCreateRowComboButton().ToSharedRef()
			]
			+ SOverlay::Slot().VAlign(VAlign_Top)
			[
				SNew(SSeparator).SeparatorImage(FCoreStyle::Get().GetBrush("FocusRectangle"))
				.Visibility_Lambda([this]() { return bDragActive ? EVisibility::Visible : EVisibility::Hidden; })
			];
	}

	return SNullWidget::NullWidget;
}

void SProxyTableRow::OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (Row->ProxyTable != Editor->GetProxyTable())
	{
		return;
	}
	const bool bIsRowDrag = DragDropEvent.GetOperationAs<FProxyRowDragDropOp>().IsValid();
	const TSharedPtr<FAssetDragDropOp> AssetOperation = DragDropEvent.GetOperationAs<FAssetDragDropOp>();
	const bool bIsAssetDrag = AssetOperation.IsValid() && AssetOperation->GetAssets().Num() > 0;
	if (bIsRowDrag || bIsAssetDrag)
	{
		bDragActive = true;
		bMultiAssetDrag = bIsAssetDrag && AssetOperation->GetAssets().Num() > 1;
		const float CenterY = MyGeometry.AbsolutePosition.Y + MyGeometry.Size.Y * 0.5f;
		bDropAbove = DragDropEvent.GetScreenSpacePosition().Y < CenterY;
	}
}

void SProxyTableRow::OnDragLeave(const FDragDropEvent& DragDropEvent)
{
	bDragActive = false;
	bDropOn = false;
	bMultiAssetDrag = false;
	if (TSharedPtr<FAssetDragDropOp> AssetOperation = DragDropEvent.GetOperationAs<FAssetDragDropOp>())
	{
		AssetOperation->ResetToDefaultToolTip();
	}
}

FReply SProxyTableRow::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (Row->ProxyTable != Editor->GetProxyTable())
	{
		return FReply::Unhandled();
	}
	const bool bIsRowDrag = DragDropEvent.GetOperationAs<FProxyRowDragDropOp>().IsValid();
	const TSharedPtr<FAssetDragDropOp> AssetOperation = DragDropEvent.GetOperationAs<FAssetDragDropOp>();
	const bool bIsAssetDrag = AssetOperation.IsValid() && AssetOperation->GetAssets().Num() > 0;
	if (!bIsRowDrag && !bIsAssetDrag)
	{
		return FReply::Unhandled();
	}

	const float TopY = MyGeometry.AbsolutePosition.Y;
	const float HeightY = MyGeometry.Size.Y;
	const float RelativeY = DragDropEvent.GetScreenSpacePosition().Y - TopY;

	// 3-zone hit-test for asset drags onto a writable data row: top 25% / middle 50% / bottom 25%.
	// Middle zone = "replace" semantics on drop. Row drags still use the 50/50 above/below split.
	// Multi-asset drags cannot replace (a row holds a single value), so the replace zone is
	// disabled and falls back to the 50/50 insert split.
	const bool bRowIsReplaceable = bIsAssetDrag
		&& !bMultiAssetDrag
		&& Row->RowIndex >= 0
		&& (Row->Kind == FProxyTableEditor::ERowKind::LocalAddition
		 || Row->Kind == FProxyTableEditor::ERowKind::InheritedOverridden);

	const bool bInReplaceZone = bIsAssetDrag
		&& Row->RowIndex >= 0
		&& (Row->Kind == FProxyTableEditor::ERowKind::LocalAddition
		 || Row->Kind == FProxyTableEditor::ERowKind::InheritedOverridden)
		&& RelativeY > HeightY * 0.25f && RelativeY < HeightY * 0.75f;

	if (bRowIsReplaceable && bInReplaceZone)
	{
		bDropOn = true;
		bDropAbove = false;
	}
	else
	{
		bDropOn = false;
		bDropAbove = RelativeY < HeightY * 0.5f;
	}

	// Replace the FAssetDragDropOp's default red "prohibited" decorator with a green-OK badge
	// describing the drop semantics. Multi-asset drags in the replace zone get a red badge
	// instead since a row can only hold one value.
	if (bIsAssetDrag)
	{
		if (bMultiAssetDrag && bInReplaceZone)
		{
			AssetOperation->SetToolTip(
				LOCTEXT("DropReplaceBlocked", "Cannot replace — multiple assets selected"),
				FAppStyle::GetBrush("Graph.ConnectorFeedback.Error"));
		}
		else
		{
			const FText Message = bDropOn
				? LOCTEXT("DropReplace", "Replace entry")
				: LOCTEXT("DropInsert", "Insert new entry");
			AssetOperation->SetToolTip(Message, FAppStyle::GetBrush("Graph.ConnectorFeedback.OK"));
		}
	}
	return FReply::Handled();
}

// Handles asset drops from the Asset Browser tab, Content Browser, or anywhere emitting FAssetDragDropOp.
// Two modes depending on where the cursor landed when released:
//  - bWasDropOn → REPLACE the target row's ValueStruct with FAssetChooser{Asset=first dropped asset}.
//                 Any additional assets in the drag are inserted as new rows directly after.
//  - !bWasDropOn → INSERT each dropped asset as a new FProxyEntry at the bDropAbove-resolved position.
// New entries are Local Additions — no Proxy assigned; user wires it in afterward.
FReply SProxyTableRow::HandleAssetDrop(const TSharedPtr<FAssetDragDropOp>& AssetOperation, bool bWasDropOn)
{
	const TArray<FAssetData>& Assets = AssetOperation->GetAssets();
	if (Assets.IsEmpty())
	{
		return FReply::Unhandled();
	}

	// Filter to assets that resolve (drag-drop sometimes carries stale entries).
	TArray<UObject*> ResolvedAssets;
	ResolvedAssets.Reserve(Assets.Num());
	for (const FAssetData& AssetData : Assets)
	{
		if (UObject* DroppedAsset = AssetData.GetAsset())
		{
			ResolvedAssets.Add(DroppedAsset);
		}
	}
	if (ResolvedAssets.IsEmpty())
	{
		return FReply::Unhandled();
	}

	UProxyTable* TargetTable = Editor->GetProxyTable();
	if (!TargetTable)
	{
		return FReply::Unhandled();
	}
	const bool bReplaceTargetRow = bWasDropOn
		&& Row->RowIndex >= 0
		&& TargetTable->Entries.IsValidIndex(Row->RowIndex)
		&& (Row->Kind == FProxyTableEditor::ERowKind::LocalAddition
		 || Row->Kind == FProxyTableEditor::ERowKind::InheritedOverridden);

	const FScopedTransaction Transaction(LOCTEXT("Drop Assets Onto Proxy Table", "Drop Assets Onto Proxy Table"));
	TargetTable->Modify(true);

	TArray<int32, TInlineAllocator<8>> TouchedIndices;

	int32 NextInsertIndex = INDEX_NONE;
	int32 FirstAssetCursor = 0;

	if (bReplaceTargetRow)
	{
		// Replace the existing entry's value in place. Always uses FAssetChooser (hard reference)
		// because the drag source is a resolved FAssetData — there is no way to infer whether
		// the user wanted a soft reference (FSoftAssetChooser) from a drag gesture alone.
		FProxyEntry& Existing = TargetTable->Entries[Row->RowIndex];
		if (ResolvedAssets[0]->IsA<UChooserTable>())
		{
			Existing.ValueStruct.InitializeAs(FEvaluateChooser::StaticStruct());
			Existing.ValueStruct.GetMutable<FEvaluateChooser>().Chooser = Cast<UChooserTable>(ResolvedAssets[0]);
		}
		else
		{
			Existing.ValueStruct.InitializeAs(FAssetChooser::StaticStruct());
			Existing.ValueStruct.GetMutable<FAssetChooser>().Asset = ResolvedAssets[0];
		}
		TouchedIndices.Add(Row->RowIndex);
		NextInsertIndex = Row->RowIndex + 1;
		FirstAssetCursor = 1; // first asset consumed by the replace
	}
	else
	{
		// Resolve the insert position (above/below this row, or end-of-table for special rows).
		int32 InsertIndex = Row->RowIndex;
		if (InsertIndex < 0)
		{
			InsertIndex = TargetTable->Entries.Num();
		}
		else if (!bDropAbove)
		{
			InsertIndex++;
		}
		NextInsertIndex = FMath::Clamp(InsertIndex, 0, TargetTable->Entries.Num());
	}

	// Insert any remaining assets sequentially at NextInsertIndex.
	for (int32 i = FirstAssetCursor; i < ResolvedAssets.Num(); ++i)
	{
		FProxyEntry NewEntry;
		if (ResolvedAssets[i]->IsA<UChooserTable>())
		{
			NewEntry.ValueStruct.InitializeAs(FEvaluateChooser::StaticStruct());
			NewEntry.ValueStruct.GetMutable<FEvaluateChooser>().Chooser = Cast<UChooserTable>(ResolvedAssets[i]);
		}
		else
		{
			NewEntry.ValueStruct.InitializeAs(FAssetChooser::StaticStruct());
			NewEntry.ValueStruct.GetMutable<FAssetChooser>().Asset = ResolvedAssets[i];
		}
		TargetTable->Entries.Insert(MoveTemp(NewEntry), NextInsertIndex);
		TouchedIndices.Add(NextInsertIndex);
		NextInsertIndex++;
	}

	TargetTable->PostEditChange();
	Editor->UpdateTableRows(/*bForceRebuild=*/true);
	Editor->SelectByOwnRowIndices(TouchedIndices);
	return FReply::Handled();
}

// Determines the group index that the drop target row belongs to, or INDEX_NONE for ungrouped.
// Also returns the insert position within the group's RowGuids array (above/below the target row).
int32 SProxyTableRow::GetDropTargetGroupIndex(int32& OutInsertPosition) const
{
	OutInsertPosition = INDEX_NONE;
	if (Row->Kind == FProxyTableEditor::ERowKind::GroupHeader)
	{
		OutInsertPosition = 0; // Drop on group header → insert at beginning.
		return Row->GroupIndex;
	}
	// If the target row is a child of a group header, find it.
	UProxyTable* TargetTable = Editor->GetProxyTable();
	if (TargetTable && Row->ProxyTable == TargetTable && TargetTable->Entries.IsValidIndex(Row->RowIndex))
	{
		const FGuid TargetGuid = TargetTable->Entries[Row->RowIndex].GetGuid();
		for (int32 GroupIdx = 0; GroupIdx < TargetTable->Groups.Num(); ++GroupIdx)
		{
			const int32 PosInGroup = TargetTable->Groups[GroupIdx].RowGuids.Find(TargetGuid);
			if (PosInGroup != INDEX_NONE)
			{
				OutInsertPosition = bDropAbove ? PosInGroup : PosInGroup + 1;
				return GroupIdx;
			}
		}
	}
	return INDEX_NONE;
}

// Handles row drag-drop reordering (same-table move) and cross-table copy.
FReply SProxyTableRow::HandleRowDrop(const TSharedPtr<FProxyRowDragDropOp>& Operation)
{
	UProxyTable* TargetTable = Editor->GetProxyTable();
	if (Row->ProxyTable != TargetTable)
	{
		return FReply::Unhandled();
	}

	UProxyTable* OpSourceTable = Operation->SourceTable.Get();
	if (!OpSourceTable)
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

		// Determine target group position.
		int32 TargetGroupPosition = TargetTable->Groups.Num();
		if (Row->Kind == FProxyTableEditor::ERowKind::GroupHeader)
		{
			TargetGroupPosition = bDropAbove ? Row->GroupIndex : Row->GroupIndex + 1;
		}
		else if (Row->RowIndex >= 0 && TargetTable->Entries.IsValidIndex(Row->RowIndex))
		{
			// Dropped on a data row — find which group it belongs to and anchor there.
			const FGuid RowGuid = TargetTable->Entries[Row->RowIndex].GetGuid();
			int32 OwnerGroupIndex = INDEX_NONE;
			for (int32 GroupIdx = 0; GroupIdx < TargetTable->Groups.Num(); ++GroupIdx)
			{
				if (TargetTable->Groups[GroupIdx].RowGuids.Contains(RowGuid))
				{
					OwnerGroupIndex = GroupIdx;
					break;
				}
			}
			if (OwnerGroupIndex != INDEX_NONE)
			{
				TargetGroupPosition = bDropAbove ? OwnerGroupIndex : OwnerGroupIndex + 1;
			}
			// else: ungrouped row — keep TargetGroupPosition = Groups.Num() (after all groups).
		}
		// else: AddRow or special row — keep TargetGroupPosition = Groups.Num() (after all groups).

		if (TargetGroupPosition == Operation->SourceGroupIndex || TargetGroupPosition == Operation->SourceGroupIndex + 1)
		{
			return FReply::Handled(); // No-op: dropped in same position.
		}

		const FScopedTransaction Transaction(LOCTEXT("Reorder Group", "Reorder Group"));
		TargetTable->Modify(true);

		FProxyTableGroup MovedGroup = MoveTemp(TargetTable->Groups[Operation->SourceGroupIndex]);
		TargetTable->Groups.RemoveAt(Operation->SourceGroupIndex);
		if (TargetGroupPosition > Operation->SourceGroupIndex)
		{
			TargetGroupPosition--;
		}
		TargetGroupPosition = FMath::Clamp(TargetGroupPosition, 0, TargetTable->Groups.Num());
		TargetTable->Groups.Insert(MoveTemp(MovedGroup), TargetGroupPosition);

		TargetTable->PostEditChange();
		Editor->UpdateTableRows(/*bForceRebuild=*/true);
		return FReply::Handled();
	}

	// Target index in coordinates of TargetTable->Entries *before* any mutation.
	int32 TargetIndex = Row->RowIndex;
	if (TargetIndex < 0)
	{
		TargetIndex = TargetTable->Entries.Num();
	}
	else if (!bDropAbove)
	{
		TargetIndex++;
	}

	const int32 InsertCount = Operation->Entries.Num();

	// Determine the group the drop target belongs to (INDEX_NONE = ungrouped).
	int32 GroupInsertPosition = INDEX_NONE;
	const int32 TargetGroupIndex = GetDropTargetGroupIndex(GroupInsertPosition);

	if (OpSourceTable == TargetTable)
	{
		// same-table move: remove sources first (high-to-low so earlier indices stay valid),
		// then adjust the target to account for removals that were below it.
		const FScopedTransaction Transaction(LOCTEXT("Move Proxy Rows", "Move Proxy Rows"));
		TargetTable->Modify(true);

		// Collect GUIDs of moved rows for group membership update.
		TArray<FGuid> MovedGuids;
		MovedGuids.Reserve(Operation->Entries.Num());
		for (const FProxyEntry& Entry : Operation->Entries)
		{
			MovedGuids.Add(Entry.GetGuid());
		}

		TArray<int32> SortedDescending = Operation->SourceRowIndices;
		SortedDescending.Sort([](int32 A, int32 B){ return A > B; });
		for (int32 SourceIndex : SortedDescending)
		{
			if (TargetTable->Entries.IsValidIndex(SourceIndex))
			{
				TargetTable->Entries.RemoveAt(SourceIndex);
			}
		}

		int32 AdjustedTarget = TargetIndex;
		for (int32 SourceIndex : Operation->SourceRowIndices)
		{
			if (SourceIndex < TargetIndex)
			{
				AdjustedTarget--;
			}
		}
		AdjustedTarget = FMath::Clamp(AdjustedTarget, 0, TargetTable->Entries.Num());

		TargetTable->Entries.Insert(Operation->Entries, AdjustedTarget);

		// Update group membership based on where the rows were dropped.
		if (TargetGroupIndex != INDEX_NONE)
		{
			Editor->MoveRowsToGroup(MovedGuids, TargetGroupIndex, GroupInsertPosition);
		}
		else
		{
			Editor->RemoveRowsFromGroups(MovedGuids);
		}

		TargetTable->PostEditChange();
		Editor->UpdateTableRows(/*bForceRebuild=*/true);
		Editor->SelectInsertedRange(AdjustedTarget, InsertCount);
	}
	else
	{
		// cross-table copy (e.g. dragging from an inherited table into the editable one)
		const FScopedTransaction Transaction(LOCTEXT("Insert Proxy Rows", "Insert Proxy Rows"));
		TargetTable->Modify(true);

		const int32 ClampedTarget = FMath::Clamp(TargetIndex, 0, TargetTable->Entries.Num());
		TargetTable->Entries.Insert(Operation->Entries, ClampedTarget);

		// If dropped onto a group, add the new rows to that group.
		if (TargetGroupIndex != INDEX_NONE)
		{
			TArray<FGuid> NewGuids;
			NewGuids.Reserve(Operation->Entries.Num());
			for (const FProxyEntry& Entry : Operation->Entries)
			{
				NewGuids.Add(Entry.GetGuid());
			}
			Editor->MoveRowsToGroup(NewGuids, TargetGroupIndex, GroupInsertPosition);
		}

		TargetTable->PostEditChange();
		Editor->UpdateTableRows(/*bForceRebuild=*/true);
		Editor->SelectInsertedRange(ClampedTarget, InsertCount);
	}

	return FReply::Handled();
}

FReply SProxyTableRow::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	const bool bWasDropOn = bDropOn;
	bDragActive = false;
	bDropOn = false;

	if (Row->ProxyTable != Editor->GetProxyTable())
	{
		return FReply::Unhandled();
	}

	if (TSharedPtr<FAssetDragDropOp> AssetOperation = DragDropEvent.GetOperationAs<FAssetDragDropOp>())
	{
		return HandleAssetDrop(AssetOperation, bWasDropOn);
	}

	TSharedPtr<FProxyRowDragDropOp> Operation = DragDropEvent.GetOperationAs<FProxyRowDragDropOp>();
	if (!Operation.IsValid())
	{
		return FReply::Unhandled();
	}

	// Group drags carry no Entries — handle them before the IsEmpty guard.
	if (Operation->bIsGroupDrag)
	{
		return HandleRowDrop(Operation);
	}

	if (Operation->Entries.IsEmpty())
	{
		return FReply::Unhandled();
	}

	return HandleRowDrop(Operation);
}

}

#undef LOCTEXT_NAMESPACE
