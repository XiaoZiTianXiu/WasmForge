// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FProperty;
class UChooserTable;
class UFunction;
class UObject;
class UScriptStruct;
class UStruct;
struct FBindingChainElement;
struct FChooserColumnBase;
struct FInstancedStruct;

// Non-UI chooser table editing operations, shared between the chooser table editor and the editor scripting library.
// None of these functions open transactions, call Modify/PostEditChange, or broadcast change delegates - callers are responsible for that.
namespace UE::ChooserEditor::TableEditing
{
	// Add a new column of ColumnType, at the position the editor would place it:
	// randomize columns go last (only one allowed), output columns go before any randomize column, filter columns go before outputs.
	// Returns the index of the new column, or INDEX_NONE if no column was added.
	int32 AddColumn(UChooserTable* Chooser, const UScriptStruct* ColumnType);

	// Move a column to TargetIndex (an insertion index, from before the column is removed), never placing a column after a randomize column.
	// Returns the final index of the moved column.
	int32 MoveColumn(UChooserTable* Chooser, int32 SourceIndex, int32 TargetIndex);

	// Duplicate a column, including its cell data, inserting the copy after it.  Returns the index of the copy.
	int32 DuplicateColumn(UChooserTable* Chooser, int32 ColumnIndex);

	// Copy rows [0, NumRows) and the fallback value from Source to Target (which must be the same column type), replacing Target's cell data.
	// Goes through CopyRow/CopyFallback rather than copying the column struct, because columns can hold per row references which must be
	// re-created for the target chooser (eg PoseSearch columns null their Database references when copied).
	void CopyColumnData(FChooserColumnBase& Target, FChooserColumnBase& Source, int32 NumRows);

	// Delete rows (including ChooserColumn_SpecialIndex_Fallback to remove the fallback result) from the chooser and all its columns.
	// Fallback cell values are kept (as they are when deleting the fallback row in the editor).
	// Shifts Groups so each group keeps its rows.
	// Returns RowIndexToRemember, adjusted for any rows deleted before it.
	int32 DeleteRows(UChooserTable* Chooser, TConstArrayView<int32> RowsToDelete, int32 RowIndexToRemember = 0);

	// Move rows (keeping their relative order) so that they are inserted before TargetIndex (an index from before the move, or NumRows for the end).
	// bJoinPreviousGroup and TargetGroupIndex choose the group the moved rows join, as for ShiftGroupsForInsertedRows.
	// TargetGroupIndex is an index in Groups, which moving rows never changes.
	// Returns the new index of the first moved row.
	int32 MoveRows(UChooserTable* Chooser, TConstArrayView<int32> RowIndices, int32 TargetIndex, bool bJoinPreviousGroup = false, int32 TargetGroupIndex = INDEX_NONE);

	// Returns true if Move Up can move the rows: the first row isn't row 0, or a group starts at row 0 for the rows to leave.
	// Invalid rows, such as ChooserColumn_SpecialIndex_Fallback, are ignored.
	bool CanMoveRowsUp(const UChooserTable* Chooser, TConstArrayView<int32> RowIndices);

	// Returns true if Move Down can move the rows: the last row isn't the last row of the table, or an empty group at the end can take it.
	// Invalid rows, such as ChooserColumn_SpecialIndex_Fallback, are ignored.
	bool CanMoveRowsDown(const UChooserTable* Chooser, TConstArrayView<int32> RowIndices);

	// Move rows up by one row, as the editor's Move Up command does, gathering non-contiguous rows together.
	// When a group starts at the first row, the rows leave that group for the previous one instead, and keep their position.
	// Returns the new index of the first moved row, or INDEX_NONE if the rows can't move up.
	// The moved rows always end up contiguous.
	int32 MoveRowsUp(UChooserTable* Chooser, TConstArrayView<int32> RowIndices);

	// Move rows down by one row, as the editor's Move Down command does, gathering non-contiguous rows together.
	// When a group starts right after the last row, the rows join that group instead, and keep their position.
	// Returns the new index of the first moved row, or INDEX_NONE if the rows can't move down.
	// The moved rows always end up contiguous.
	int32 MoveRowsDown(UChooserTable* Chooser, TConstArrayView<int32> RowIndices);

	// Make sure DisabledRows and each column have the same number of row datas as there are results
	void SyncRowCounts(UChooserTable* Chooser);

	// Insert a row with the given result before InsertIndex, adding its entry in DisabledRows and in every column.
	// Groups don't shift, so callers follow this with ShiftGroupsForInsertedRows.
	void InsertRow(UChooserTable* Chooser, int32 InsertIndex, FInstancedStruct&& Result);

	// Shifts Groups so each group keeps its rows when NumRows rows are inserted at InsertIndex.
	// Groups starting after InsertIndex always shift.
	// With a valid TargetGroupIndex, groups starting at InsertIndex shift when they come after TargetGroupIndex, so the new rows join it.
	// TargetGroupIndex is the only way to insert into an empty group, which shares its row index with the next group.
	// Otherwise groups starting at InsertIndex shift only when bJoinPreviousGroup is true, so the new rows join the group of the row before.
	void ShiftGroupsForInsertedRows(UChooserTable* Chooser, int32 InsertIndex, int32 NumRows, bool bJoinPreviousGroup, int32 TargetGroupIndex = INDEX_NONE);

	// Add a group whose first row is RowIndex, clamped to [0, NumRows], after any existing groups starting at the same row.
	// Returns the index of the new group.
	int32 AddGroup(UChooserTable* Chooser, int32 RowIndex, const FString& GroupName);

	// Delete a group and keep its rows.
	// The rows join the previous group, or no group if the deleted group was the first.
	bool DeleteGroup(UChooserTable* Chooser, int32 GroupIndex);

	// Change the first row of a group, clamped to [0, NumRows], and keep Groups sorted.
	// Returns the group's new index.
	int32 SetGroupRowIndex(UChooserTable* Chooser, int32 GroupIndex, int32 RowIndex);

	// Returns the index of the group containing RowIndex.
	// Returns INDEX_NONE if RowIndex is before the first group or is not a valid row.
	int32 FindGroupForRow(const UChooserTable* Chooser, int32 RowIndex);

	// Get the range of rows [OutFirstRow, OutEndRow) in a group.
	// Sets both to 0 if GroupIndex is invalid.
	void GetGroupRowRange(const UChooserTable* Chooser, int32 GroupIndex, int32& OutFirstRow, int32& OutEndRow);

	// Insert a row with the given result at the end of a group, including an empty group which shares its row index with the next group.
	// Returns the new row's index, or INDEX_NONE if GroupIndex isn't valid.
	int32 AddRowToGroup(UChooserTable* Chooser, int32 GroupIndex, FInstancedStruct&& Result);

	// Returns false if a column's cell data doesn't cover RowIndex (ie the chooser needs SyncRowCounts).
	// Only detectable for columns which report their RowValuesPropertyName, others are assumed to be in sync.
	bool HasRowData(FInstancedStruct& ColumnData, int32 RowIndex);

	// Choosers already duplicated during one copy operation, so that choosers referenced from several rows stay shared in the copy
	using FDuplicatedChoosers = TMap<const UChooserTable*, UChooserTable*>;

	// Deep copy a nested chooser into NewOuter, registering it (and any choosers nested inside it) with NewOuter's root chooser.
	// The copy keeps the source's name if it's available.
	// bReuseExistingByName: if NewOuter's root already has a nested chooser with the same name, use it instead of making a copy.  The editor's
	// paste relies on this to move rows (it deletes the rows, then pastes a clipboard copy of them, which must refer to the original choosers).
	UChooserTable* DuplicateNestedChooser(UChooserTable* Chooser, UChooserTable* NewOuter, FDuplicatedChoosers& DuplicatedChoosers, bool bReuseExistingByName = false);

	// Copy rows (which may include ChooserColumn_SpecialIndex_Fallback) or a column into a new transient "clipboard" chooser, which can be
	// pasted into any chooser with Paste.  The clipboard holds its own copies of any nested choosers, and a snapshot of the source's signature.
	// GroupIndices are groups to copy too, with their first rows remapped to the copied rows.
	// Copying groups copies only their names and expansion state, not the rows in them.
	// A clipboard with groups and no rows or fallback holds no columns either.
	UChooserTable* CopyRowsToClipboard(UChooserTable* Chooser, TConstArrayView<int32> RowIndices, TConstArrayView<int32> GroupIndices = {});
	UChooserTable* CopyColumnToClipboard(UChooserTable* Chooser, int32 ColumnIndex);

	struct FPasteResult
	{
		// rows inserted
		int32 FirstRow = INDEX_NONE;
		int32 NumRows = 0;
		bool bPastedFallback = false;

		// columns inserted (when pasting a column)
		int32 FirstColumn = INDEX_NONE;
		int32 NumColumns = 0;

		// Indices in Groups of the pasted groups.
		int32 FirstGroup = INDEX_NONE;
		int32 NumGroups = 0;
	};

	// Paste the contents of a clipboard chooser.
	// Pasting rows inserts them before RowInsertIndex, copies cell data in to columns which match by type and input name, and adds columns for
	// the cell data which doesn't match an existing column.  Pasting a column inserts it before ColumnInsertIndex (but never after a randomize column).
	// Column bindings' parameter indices are not remapped, so the target should have compatible parameters.
	// Nested choosers are copied as for DuplicateNestedChooser.
	// bJoinPreviousGroup and TargetGroupIndex choose the group the pasted rows join, as for ShiftGroupsForInsertedRows.
	// A valid TargetGroupIndex requires RowInsertIndex to be inside the group or at its end.
	// Pasted groups go right after the group the pasted rows join, with their first rows offset to the pasted rows.
	// A pasted group holds every row after its first row up to the next header, so pasting a group inside another group splits it.
	FPasteResult Paste(UChooserTable* Chooser, UChooserTable* PastedContent, int32 RowInsertIndex, int32 ColumnInsertIndex, bool bReuseNestedChoosersByName = false,
		bool bJoinPreviousGroup = false, int32 TargetGroupIndex = INDEX_NONE);

	// Find a struct type by full path name ("/Script/Chooser.BoolColumn"), short name ("BoolColumn" or "FBoolColumn"),
	// or display name ("Bool"), which must be a child of RequiredBase (and not RequiredBase itself).
	const UScriptStruct* FindStructType(const FString& TypeName, const UScriptStruct* RequiredBase, FString& OutError);

	// All non-hidden struct types deriving from Base, as full path names
	TArray<FString> GetAvailableTypes(const UScriptStruct* Base);

	// Get or Set a property value in Unreal text format, by property path.
	// Paths are '.' separated property names, with optional [Index] for array or static array elements, or [Key] for map values.
	// Paths step transparently into the contents of FInstancedStruct properties.
	// An empty path refers to the whole struct (Struct must then be a UScriptStruct).
	bool ExportPropertyPath(const UStruct* Struct, const void* Memory, const FString& Path, UObject* Owner, FString& OutValue, FString& OutError);

	// Import validates the value (by importing it in to a temporary value) before writing anything.  On failure nothing is changed, and
	// BeforeWrite isn't called.  On success, BeforeWrite is called (eg to open a transaction) and then the value is imported in place - values
	// are never copied, since some types don't copy all their data (eg PoseSearch columns).
	bool ImportPropertyPath(const UStruct* Struct, void* Memory, const FString& Path, UObject* Owner, const FString& Value, FString& OutError, TFunctionRef<void()> BeforeWrite);

	// The rules the editor's binding menus use to decide what a chooser property binding can bind to.
	// TypeFilter and bAllowFunctions come from the binding property's BindingType and BindingAllowFunctions metadata.
	struct FBindingFilter
	{
		FString TypeFilter;
		bool bAllowFunctions = true;

		explicit FBindingFilter(const FString& InTypeFilter, bool bInAllowFunctions = true);

		// Can the binding's value be this property (or function return value)
		bool CanBindProperty(const FProperty* Property) const;
		// Can the binding's value be the return value of this member function (which must take no parameters)
		bool CanBindFunction(const UFunction* Function) const;
		// Can the binding refer directly to a struct parameter of this type
		bool CanBindToContextStruct(const UStruct* StructType) const;

		// Can a property be used in a binding chain at all (bindings only see blueprint visible, non editor only properties)
		static bool CanAccessProperty(const FProperty* Property);
		// Can a member function be called by a binding (blueprint callable, thread safe, no parameters)
		static bool CanCallFunction(const UFunction* Function);

	private:
		FString AlternateTypeFilter;
	};

	// Validate a binding chain from a context parameter's type, through a property chain, and convert it to the property access editor's format.
	// Intermediate links must be struct properties, or functions returning objects (bindings can't follow object properties directly).
	// An empty PropertyChain binds directly to the parameter, which only struct parameters support.
	bool ResolveBindingChain(const FBindingFilter& Filter, const UStruct* ContextType, bool bContextIsStruct, int32 ContextMenuIndex,
		TConstArrayView<FName> PropertyChain, TArray<FBindingChainElement>& OutBindingChain, FString& OutError);
}
