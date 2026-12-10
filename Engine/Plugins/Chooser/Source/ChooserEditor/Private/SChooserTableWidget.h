// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STreeView.h"
#include "Framework/Commands/UICommandList.h"
#include "ChooserTableViewModel.h"
#include "IChooserTableView.h"

class SPositiveActionButton;

namespace UE::ChooserEditor
{
	
class SChooserTableWidget : public IChooserTableView
{
public:
	SLATE_BEGIN_ARGS(SChooserTableWidget)
	{}
	SLATE_ARGUMENT(TSharedPtr<FUICommandList>, Commands)
	SLATE_ARGUMENT(TSharedPtr<IChooserTableViewModel>, ViewModel)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SChooserTableWidget() override;
	
	void SelectRows(const TConstArrayView<int32> Rows);
	void SelectRow(int32 RowIndex, bool bClear = true);

	void UpdateTableColumns();
	void UpdateTableRows();

	void ClearSelection();
	void GetSelectedItems(TArray<TSharedPtr<FChooserTableRow>> &SelectedItems);

	int GetSelectedColumn() const;

	bool TableHasFocus() const;
	
	// Command handler functions
	
	bool HasSelection() const;
	bool HasRowsSelected() const;
	bool HasColumnSelected() const;
	
	void SelectRootProperties();
	
	bool CanAutoPopulateSelection() const;
	void AutoPopulateSelection();
	void AutoPopulateAll();
	
	void RemoveDisabledData();
	void DeleteSelection();
	void DuplicateSelection();
	
	bool IsSelectionDisabled() const;
	void ToggleDisableSelection();
	
	void CopySelection();
	void CutSelection();
	bool CanPaste() const;
	void Paste();
	
	bool CanMoveRowsUp();
	void MoveRowsUp();
	bool CanMoveRowsDown();
	void MoveRowsDown();
	bool CanMoveColumnLeft();
	void MoveColumnLeft();
	bool CanMoveColumnRight();
	void MoveColumnRight();

	bool HasGroupsSelected() const;
	// Returns true if rows, groups or a column are selected.
	bool HasAnySelection() const;
	bool CanAddGroup() const;
	void AddGroup();
	bool CanRenameGroup() const;
	void RenameGroup();
	void SelectGroupRows();

	virtual TSharedPtr<IChooserTableViewModel> GetViewModel() override { return StaticCastSharedPtr<IChooserTableViewModel>(ChooserViewModel); };
	
 private:
	void BindCommands(TSharedPtr<FUICommandList> CommandList);

	TSharedPtr<STreeView<TSharedPtr<FChooserTableRow>>> TableView;
	TSharedPtr<SHeaderRow> HeaderRow;

	TSharedPtr<SWidget> CreateColumnComboButton;
	TSharedPtr<SWidget> GenerateRowContextMenu();
	TSharedRef<ITableRow> GenerateTableRow(TSharedPtr<FChooserTableRow> InItem, const TSharedRef<STableViewBase>& OwnerTable);

	// Returns the selected rows that index ResultsStructs, without duplicates, in ascending order.
	TArray<int32> GetSelectedResultRows() const;

	// Returns the indices in UChooserTable::Groups of the selected group rows.
	TArray<int32> GetSelectedGroupIndices() const;

	// Move the selected rows with TableEditing::MoveRowsUp or MoveRowsDown in one transaction, and keep them selected.
	void MoveSelectedRows(int32 (*MoveFunction)(UChooserTable*, TConstArrayView<int32>));

	TSharedPtr<FChooserTableRow> FindGroupItem(int32 GroupIndex) const;
	void ExpandGroupForRow(int32 RowIndex);
	void RestoreGroupExpansion();
	void OnGroupExpansionChanged(TSharedPtr<FChooserTableRow> Item, bool bExpanded);

	// Select a group row and start editing its name once its row widget exists.
	void RequestGroupRename(int32 GroupIndex);
	EActiveTimerReturnType TryRenameGroup(double InCurrentTime, float InDeltaTime, TWeakPtr<FChooserTableRow> WeakGroupItem);

	TSharedPtr<FUICommandList> CommandList;

	TSharedPtr<FChooserTableViewModel> ChooserViewModel;
	// root chooser whose refresh delegates this widget is bound to
	TWeakObjectPtr<UChooserTable> BoundChooser;
	// Root items of the tree: ungrouped rows, groups, then the fallback and "Add Row" rows.
	TArray<TSharedPtr<FChooserTableRow>> TableRows;
	// Every item in the tree, including the rows in groups.
	TArray<TSharedPtr<FChooserTableRow>> AllRows;
	// The group items, indexed by their index in UChooserTable::Groups.
	TArray<TSharedPtr<FChooserTableRow>> GroupItems;

	TWeakPtr<FActiveTimerHandle> RenameGroupTimer;
};

}
