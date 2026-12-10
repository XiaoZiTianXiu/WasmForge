// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "ChooserTableEditorLibrary.generated.h"

#define UE_API CHOOSEREDITOR_API

class UChooserSignature;
class UChooserTable;

/**
 * Editor scripting (Python / Editor Utility Blueprint) access to everything the Chooser Table editor can do.
 *
 * Column, Result, Parameter and Column Input types are specified by type name, so that types implemented in other plugins are supported.
 * Type names can be full paths ("/Script/Chooser.BoolColumn"), short names ("BoolColumn"), or display names ("Bool").
 * Use the GetAvailable...Types functions to list the valid type names.
 *
 * Values (cells, properties) are read and written as strings in Unreal text format (the same format used by copy/paste in the details panel).
 * Property paths are '.' separated property names, with optional [Index] for array elements or [Key] for map values, and step into the
 * contents of instanced structs automatically (eg "InputValue.Binding.DisplayName").  An empty path refers to the whole struct.
 *
 * All row and column indices are 0 based.  Functions which take a UChooserTable work on nested choosers too, operating on the nested table.
 * Every successful edit is one undoable transaction, and refreshes any open Chooser editors.
 * Failures are logged as warnings, and return false, INDEX_NONE, or empty values.  A failed call changes nothing: it doesn't modify the asset,
 * create a transaction, or affect an outer transaction the script has opened (eg with unreal.ScopedEditorTransaction).
 */
UCLASS(MinimalAPI)
class UChooserTableEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// ---- Type discovery ----

	/** Returns the full path names of all available Column types */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Types")
	static UE_API TArray<FString> GetAvailableColumnTypes();

	/** Returns the full path names of all available Result (row) types */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Types")
	static UE_API TArray<FString> GetAvailableResultTypes();

	/** Returns the full path names of all available Parameter types */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Types")
	static UE_API TArray<FString> GetAvailableParameterTypes();

	/** Returns the full path names of all Input types which can be assigned to the specified column */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Types", meta = (ScriptMethod))
	static UE_API TArray<FString> GetAvailableColumnInputTypes(UChooserTable* Chooser, int32 ColumnIndex);

	// ---- Signature (Result Type, Result Class, Parameters) ----
	// These work on Chooser Tables and Chooser Signature assets.  Nested choosers redirect to their root chooser.
	// Editing fails if the signature is inherited from a referenced Signature asset - edit that asset instead, or clear the reference with SetSignatureAsset.

	/** Returns the Signature asset the signature is inherited from, or null if it uses its own Result Type, Result Class and Parameters */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API UChooserSignature* GetSignatureAsset(UChooserSignature* Signature);

	/** Inherit the signature from a Chooser Signature asset, or pass null to go back to using the local Result Type, Result Class and Parameters */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API bool SetSignatureAsset(UChooserSignature* Signature, UChooserSignature* SignatureAsset);

	/** Returns the name of the result type: "ObjectResult", "ClassResult" or "NoPrimaryResult" */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API FString GetResultType(UChooserSignature* Signature);

	/** Set the result type: "ObjectResult", "ClassResult" or "NoPrimaryResult" */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API bool SetResultType(UChooserSignature* Signature, const FString& ResultType);

	/** Returns the Result Class (the type of object returned, or the parent class of classes returned) */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API UClass* GetResultClass(UChooserSignature* Signature);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API bool SetResultClass(UChooserSignature* Signature, UClass* ResultClass);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API int32 GetNumParameters(UChooserSignature* Signature);

	/** Add a parameter of the given type (eg "ContextObjectTypeClass").  Returns the new parameter index. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API int32 AddParameter(UChooserSignature* Signature, const FString& ParameterType);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API bool RemoveParameter(UChooserSignature* Signature, int32 ParameterIndex);

	/** Returns the full path name of the parameter's type */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API FString GetParameterType(UChooserSignature* Signature, int32 ParameterIndex);

	/** Get a parameter property by path (eg "Class", "Struct", "Direction") */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API FString GetParameterProperty(UChooserSignature* Signature, int32 ParameterIndex, const FString& PropertyPath);

	/** Set a parameter property by path (eg "Class", "/Script/Engine.Character") */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Signature", meta = (ScriptMethod))
	static UE_API bool SetParameterProperty(UChooserSignature* Signature, int32 ParameterIndex, const FString& PropertyPath, const FString& Value);

	// ---- Columns ----

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API int32 GetNumColumns(UChooserTable* Chooser);

	/** Returns the full path name of the column's type */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API FString GetColumnType(UChooserTable* Chooser, int32 ColumnIndex);

	/**
	 * Add a column of the given type (eg "BoolColumn", "OutputFloatColumn").
	 * Columns are placed the same way as the editor places them (filters, then outputs, then randomize).
	 * Returns the index of the new column.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API int32 AddColumn(UChooserTable* Chooser, const FString& ColumnType);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API bool DeleteColumn(UChooserTable* Chooser, int32 ColumnIndex);

	/** Move a column so that it ends up at (approximately) NewIndex.  Columns can't be moved after a randomize column.  Returns the column's new index. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API int32 MoveColumn(UChooserTable* Chooser, int32 ColumnIndex, int32 NewIndex);

	/** Duplicate a column (including cell data), inserting the copy after it.  Returns the index of the copy. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API int32 DuplicateColumn(UChooserTable* Chooser, int32 ColumnIndex);

	/**
	 * Copy a column (including cell data, matched to rows by index) to another chooser - or the same chooser, a nested chooser, or a chooser in another asset.
	 * The copy is inserted before InsertIndex (or at the end if InsertIndex is INDEX_NONE), but never after a randomize column.
	 * The column's input binding keeps its parameter index, so the target should have compatible parameters.
	 * Returns the index of the new column in TargetChooser.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API int32 CopyColumn(UChooserTable* Chooser, int32 ColumnIndex, UChooserTable* TargetChooser, int32 InsertIndex = -1);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API bool IsColumnDisabled(UChooserTable* Chooser, int32 ColumnIndex);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API bool SetColumnDisabled(UChooserTable* Chooser, int32 ColumnIndex, bool bDisabled);

	/** Returns the full path name of the column's input type (eg "/Script/Chooser.BoolContextProperty") */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API FString GetColumnInputType(UChooserTable* Chooser, int32 ColumnIndex);

	/** Change the column's input type.  Must be one of the types returned by GetAvailableColumnInputTypes. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API bool SetColumnInputType(UChooserTable* Chooser, int32 ColumnIndex, const FString& InputType);

	/**
	 * Bind the column's input to a property of a parameter.  The same rules as the editor's binding menu apply:
	 * properties must be blueprint visible and of a type the input supports, the chain can only step through struct properties or
	 * thread safe functions which return objects, and functions must be blueprint callable, thread safe, and take no parameters.
	 * @param ParameterIndex	index of the class or struct parameter to read from (or write to)
	 * @param PropertyChain		names of the properties (or functions) to follow from the parameter, eg ["Speed"] or ["MyStruct", "MyFloat"].
	 *							Empty to bind directly to the parameter itself (supported by struct inputs).
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API bool SetColumnInputBinding(UChooserTable* Chooser, int32 ColumnIndex, int32 ParameterIndex, const TArray<FName>& PropertyChain);

	/** Get the parameter index and property chain the column's input is bound to.  Returns false if the input has no property binding. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API bool GetColumnInputBinding(UChooserTable* Chooser, int32 ColumnIndex, int32& OutParameterIndex, TArray<FName>& OutPropertyChain);

	/** Get any column property by path (eg "DefaultRowValue", "InputValue.Binding.DisplayName") */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API FString GetColumnProperty(UChooserTable* Chooser, int32 ColumnIndex, const FString& PropertyPath);

	/** Set any column property by path (eg "DefaultRowValue") */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API bool SetColumnProperty(UChooserTable* Chooser, int32 ColumnIndex, const FString& PropertyPath, const FString& Value);

	/** Fill in the column's cell values (including the fallback) from each row's result, for columns which support it */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Columns", meta = (ScriptMethod))
	static UE_API bool AutoPopulateColumn(UChooserTable* Chooser, int32 ColumnIndex);

	// ---- Rows ----

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API int32 GetNumRows(UChooserTable* Chooser);

	/**
	 * Add a row at the end of the table, with a result of the given type (eg "AssetChooser", "SoftAssetChooser", "EvaluateChooser").
	 * ResultType may be empty for choosers with no primary result.  Returns the new row index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API int32 AddRow(UChooserTable* Chooser, const FString& ResultType);

	/**
	 * Insert a row before RowIndex, or at the end if RowIndex == GetNumRows.
	 * The new row joins the group of the row it is inserted before.
	 * Returns the new row index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API int32 InsertRow(UChooserTable* Chooser, int32 RowIndex, const FString& ResultType);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API bool DeleteRows(UChooserTable* Chooser, const TArray<int32>& RowIndices);

	/** Move a row so that it ends up at NewIndex.  Returns false if either index is invalid. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API bool MoveRow(UChooserTable* Chooser, int32 RowIndex, int32 NewIndex);

	/**
	 * Move rows (keeping their relative order) so that they are inserted before TargetIndex, which is a row index from before the move
	 * (GetNumRows to move them to the end).  Like dragging rows in the editor.  Returns the new index of the first moved row.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API int32 MoveRows(UChooserTable* Chooser, const TArray<int32>& RowIndices, int32 TargetIndex);

	/**
	 * Duplicate rows (results and cell data) and insert the copies after the last of the rows, in that row's group.
	 * Nested choosers are deep copied.
	 * Returns the index of the first copy.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API int32 DuplicateRows(UChooserTable* Chooser, const TArray<int32>& RowIndices);

	/**
	 * Copy rows to another chooser - or the same chooser, a nested chooser, or a chooser in another asset - like copy/paste in the editor.
	 * Cell data is copied in to columns which match by type and input name, and columns are added for the cell data which doesn't match.
	 * Nested choosers are deep copied.  Column bindings keep their parameter indices, so the target should have compatible parameters.
	 * @param InsertIndex		insert the rows before this row in TargetChooser, or at the end if INDEX_NONE
	 * @param bIncludeFallback	also copy the fallback result and fallback cell values (replacing TargetChooser's fallback)
	 * Returns the index of the first copied row in TargetChooser.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API int32 CopyRows(UChooserTable* Chooser, const TArray<int32>& RowIndices, UChooserTable* TargetChooser, int32 InsertIndex = -1, bool bIncludeFallback = false);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API bool IsRowDisabled(UChooserTable* Chooser, int32 RowIndex);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API bool SetRowDisabled(UChooserTable* Chooser, int32 RowIndex, bool bDisabled);

	/** Returns the full path name of the row's result type */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API FString GetRowResultType(UChooserTable* Chooser, int32 RowIndex);

	/** Replace the row's result with a new (default) result of the given type.  Cell data is kept, and auto populating columns are updated (like in the editor). */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API bool SetRowResultType(UChooserTable* Chooser, int32 RowIndex, const FString& ResultType);

	/** Get a property of the row's result by path (eg "Asset") */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API FString GetRowResultProperty(UChooserTable* Chooser, int32 RowIndex, const FString& PropertyPath);

	/** Set a property of the row's result by path (eg "Asset", "/Game/Anims/Run.Run").  Auto populating columns are updated for the row (like in the editor). */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API bool SetRowResultProperty(UChooserTable* Chooser, int32 RowIndex, const FString& PropertyPath, const FString& Value);

	/** Fill in all auto populating columns' cell values for the given rows (and optionally the fallback), from each row's result */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API bool AutoPopulateRows(UChooserTable* Chooser, const TArray<int32>& RowIndices, bool bIncludeFallback = false);

	/** Fill in all auto populating columns' cell values for every row and the fallback (Auto Populate All in the editor) */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Rows", meta = (ScriptMethod))
	static UE_API bool AutoPopulateAll(UChooserTable* Chooser);

	// ---- Groups ----
	// Groups are editor-only named header rows.
	// Groups organize the table and do not affect evaluation.
	// Groups are sorted by row index.
	// Each group contains the rows from its row index up to the next group's row index.
	// Rows before the first group are in no group.
	// Row edits keep groups attached to their rows.

	/** Returns the number of groups. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API int32 GetNumGroups(UChooserTable* Chooser);

	/**
	 * Add a group starting at RowIndex, after any groups that already start there.
	 * Pass GetNumRows for an empty group at the end.
	 * Returns the new group index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API int32 AddGroup(UChooserTable* Chooser, int32 RowIndex, const FString& GroupName);

	/**
	 * Delete a group and keep its rows.
	 * The rows join the previous group, or no group if the deleted group was the first.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API bool DeleteGroup(UChooserTable* Chooser, int32 GroupIndex);

	/** Returns the name shown in the group's header row. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API FString GetGroupName(UChooserTable* Chooser, int32 GroupIndex);

	/** Rename a group. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API bool SetGroupName(UChooserTable* Chooser, int32 GroupIndex, const FString& GroupName);

	/** Returns whether the group is expanded in the editor. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API bool IsGroupExpanded(UChooserTable* Chooser, int32 GroupIndex);

	/** Expand or collapse the group in the editor. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API bool SetGroupExpanded(UChooserTable* Chooser, int32 GroupIndex, bool bExpanded);

	/** Returns the index of the first row in the group. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API int32 GetGroupRowIndex(UChooserTable* Chooser, int32 GroupIndex);

	/**
	 * Change the first row of a group, or pass GetNumRows to move it to the end.
	 * Groups stay sorted, so the group's index can change.
	 * Returns the group's new index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API int32 SetGroupRowIndex(UChooserTable* Chooser, int32 GroupIndex, int32 RowIndex);

	/**
	 * Add a row with a result of the given type at the end of a group, like the group's + button in the editor.
	 * Returns the new row index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API int32 AddRowToGroup(UChooserTable* Chooser, int32 GroupIndex, const FString& ResultType);

	/** Returns the indices of the rows in a group. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API TArray<int32> GetGroupRows(UChooserTable* Chooser, int32 GroupIndex);

	/** Returns the index of the group containing a row, or INDEX_NONE if the row is before the first group. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Groups", meta = (ScriptMethod))
	static UE_API int32 GetRowGroup(UChooserTable* Chooser, int32 RowIndex);

	// ---- Cells ----

	/** Get a cell value, in the same format shown in the details panel when the row is selected */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Cells", meta = (ScriptMethod))
	static UE_API FString GetCellValue(UChooserTable* Chooser, int32 ColumnIndex, int32 RowIndex);

	/** Set a cell value, in the same format shown in the details panel when the row is selected */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Cells", meta = (ScriptMethod))
	static UE_API bool SetCellValue(UChooserTable* Chooser, int32 ColumnIndex, int32 RowIndex, const FString& Value);

	/** Returns the C++ type of a cell's value, to help with formatting values for SetCellValue */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Cells", meta = (ScriptMethod))
	static UE_API FString GetCellValueType(UChooserTable* Chooser, int32 ColumnIndex, int32 RowIndex);

	// ---- Fallback ----

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Fallback", meta = (ScriptMethod))
	static UE_API bool HasFallback(UChooserTable* Chooser);

	/**
	 * Add a fallback result (used when no rows pass all filters) of the given type, or replace the existing fallback result.
	 * ResultType may be empty for choosers with no primary result.  Auto populating columns are updated for the fallback.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Fallback", meta = (ScriptMethod))
	static UE_API bool SetFallbackResultType(UChooserTable* Chooser, const FString& ResultType);

	/**
	 * Remove the fallback result.  Like deleting the fallback row in the editor, the output columns' fallback cell values are kept,
	 * and will be used again if a fallback result is added.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Fallback", meta = (ScriptMethod))
	static UE_API bool RemoveFallback(UChooserTable* Chooser);

	/** Returns the full path name of the fallback result type, or empty if there is no fallback */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Fallback", meta = (ScriptMethod))
	static UE_API FString GetFallbackResultType(UChooserTable* Chooser);

	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Fallback", meta = (ScriptMethod))
	static UE_API FString GetFallbackResultProperty(UChooserTable* Chooser, const FString& PropertyPath);

	/** Set a property of the fallback result by path.  Auto populating columns are updated for the fallback. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Fallback", meta = (ScriptMethod))
	static UE_API bool SetFallbackResultProperty(UChooserTable* Chooser, const FString& PropertyPath, const FString& Value);

	/** Get a fallback cell value.  Only output columns have fallback values. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Fallback", meta = (ScriptMethod))
	static UE_API FString GetFallbackCellValue(UChooserTable* Chooser, int32 ColumnIndex);

	/** Set a fallback cell value.  Only output columns have fallback values. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Fallback", meta = (ScriptMethod))
	static UE_API bool SetFallbackCellValue(UChooserTable* Chooser, int32 ColumnIndex, const FString& Value);

	// ---- Nested choosers and objects ----

	/**
	 * Create a nested chooser as the result of a row.
	 * Pass INDEX_NONE as RowIndex to add a new row for it.
	 * Pass NAME_None as Name to use "NestedChooser".
	 * A Name already used in Chooser gets a unique suffix.
	 * Returns null and logs a warning when Name contains a character from INVALID_OBJECTNAME_CHARACTERS, such as a space or a full stop.
	 */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Nested", meta = (ScriptMethod))
	static UE_API UChooserTable* CreateNestedChooser(UChooserTable* Chooser, int32 RowIndex, FName Name);

	/** Returns all nested choosers in the root chooser's asset */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Nested", meta = (ScriptMethod))
	static UE_API TArray<UChooserTable*> GetNestedChoosers(UChooserTable* Chooser);

	/** Returns all nested objects in the root chooser's asset: nested choosers, and objects owned by columns (eg PoseSearch databases) */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Nested", meta = (ScriptMethod))
	static UE_API TArray<UObject*> GetNestedObjects(UChooserTable* Chooser);

	/** Delete a nested chooser or other nested object from the chooser's asset, clearing all references to it */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Nested", meta = (ScriptMethod))
	static UE_API bool DeleteNestedObject(UChooserTable* Chooser, UObject* NestedObject);

	/** Rename a nested chooser or other nested object.  Fails if the name is already used. */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Nested", meta = (ScriptMethod))
	static UE_API bool RenameNestedObject(UChooserTable* Chooser, UObject* NestedObject, FName NewName);

	/** Returns the root chooser (the asset) for a nested chooser, or the chooser itself */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing|Nested", meta = (ScriptMethod))
	static UE_API UChooserTable* GetRootChooser(UChooserTable* Chooser);

	/** Delete all disabled rows and columns (and columns whose type isn't loaded) */
	UFUNCTION(BlueprintCallable, Category = "Chooser|Editing", meta = (ScriptMethod))
	static UE_API bool RemoveDisabledData(UChooserTable* Chooser);
};

#undef UE_API
