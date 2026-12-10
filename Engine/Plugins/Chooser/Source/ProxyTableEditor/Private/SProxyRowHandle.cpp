// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SProxyRowHandle.h"

#include "ProxyTableEditor.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "ProxyTableEditor"

namespace UE::ProxyTableEditor
{

TSharedRef<FProxyRowDragDropOp> FProxyRowDragDropOp::New(UProxyTable* InSourceTable, TArray<int32> InSourceIndices, TArray<FProxyEntry> InEntries)
{
	TSharedRef<FProxyRowDragDropOp> Operation = MakeShareable(new FProxyRowDragDropOp());
	Operation->SourceTable = InSourceTable;
	Operation->SourceRowIndices = MoveTemp(InSourceIndices);
	Operation->Entries = MoveTemp(InEntries);
	Operation->DefaultHoverText = Operation->Entries.Num() == 1
		? LOCTEXT("Proxy Row", "Proxy Row")
		: FText::Format(LOCTEXT("Proxy Rows Plural", "{0} Proxy Rows"), FText::AsNumber(Operation->Entries.Num()));
	Operation->CurrentHoverText = Operation->DefaultHoverText;
	Operation->Construct();
	return Operation;
}

TSharedRef<FProxyRowDragDropOp> FProxyRowDragDropOp::NewGroupDrag(UProxyTable* InSourceTable, int32 InGroupIndex, const FString& InGroupName)
{
	TSharedRef<FProxyRowDragDropOp> Operation = MakeShareable(new FProxyRowDragDropOp());
	Operation->SourceTable = InSourceTable;
	Operation->bIsGroupDrag = true;
	Operation->SourceGroupIndex = InGroupIndex;
	Operation->DefaultHoverText = FText::Format(LOCTEXT("GroupDrag", "Group: {0}"), FText::FromString(InGroupName));
	Operation->CurrentHoverText = Operation->DefaultHoverText;
	Operation->Construct();
	return Operation;
}

void SProxyRowHandle::Construct(const FArguments& InArgs)
{
	ProxyEditor = InArgs._Editor;
	Row = InArgs._Row;

	ChildSlot
	[
		SNew(SBox).Padding(0.0f).HAlign(HAlign_Center).VAlign(VAlign_Center).WidthOverride(16.0f)
		[
			SNew(SImage).Image(FCoreStyle::Get().GetBrush("VerticalBoxDragIndicatorShort"))
		]
	];
}

FReply SProxyRowHandle::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton
		&& !MouseEvent.IsControlDown() && !MouseEvent.IsShiftDown())
	{
		// If the row isn't already selected, select it before arming the drag
		// so the user doesn't have to click twice.
		if (!ProxyEditor->IsRowSelected(Row))
		{
			ProxyEditor->SelectRow(Row);
		}
		return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
	}
	return SCompoundWidget::OnMouseButtonDown(MyGeometry, MouseEvent);
}

FReply SProxyRowHandle::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	UProxyTable* SourceTable = Row.IsValid() ? Row->ProxyTable.Get() : nullptr;
	if (!SourceTable)
	{
		return FReply::Unhandled();
	}

	// Group header drag: reorder entire group.
	if (Row->Kind == FProxyTableEditor::ERowKind::GroupHeader)
	{
		TSharedRef<FProxyRowDragDropOp> DragDropOp = FProxyRowDragDropOp::NewGroupDrag(SourceTable, Row->GroupIndex, Row->GroupName);
		return FReply::Handled().BeginDragDrop(DragDropOp);
	}

	// Drag the full multi-selection when the user grabs the handle of one of the
	// selected rows in the current table; otherwise drag just the clicked row
	// (covers cross-table copy from inherited rows).
	TArray<int32> Indices;
	if (SourceTable == ProxyEditor->GetProxyTable())
	{
		Indices = ProxyEditor->GetSelectedRowIndicesInCurrentTable();
	}
	if (Indices.IsEmpty() && SourceTable->Entries.IsValidIndex(Row->RowIndex))
	{
		Indices.Add(Row->RowIndex);
	}
	if (Indices.IsEmpty())
	{
		return FReply::Unhandled();
	}

	TArray<FProxyEntry> Snapshot;
	Snapshot.Reserve(Indices.Num());
	for (int32 Index : Indices)
	{
		Snapshot.Add(SourceTable->Entries[Index]);
	}

	TSharedRef<FProxyRowDragDropOp> DragDropOp = FProxyRowDragDropOp::New(SourceTable, MoveTemp(Indices), MoveTemp(Snapshot));
	return FReply::Handled().BeginDragDrop(DragDropOp);
}

}

#undef LOCTEXT_NAMESPACE
