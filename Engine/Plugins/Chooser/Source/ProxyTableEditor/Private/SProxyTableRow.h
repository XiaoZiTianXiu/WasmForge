// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DragAndDrop/AssetDragDropOp.h"
#include "ProxyTableEditor.h"
#include "Widgets/Views/STableRow.h"

class SBorder;

namespace UE::ProxyTableEditor
{

class FProxyRowDragDropOp;

class SProxyTableRow : public SMultiColumnTableRow<TSharedPtr<FProxyTableEditor::FProxyTableRow>>
{
public:
	SLATE_BEGIN_ARGS(SProxyTableRow) {}
		/** The list item for this row */
		SLATE_ARGUMENT(TSharedPtr<FProxyTableEditor::FProxyTableRow>, Entry)
		SLATE_ARGUMENT(FProxyTableEditor*, Editor)
	SLATE_END_ARGS()

	static constexpr int SpecialIndex_AddRow = -1;
	static constexpr int SpecialIndex_InheritedFrom = -2;
	static constexpr int SpecialIndex_GroupHeader = -3;

	void Construct(const FArguments& Args, const TSharedRef<STableViewBase>& OwnerTableView);

	/** Overridden from SMultiColumnTableRow.  Generates a widget for this column of the list view. */
	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override;
	virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;

private:
	TSharedRef<SWidget> WrapWithOverrideTint(TSharedRef<SWidget> CellContent) const;
	TSharedRef<SWidget> GenerateHandleColumnWidget();
	TSharedRef<SWidget> GenerateOverrideColumnWidget();
	TSharedRef<SWidget> GenerateValueColumnWidget();
	TSharedRef<SWidget> GenerateOldKeyColumnWidget();
	TSharedRef<SWidget> GenerateCommentColumnWidget();
	TSharedRef<SWidget> GenerateKeyColumnWidget();
	FReply HandleAssetDrop(const TSharedPtr<FAssetDragDropOp>& AssetOperation, bool bWasDropOn);
	FReply HandleRowDrop(const TSharedPtr<FProxyRowDragDropOp>& Operation);
	int32 GetDropTargetGroupIndex(int32& OutInsertPosition) const;

	TSharedPtr<FProxyTableEditor::FProxyTableRow> Row;
	FProxyTableEditor* Editor = nullptr;
	TSharedPtr<SBorder> CacheBorder;
	bool bDragActive = false;
	bool bDropAbove = false;
	bool bDropOn = false;
	bool bMultiAssetDrag = false;
};

}
