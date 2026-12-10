// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SChooserTableWidget.h"
#include "ChooserTableEditor.h"
#include "Chooser.h"
#include "ChooserTableEditing.h"
#include "Framework/Application/SlateApplication.h"
#include "ObjectTools.h"
#include "OutputObjectColumn.h"
#include "Widgets/Input/STextEntryPopup.h"
#include "ObjectChooserWidgetFactories.h"
#include "SChooserCreateColumnButton.h"
#include "SChooserColumnHandle.h"
#include "SChooserTableRow.h"
#include "ToolMenus.h"
#include "ChooserTableEditorCommands.h"
#include "Framework/Commands/GenericCommands.h"
#include "ScopedTransaction.h"
#include "Templates/Greater.h"


#define LOCTEXT_NAMESPACE "ChooserTableWidget"

namespace UE::ChooserEditor
{
	
	bool SChooserTableWidget::TableHasFocus() const
	{
		if (TableView)
		{
			return TableView->HasKeyboardFocus();
		}
		return false;
	}
	
	void SChooserTableWidget::ClearSelection()
	{
		if (TableView)
		{
			TableView->ClearSelection();
		}
	}
	
	void SChooserTableWidget::GetSelectedItems(TArray<TSharedPtr<FChooserTableRow>>& SelectedItems)
	{
		TableView->GetSelectedItems(SelectedItems);
	}

	int SChooserTableWidget::GetSelectedColumn() const
	{
		if (ChooserViewModel)
		{
			return ChooserViewModel->GetSelectedColumn();
		}
		return INDEX_NONE;
	}
	
	void SChooserTableWidget::UpdateTableColumns()
	{
		if (ChooserViewModel)
		{
			UChooserTable* Chooser = ChooserViewModel->GetChooser();

			HeaderRow->ClearColumns();

			HeaderRow->AddColumn(SHeaderRow::Column("Handles")
							.DefaultLabel(FText())
							.ManualWidth(30));

			if (Chooser->GetResultType() != EObjectChooserResultType::NoPrimaryResult)
			{
				HeaderRow->AddColumn(SHeaderRow::Column("Result")
								.ManualWidth_Lambda([Chooser]() { return Chooser->EditorResultsColumnWidth; } )
								.OnWidthChanged_Lambda([Chooser](float NewWidth) { Chooser->EditorResultsColumnWidth = NewWidth; })
								.HeaderContent()
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot()
									.VAlign(VAlign_Top)
									[
										SNew(STextBlock)
											.Text(LOCTEXT("Result", "Result"))
											.ToolTipText(LOCTEXT("ResultTooltip", "The Result is the asset which will be returned if a row is selected (or other Chooser to evaluate to get the asset to return"))
									]
								]);
			}

			FName ColumnId("ChooserColumn", 1);
			int NumColumns = Chooser->ColumnsStructs.Num();	
			for(int ColumnIndex = 0; ColumnIndex < NumColumns; ColumnIndex++)
			{
				FChooserColumnBase& Column = Chooser->ColumnsStructs[ColumnIndex].GetMutable<FChooserColumnBase>();

				TSharedPtr<SWidget> HeaderWidget = FObjectChooserWidgetFactories::CreateColumnWidget(&Column, Chooser->ColumnsStructs[ColumnIndex].GetScriptStruct(), Chooser->GetRootChooser(), -1);
				if (!HeaderWidget.IsValid())
				{
					HeaderWidget = SNullWidget::NullWidget;
				}
				
				HeaderRow->AddColumn(SHeaderRow::FColumn::FArguments()
					.ColumnId(ColumnId)
					.ManualWidth(Column.EditorColumnWidth)
					.ManualWidth_Lambda([&Column]() { return Column.EditorColumnWidth; } )
					.OnWidthChanged_Lambda([&Column](float NewWidth) { Column.EditorColumnWidth = NewWidth; })
					.HeaderComboVisibility(EHeaderComboVisibility::Ghosted)
					.HeaderContent()
					[
						SNew(SChooserColumnHandle)
							.ViewModel(ChooserViewModel)
							.TableHasFocus_Raw(this, &SChooserTableWidget::TableHasFocus)
							.ColumnIndex(ColumnIndex)
							.NoDropAfter(Chooser->ColumnsStructs[ColumnIndex].Get<FChooserColumnBase>().IsRandomizeColumn())
						[
							HeaderWidget.ToSharedRef()
						]
					
					]);
			
				ColumnId.SetNumber(ColumnId.GetNumber() + 1);
			}

			HeaderRow->AddColumn( SHeaderRow::FColumn::FArguments()
				.ColumnId("Add")
				.FillWidth(1.0)
				.HeaderContent( )
				[
					SNew(SVerticalBox)
					 + SVerticalBox::Slot().AutoHeight()
					 [
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().MaxWidth(150)
						[
							CreateColumnComboButton.ToSharedRef()
						]
					]
				]
				);
		}
	}

	void SChooserTableWidget::UpdateTableRows()
	{
		UChooserTable* Chooser = ChooserViewModel->GetChooser();

		int32 NewNum = Chooser->ResultsStructs.Num();

		// Make sure DisabledRows and each column have the same number of row datas as there are results
		TableEditing::SyncRowCounts(Chooser);

		// Sync the TableRows array which drives the ui table to match the number of results.
		TableRows.SetNum(0, EAllowShrinking::No);
		AllRows.SetNum(0, EAllowShrinking::No);
		GroupItems.SetNum(0, EAllowShrinking::No);

		const int32 FirstGroupedRow = Chooser->Groups.IsEmpty() ? NewNum : FMath::Clamp(Chooser->Groups[0].RowIndex, 0, NewNum);
		for (int32 RowIndex = 0; RowIndex < FirstGroupedRow; RowIndex++)
		{
			TableRows.Add(AllRows.Add_GetRef(MakeShared<FChooserTableRow>(EChooserTableRowType::ResultRow, RowIndex)));
		}

		for (int32 GroupIndex = 0; GroupIndex < Chooser->Groups.Num(); GroupIndex++)
		{
			TSharedPtr<FChooserTableRow> GroupRow = MakeShared<FChooserTableRow>(EChooserTableRowType::GroupRow, GroupIndex);
			TableRows.Add(GroupRow);
			AllRows.Add(GroupRow);
			GroupItems.Add(GroupRow);

			int32 FirstRow, EndRow;
			TableEditing::GetGroupRowRange(Chooser, GroupIndex, FirstRow, EndRow);
			for (int32 RowIndex = FirstRow; RowIndex < EndRow; RowIndex++)
			{
				GroupRow->Children.Add(AllRows.Add_GetRef(MakeShared<FChooserTableRow>(EChooserTableRowType::ResultRow, RowIndex)));
			}
		}

		// Add the fallback row at the end, after a spacer row that separates it from the rows above.
		if (Chooser->FallbackResult.IsValid())
		{
			TableRows.Add(AllRows.Add_GetRef(MakeShared<FChooserTableRow>(EChooserTableRowType::SpacerRow)));
			TableRows.Add(AllRows.Add_GetRef(MakeShared<FChooserTableRow>(EChooserTableRowType::FallbackRow)));
		}

		// Add one at the end, for the "Add Row" control
		TableRows.Add(AllRows.Add_GetRef(MakeShared<FChooserTableRow>(EChooserTableRowType::AddRow)));

		if (TableView.IsValid())
		{
			RestoreGroupExpansion();
			TableView->RebuildList();
		}
	}

	TSharedPtr<FChooserTableRow> SChooserTableWidget::FindGroupItem(int32 GroupIndex) const
	{
		return GroupItems.IsValidIndex(GroupIndex) ? GroupItems[GroupIndex] : nullptr;
	}

	void SChooserTableWidget::RestoreGroupExpansion()
	{
		const UChooserTable* Chooser = ChooserViewModel->GetChooser();
		for (const TSharedPtr<FChooserTableRow>& GroupItem : GroupItems)
		{
			if (Chooser->Groups.IsValidIndex(GroupItem->Index))
			{
				TableView->SetItemExpansion(GroupItem, Chooser->Groups[GroupItem->Index].bExpanded);
			}
		}
	}

	void SChooserTableWidget::OnGroupExpansionChanged(TSharedPtr<FChooserTableRow> Item, bool bExpanded)
	{
		UChooserTable* Chooser = ChooserViewModel->GetChooser();
		if (Item && Item->IsGroup() && Chooser->Groups.IsValidIndex(Item->Index))
		{
			FChooserRowGroup& Group = Chooser->Groups[Item->Index];
			if (Group.bExpanded != bExpanded)
			{
				// Expansion is saved with the asset but gets no undo entry.
				Group.bExpanded = bExpanded;
				Chooser->MarkPackageDirty();
			}
		}
	}

	void SChooserTableWidget::RequestGroupRename(int32 GroupIndex)
	{
		if (TSharedPtr<FChooserTableRow> GroupItem = FindGroupItem(GroupIndex))
		{
			TableView->SetSelection(GroupItem);
			TableView->RequestScrollIntoView(GroupItem);

			// A second rename request replaces the first.
			if (TSharedPtr<FActiveTimerHandle> PreviousTimer = RenameGroupTimer.Pin())
			{
				UnRegisterActiveTimer(PreviousTimer.ToSharedRef());
			}
			RenameGroupTimer = RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SChooserTableWidget::TryRenameGroup, GroupItem.ToWeakPtr()));
		}
	}

	EActiveTimerReturnType SChooserTableWidget::TryRenameGroup(double InCurrentTime, float InDeltaTime, TWeakPtr<FChooserTableRow> WeakGroupItem)
	{
		TSharedPtr<FChooserTableRow> GroupItem = WeakGroupItem.Pin();
		if (!GroupItem || !GroupItems.Contains(GroupItem) || !TableView->IsItemSelected(GroupItem))
		{
			// The rows were rebuilt, or the user selected something else before the row widget appeared.
			return EActiveTimerReturnType::Stop;
		}

		if (TSharedPtr<ITableRow> RowWidget = TableView->WidgetFromItem(GroupItem))
		{
			StaticCastSharedPtr<SChooserTableRow>(RowWidget)->RequestRename();
			return EActiveTimerReturnType::Stop;
		}

		// The list generates the row widget only after it scrolls to the row.
		return EActiveTimerReturnType::Continue;
	}
			
	TSharedPtr<SWidget> SChooserTableWidget::GenerateRowContextMenu()
	{
		UToolMenus* ToolMenus = UToolMenus::Get();
		FToolMenuContext ToolMenuContext;
		ToolMenuContext.AppendCommandList(CommandList);
		return ToolMenus->GenerateWidget(FChooserTableEditor::ContextMenuName, ToolMenuContext);
	}
	
	TSharedRef<ITableRow> SChooserTableWidget::GenerateTableRow(TSharedPtr<FChooserTableRow> InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		UChooserTable* Chooser = ChooserViewModel->GetChooser();

		return SNew(SChooserTableRow, OwnerTable)
			.Entry(InItem).Chooser(Chooser).ViewModel(ChooserViewModel).TableHasFocus(this, &SChooserTableWidget::TableHasFocus);
	}

	void SChooserTableWidget::SelectRow(int32 RowIndex, bool bClear)
    {
    	if (TSharedPtr<FChooserTableRow>* Row = AllRows.FindByPredicate([RowIndex](const TSharedPtr<FChooserTableRow>& InRow)
    		{
    			return RowIndex != INDEX_NONE && InRow->GetChooserRowIndex() == RowIndex;
    		}))
    	{
    		if (!TableView->IsItemSelected(*Row))
    		{
    			if (bClear)
    			{
    				TableView->ClearSelection();
    			}
    			ExpandGroupForRow(RowIndex);
    			TableView->SetItemSelection(*Row, true, ESelectInfo::OnMouseClick);
    		}
    	}
    }

    void SChooserTableWidget::SelectRows(const TConstArrayView<int32> Rows)
    {

    	TableView->ClearSelection();
    	TArray<TSharedPtr<FChooserTableRow>> RowsToSelect;

    	for (TSharedPtr<FChooserTableRow>& Row : AllRows)
    	{
    		const int32 ChooserRowIndex = Row->GetChooserRowIndex();
    		if (ChooserRowIndex != INDEX_NONE && Rows.Contains(ChooserRowIndex))
    		{
    			ExpandGroupForRow(ChooserRowIndex);
    			RowsToSelect.Add(Row);
    		}
    	}

    	TableView->SetItemSelection(RowsToSelect, true);
    }

	void SChooserTableWidget::ExpandGroupForRow(int32 RowIndex)
	{
		const int32 GroupIndex = TableEditing::FindGroupForRow(ChooserViewModel->GetChooser(), RowIndex);
		if (TSharedPtr<FChooserTableRow> GroupItem = FindGroupItem(GroupIndex))
		{
			TableView->SetItemExpansion(GroupItem, true);
		}
	}
	
	
	void SChooserTableWidget::Construct(const FArguments& InArgs)
	{
		ChooserViewModel = StaticCastSharedPtr<FChooserTableViewModel>(InArgs._ViewModel);
		check(ChooserViewModel);

		BindCommands(InArgs._Commands);

		// bind to the root chooser so that all editors open on the same asset refresh when any of them makes changes
		UChooserTable* RootChooser = ChooserViewModel->GetRootChooser();
		BoundChooser = RootChooser;
		RootChooser->RowsChanged.AddSP(this, &SChooserTableWidget::UpdateTableRows);
		RootChooser->ColumnsChanged.AddSP(this, &SChooserTableWidget::UpdateTableColumns);

		ChooserViewModel->SelectRowsDelegate = FSelectRows::CreateLambda([WeakPtr = AsWeak()](TConstArrayView<int32> Rows)
		{
			if (TSharedPtr<SWidget> Ptr = WeakPtr.Pin())
			{
				StaticCastSharedPtr<SChooserTableWidget>(Ptr)->SelectRows(Rows);
			}
		});

		CreateColumnComboButton = SNew(SChooserCreateColumnButton).ViewModel(ChooserViewModel);
		
		HeaderRow = SNew(SHeaderRow);
		UpdateTableColumns();

		TSharedRef VerticalScrollbar = SNew(SScrollBar);
		
		TableView = SNew(STreeView<TSharedPtr<FChooserTableRow>>)
					.OnKeyDownHandler_Lambda([Commands = InArgs._Commands](const FGeometry&, const FKeyEvent& Event)
					{
						if (Commands)
						{
							if (Commands->ProcessCommandBindings(Event))
							{
								return FReply::Handled();
							}
						}
						return FReply::Unhandled();
					})
					.TreeItemsSource(&TableRows)
					.OnGetChildren_Lambda([](TSharedPtr<FChooserTableRow> Item, TArray<TSharedPtr<FChooserTableRow>>& OutChildren)
					{
						OutChildren = Item->Children;
					})
					.OnExpansionChanged(this, &SChooserTableWidget::OnGroupExpansionChanged)
					.OnIsSelectableOrNavigable_Lambda([](TSharedPtr<FChooserTableRow> Item)
					{
						return Item->RowType != EChooserTableRowType::SpacerRow;
					})
					.OnContextMenuOpening(this, &SChooserTableWidget::GenerateRowContextMenu)
					.OnGenerateRow(this, &SChooserTableWidget::GenerateTableRow)
					.HeaderRow(HeaderRow)
					.ConsumeMouseWheel(EConsumeMouseWheel::Always)
					.ExternalScrollbar(VerticalScrollbar)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FChooserTableRow>,  ESelectInfo::Type SelectInfo)
    				{
						TArray<TSharedPtr<FChooserTableRow>> SelectedItems;
						GetSelectedItems(SelectedItems);
						TArray<int32> SelectedRows;
						for (TSharedPtr<FChooserTableRow> RowItem : SelectedItems)
						{
							if (RowItem->GetChooserRowIndex() != INDEX_NONE)
							{
								SelectedRows.Add(RowItem->GetChooserRowIndex());
							}
						}
						ChooserViewModel->SetSelectedRows(SelectedRows);
						ChooserViewModel->SetSelectedGroups(GetSelectedGroupIndices());
    				});

		RestoreGroupExpansion();

		ChildSlot
		[
			SNew(SHorizontalBox)
			+SHorizontalBox::Slot()
			[
				SNew(SScrollBox).Orientation(Orient_Horizontal)
					+ SScrollBox::Slot().FillContentSize(1.0f)
				[
					TableView.ToSharedRef()
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				VerticalScrollbar
			]
		];
	}

	SChooserTableWidget::~SChooserTableWidget()
	{
		if (UChooserTable* RootChooser = BoundChooser.Get())
		{
			RootChooser->RowsChanged.RemoveAll(this);
			RootChooser->ColumnsChanged.RemoveAll(this);
		}
	}


	bool SChooserTableWidget::HasSelection() const
	{
		return ChooserViewModel->HasSelection();
	}

	bool SChooserTableWidget::HasRowsSelected() const
	{
		return ChooserViewModel->HasRowsSelected();
	}

	bool SChooserTableWidget::HasColumnSelected() const
	{
		return ChooserViewModel->HasColumnSelected();
	}

	void SChooserTableWidget::SelectRootProperties()
	{
		ChooserViewModel->SelectRootProperties();
	}

	bool SChooserTableWidget::CanAutoPopulateSelection() const 
	{
		if (HasColumnSelected())
		{
			return ChooserViewModel->CanAutoPopulateColumn(GetSelectedColumn());
		}
		else if (HasRowsSelected())
		{
			return ChooserViewModel->CanAutoPopulateRows();	
		}
		return false;
	}

	void SChooserTableWidget::AutoPopulateSelection()
	{
		if (HasColumnSelected())
		{
			ChooserViewModel->AutoPopulateColumn(GetSelectedColumn());
		}
		else if (HasRowsSelected())
		{
			ChooserViewModel->AutoPopulateRows(ChooserViewModel->GetSelectedRows());
		}
	}

	void SChooserTableWidget::AutoPopulateAll()
	{
		ChooserViewModel->AutoPopulateAll();
	}
	
	void SChooserTableWidget::RemoveDisabledData()
	{
		ChooserViewModel->RemoveDisabledData();
	}


	void SChooserTableWidget::DeleteSelection()
	{
		if (HasColumnSelected())
		{
			ChooserViewModel->DeleteColumn(GetSelectedColumn());
			SelectRootProperties();
		}
		else if (HasRowsSelected() || HasGroupsSelected())
		{
			const FScopedTransaction Transaction(LOCTEXT("Delete Selection", "Delete Selection"));

			TArray<int32> GroupsToDelete = GetSelectedGroupIndices();
			if (!GroupsToDelete.IsEmpty())
			{
				UChooserTable* Chooser = ChooserViewModel->GetChooser();
				Chooser->Modify(true);

				// Deleting groups keeps row indices, so the selected rows stay valid.
				GroupsToDelete.Sort(TGreater<>());
				for (int32 GroupIndex : GroupsToDelete)
				{
					TableEditing::DeleteGroup(Chooser, GroupIndex);
				}
				Chooser->PostEditChange();
			}

			if (HasRowsSelected())
			{
				ChooserViewModel->DeleteRows(ChooserViewModel->GetSelectedRows());
			}
			else
			{
				ChooserViewModel->RefreshAll();
			}
		}
	}

	TArray<int32> SChooserTableWidget::GetSelectedGroupIndices() const
	{
		TArray<int32> GroupIndices;
		if (TableView.IsValid())
		{
			for (const TSharedPtr<FChooserTableRow>& Item : TableView->GetSelectedItems())
			{
				if (Item->IsGroup())
				{
					GroupIndices.Add(Item->Index);
				}
			}
		}
		return GroupIndices;
	}

	bool SChooserTableWidget::HasGroupsSelected() const
	{
		return !GetSelectedGroupIndices().IsEmpty();
	}

	bool SChooserTableWidget::HasAnySelection() const
	{
		return HasSelection() || HasGroupsSelected();
	}

	bool SChooserTableWidget::CanAddGroup() const
	{
		return !GetSelectedResultRows().IsEmpty();
	}

	void SChooserTableWidget::AddGroup()
	{
		const TArray<int32> SelectedRows = GetSelectedResultRows();
		if (SelectedRows.IsEmpty())
		{
			return;
		}

		UChooserTable* Chooser = ChooserViewModel->GetChooser();
		int32 NewGroupIndex;
		{
			const FScopedTransaction Transaction(LOCTEXT("Add Group", "Add Group"));
			Chooser->Modify(true);
			NewGroupIndex = TableEditing::AddGroup(Chooser, SelectedRows[0], LOCTEXT("NewGroupName", "New Group").ToString());
			Chooser->PostEditChange();
		}

		ChooserViewModel->RefreshAll();
		RequestGroupRename(NewGroupIndex);
	}

	bool SChooserTableWidget::CanRenameGroup() const
	{
		return GetSelectedGroupIndices().Num() == 1;
	}

	void SChooserTableWidget::RenameGroup()
	{
		const TArray<int32> GroupIndices = GetSelectedGroupIndices();
		if (GroupIndices.Num() == 1)
		{
			RequestGroupRename(GroupIndices[0]);
		}
	}

	void SChooserTableWidget::SelectGroupRows()
	{
		const UChooserTable* Chooser = ChooserViewModel->GetChooser();

		TArray<int32> RowsToSelect;
		for (int32 GroupIndex : GetSelectedGroupIndices())
		{
			int32 FirstRow, EndRow;
			TableEditing::GetGroupRowRange(Chooser, GroupIndex, FirstRow, EndRow);
			for (int32 RowIndex = FirstRow; RowIndex < EndRow; RowIndex++)
			{
				RowsToSelect.AddUnique(RowIndex);
			}
		}

		SelectRows(RowsToSelect);
	}

	void SChooserTableWidget::DuplicateSelection()
	{
		if (HasRowsSelected())
		{
			ChooserViewModel->DuplicateRows(ChooserViewModel->GetSelectedRows());
		}
		else if(HasColumnSelected())
		{
			ChooserViewModel->DuplicateColumn(GetSelectedColumn());
		}
	}
	
	bool SChooserTableWidget::IsSelectionDisabled() const
	{
		if (HasRowsSelected())
		{
			return ChooserViewModel->AreRowsDisabled(ChooserViewModel->GetSelectedRows());
		}
		else if(HasColumnSelected())
		{
			return ChooserViewModel->IsColumnDisabled(GetSelectedColumn());
		}
		return false;
	}

	void SChooserTableWidget::ToggleDisableSelection()
	{
		if (HasRowsSelected())
		{
			ChooserViewModel->ToggleDisableRows(ChooserViewModel->GetSelectedRows());
		}
		else if(HasColumnSelected())
		{
			ChooserViewModel->ToggleDisableColumn(GetSelectedColumn());
		}
	}
	
	void SChooserTableWidget::CopySelection()
	{
		if (HasRowsSelected() || HasGroupsSelected())
		{
			ChooserViewModel->CopyRows(ChooserViewModel->GetSelectedRows(), GetSelectedGroupIndices());
		}
		else if(HasColumnSelected())
		{
			ChooserViewModel->CopyColumn(GetSelectedColumn());
		}
	}

	void SChooserTableWidget::CutSelection()
	{
		if (HasRowsSelected() || HasGroupsSelected())
		{
			// DeleteSelection deletes the selected groups as well as the rows.
			CopySelection();
			DeleteSelection();
		}
		else if(HasColumnSelected())
		{
			int ColumnIndex = GetSelectedColumn();
			ChooserViewModel->CopyColumn(ColumnIndex);
			ChooserViewModel->DeleteColumn(ColumnIndex);
		}
	}

	bool SChooserTableWidget::CanPaste() const
	{
		return ChooserViewModel->CanPaste();
	}

	void SChooserTableWidget::Paste()
	{
		// With only groups selected (right-clicking a group selects it), paste at the end of the last selected group.
		int32 TargetGroupIndex = INDEX_NONE;
		if (!HasRowsSelected())
		{
			for (int32 GroupIndex : GetSelectedGroupIndices())
			{
				TargetGroupIndex = FMath::Max(TargetGroupIndex, GroupIndex);
			}
		}
		ChooserViewModel->Paste(TargetGroupIndex);
	}

	
	bool SChooserTableWidget::CanMoveRowsUp()
	{
		return ChooserViewModel->CanMoveRowsUp(ChooserViewModel->GetSelectedRows());
	}

	TArray<int32> SChooserTableWidget::GetSelectedResultRows() const
	{
		const UChooserTable* Chooser = ChooserViewModel->GetChooser();
		TArray<int32> Rows;
		for (int32 SelectedRow : ChooserViewModel->GetSelectedRows())
		{
			if (Chooser->ResultsStructs.IsValidIndex(SelectedRow))
			{
				Rows.AddUnique(SelectedRow);
			}
		}
		Rows.Sort();
		return Rows;
	}

	void SChooserTableWidget::MoveSelectedRows(int32 (*MoveFunction)(UChooserTable*, TConstArrayView<int32>))
	{
		const TArray<int32> SelectedRows = GetSelectedResultRows();
		if (SelectedRows.IsEmpty())
		{
			return;
		}

		UChooserTable* Chooser = ChooserViewModel->GetChooser();
		int32 FirstMovedRow;
		{
			const FScopedTransaction Transaction(LOCTEXT("Move Row(s)", "Move Row(s)"));
			Chooser->Modify(true);
			FirstMovedRow = MoveFunction(Chooser, SelectedRows);
			Chooser->PostEditChange();
		}

		ChooserViewModel->RefreshAll();

		if (FirstMovedRow != INDEX_NONE)
		{
			// The moved rows always end up contiguous, so keep them selected at their new indices.
			TArray<int32> MovedRows;
			for (int32 Offset = 0; Offset < SelectedRows.Num(); Offset++)
			{
				MovedRows.Add(FirstMovedRow + Offset);
			}
			SelectRows(MovedRows);
		}
	}

	void SChooserTableWidget::MoveRowsUp()
	{
		MoveSelectedRows(&TableEditing::MoveRowsUp);
	}

	bool SChooserTableWidget::CanMoveRowsDown()
	{
		return ChooserViewModel->CanMoveRowsDown(ChooserViewModel->GetSelectedRows());
	}

	void SChooserTableWidget::MoveRowsDown()
	{
		MoveSelectedRows(&TableEditing::MoveRowsDown);
	}

	bool SChooserTableWidget::CanMoveColumnLeft()
	{
		return ChooserViewModel->CanMoveColumnLeft(GetSelectedColumn());
	}

	void SChooserTableWidget::MoveColumnLeft()
	{
		ChooserViewModel->MoveColumnLeft(GetSelectedColumn());
	}

	bool SChooserTableWidget::CanMoveColumnRight()
	{
		return ChooserViewModel->CanMoveColumnRight(GetSelectedColumn());
	}

	void SChooserTableWidget::MoveColumnRight()
	{
		ChooserViewModel->MoveColumnRight(GetSelectedColumn());
	}

	void SChooserTableWidget::BindCommands(TSharedPtr<FUICommandList> InCommandList)
	{
		CommandList = InCommandList;

		const FChooserTableEditorCommands& Commands = FChooserTableEditorCommands::Get();

		CommandList->MapAction(
			Commands.EditChooserSettings,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::SelectRootProperties));
		
		CommandList->MapAction(
			Commands.AutoPopulateAll,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::AutoPopulateAll));
		
		CommandList->MapAction(
			Commands.RemoveDisabledData,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::RemoveDisabledData));
		
		CommandList->MapAction(
			FGenericCommands::Get().Delete,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::DeleteSelection),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::HasAnySelection)
			);

		CommandList->MapAction(
			Commands.AddGroup,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::AddGroup),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CanAddGroup),
			FIsActionChecked(),
			FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasRowsSelected)
			);

		CommandList->MapAction(
			Commands.SelectGroupRows,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::SelectGroupRows),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::HasGroupsSelected),
			FIsActionChecked(),
			FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasGroupsSelected)
			);

		CommandList->MapAction(
			FGenericCommands::Get().Rename,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::RenameGroup),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CanRenameGroup),
			FIsActionChecked(),
			FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasGroupsSelected)
			);

		CommandList->MapAction(
			FGenericCommands::Get().Duplicate,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::DuplicateSelection),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::HasSelection)
			);

		CommandList->MapAction(
			Commands.AutoPopulateSelection,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::AutoPopulateSelection),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CanAutoPopulateSelection),
			FGetActionCheckState(),FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasSelection)
			);
		
		CommandList->MapAction(
			Commands.Disable,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::ToggleDisableSelection),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::HasSelection),
			FIsActionChecked::CreateSP(SharedThis(this), &SChooserTableWidget::IsSelectionDisabled),
			FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasSelection)
			);

		CommandList->MapAction(
			FGenericCommands::Get().Copy,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CopySelection),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::HasAnySelection));

		CommandList->MapAction(
			FGenericCommands::Get().Cut,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CutSelection),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::HasAnySelection));
		
		CommandList->MapAction(
			FGenericCommands::Get().Paste,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::Paste),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CanPaste));
		
		CommandList->MapAction(
			Commands.MoveUp,
			FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::MoveRowsUp),
			FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CanMoveRowsUp),
			FIsActionChecked(),
			FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasRowsSelected)
			);
		
		CommandList->MapAction(
				Commands.MoveDown,
				FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::MoveRowsDown),
				FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CanMoveRowsDown),
				FIsActionChecked(),
				FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasRowsSelected)
				);
		
		CommandList->MapAction(
				Commands.MoveLeft,
				FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::MoveColumnLeft),
				FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CanMoveColumnLeft),
				FIsActionChecked(),
				FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasColumnSelected)
				);

		CommandList->MapAction(
				Commands.MoveRight,
				FExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::MoveColumnRight),
				FCanExecuteAction::CreateSP(SharedThis(this), &SChooserTableWidget::CanMoveColumnRight),
				FIsActionChecked(),
				FIsActionButtonVisible::CreateSP(SharedThis(this), &SChooserTableWidget::HasColumnSelected)
				);
	}

}

#undef LOCTEXT_NAMESPACE
