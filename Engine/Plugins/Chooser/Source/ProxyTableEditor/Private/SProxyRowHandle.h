// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DragAndDrop/DecoratedDragDropOp.h"
#include "ProxyTableEditor.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::ProxyTableEditor
{

class FProxyRowDragDropOp : public FDecoratedDragDropOp
{
public:
	DRAG_DROP_OPERATOR_TYPE(FProxyRowDragDropOp, FDecoratedDragDropOp)

	TWeakObjectPtr<UProxyTable> SourceTable;
	TArray<int32> SourceRowIndices;  // sorted ascending in source coordinates
	TArray<FProxyEntry> Entries;     // snapshot — used directly at drop time

	bool bIsGroupDrag = false;
	int32 SourceGroupIndex = INDEX_NONE;

	static TSharedRef<FProxyRowDragDropOp> New(UProxyTable* InSourceTable, TArray<int32> InSourceIndices, TArray<FProxyEntry> InEntries);
	static TSharedRef<FProxyRowDragDropOp> NewGroupDrag(UProxyTable* InSourceTable, int32 InGroupIndex, const FString& InGroupName);
};

class SProxyRowHandle : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProxyRowHandle)
	{}
	SLATE_ARGUMENT(FProxyTableEditor*, Editor)
	SLATE_ARGUMENT(TSharedPtr<FProxyTableEditor::FProxyTableRow>, Row)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

private:
	FProxyTableEditor* ProxyEditor = nullptr;
	TSharedPtr<FProxyTableEditor::FProxyTableRow> Row;
};

}
