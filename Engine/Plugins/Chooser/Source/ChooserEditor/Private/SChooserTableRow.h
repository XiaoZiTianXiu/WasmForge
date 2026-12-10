// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

class SHorizontalBox;
class SInlineEditableTextBlock;
class UChooserTable;

namespace UE::ChooserEditor
{

class FChooserTableViewModel;

enum class EChooserTableRowType : uint8
{
	ResultRow,
	GroupRow,
	FallbackRow,
	// The "Add Row" control at the end of the table.
	AddRow,
	// A blank, unselectable row between the fallback row and the rows or groups above it.
	SpacerRow
};

struct FChooserTableRow
{
	FChooserTableRow(EChooserTableRowType InRowType, int32 InIndex = INDEX_NONE)
		: RowType(InRowType)
		, Index(InIndex)
	{
	}

	bool IsGroup() const
	{
		return RowType == EChooserTableRowType::GroupRow;
	}

	// The row index used for selection and cell widgets: the index in UChooserTable::ResultsStructs for ResultRows,
	// ColumnWidget_SpecialIndex_Fallback for the FallbackRow, and INDEX_NONE for other row types.
	int32 GetChooserRowIndex() const;

	EChooserTableRowType RowType;

	// The index in UChooserTable::ResultsStructs for a ResultRow.
	// The index in UChooserTable::Groups for a GroupRow.
	// INDEX_NONE for other row types.
	int32 Index;

	// Child rows of a GroupRow.
	// Empty for other row types.
	TArray<TSharedPtr<FChooserTableRow>> Children;
};

class SChooserTableRow : public SMultiColumnTableRow<TSharedPtr<FChooserTableRow>>
{
public:
SLATE_BEGIN_ARGS(SChooserTableRow) {}
/** The list item for this row */
	SLATE_ARGUMENT(TSharedPtr<FChooserTableRow>, Entry)
	SLATE_ARGUMENT(UChooserTable*, Chooser)
	SLATE_ARGUMENT(TSharedPtr<FChooserTableViewModel>, ViewModel)
	SLATE_ATTRIBUTE(bool, TableHasFocus);
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const TSharedRef<STableViewBase>& OwnerTableView);

	/** Overridden from SMultiColumnTableRow.  Generates a widget for this column of the list view. */
	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override;
	virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	// Start editing a group row's name.
	void RequestRename();

private:
	TSharedRef<SWidget> GenerateGroupWidgetForColumn(const FName& ColumnName);
	void AddGroupNameSlots(const TSharedRef<SHorizontalBox>& CellBox);
	void CommitGroupName(const FText& NewName, ETextCommit::Type CommitType);
	FReply OnGroupDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);

	// Returns true for the leftmost column that shows content.
	// That is the Result column, or the first chooser column when the chooser has no primary result.
	bool IsLeftmostColumn(const FName& ColumnName) const;

	// Get where rows dropped on this row are inserted, and which group they join.
	// OutTargetGroupIndex is INDEX_NONE unless this row is a group row.
	void GetDropInsertIndex(int32& OutInsertIndex, bool& bOutJoinPreviousGroup, int32& OutTargetGroupIndex) const;

	TSharedPtr<SInlineEditableTextBlock> GroupNameText;
	TAttribute<bool> TableHasFocus;
	TSharedPtr<FChooserTableRow> RowItem;
	UChooserTable* Chooser;
	TSharedPtr<FChooserTableViewModel> ChooserViewModel;
	TSharedPtr<SBorder> CacheBorder;
	int DragActiveCounter = 0;
	bool bDragActive = false;
	bool bDropSupported = false;
	bool bDropAbove = false;
};

}
