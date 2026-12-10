// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "DataTableToolset.generated.h"

class UAsyncImportResult;
class UDataTable;
class UScriptStruct;
class FJsonObject;
class FJsonValue;

/**
 * Creates, imports, and edits DataTable assets.
 */
UCLASS(BlueprintType, MinimalAPI)
class UDataTableToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Finds structs that can be used as a DataTable schema.
	 * @param StructName If set, will filter structs by name using wildcard match.
	 * @return Structs usable as a DataTable schema that match the criteria.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "DataTableToolset")
	static TArray<FSoftObjectPath> SearchRowStructs(const FString& StructName = TEXT("*"));

	/**
	 * Imports a file from disk as a DataTable asset.
	 * The file's columns must match the property names in Schema. Use SearchRowStructs to
	 * discover usable schema structs.
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @param SourceFile The absolute path to the source file on disk.
	 * @param Schema The struct that defines the columns of the table. Must derive from
	 *        TableRowBase, or be a user-defined struct asset.
	 * @param bReplaceExisting Overwrite an existing DataTable of the same name instead of failing. A
	 *        file the CSV reader cannot read fails the import and leaves the existing table untouched.
	 *        The table is refilled in place, so references to it stay valid; Schema must match
	 *        the existing table's schema.
	 * @param bSave Save the imported asset; otherwise it is left unsaved.
	 * @return The assets produced by the import (typically a single DataTable).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "DataTableToolset")
	static UAsyncImportResult* ImportFile(
		const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
		UScriptStruct* Schema, bool bReplaceExisting = false, bool bSave = false);

	/**
	 * Creates a new DataTable asset with the specified column schema.
	 * @param FolderPath The path to the folder that will contain the asset.
	 * @param AssetName The name of the asset.
	 * @param Schema The struct that defines the columns of the table. Must derive from
	 *        TableRowBase, or be a user-defined struct asset (see SearchRowStructs).
	 * @return The created DataTable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "DataTableToolset")
	static UDataTable* Create(const FString& FolderPath, const FString& AssetName, UScriptStruct* Schema);

	/**
	 * Returns the column schema of the data table as a JSON string.
	 * @param DataTable The DataTable to query.
	 * @return A JSON formatted string mapping column names to their type info.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "DataTableToolset")
	static FString GetSchema(UDataTable* DataTable);

	/**
	 * Lists the names of all rows in the data table.
	 * @param DataTable The DataTable to query.
	 * @return A list of row names.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "DataTableToolset")
	static TArray<FString> ListRows(UDataTable* DataTable);

	/**
	 * Adds new rows with default values to the data table.
	 * @param DataTable The DataTable to modify.
	 * @param RowNames The names for the new rows.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "DataTableToolset")
	static void AddRows(UDataTable* DataTable, const TArray<FString>& RowNames);

	/**
	 * Removes rows from the data table.
	 * @param DataTable The DataTable to modify.
	 * @param RowNames The names of the rows to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "DataTableToolset")
	static void RemoveRows(UDataTable* DataTable, const TArray<FString>& RowNames);

	/**
	 * Renames one or more rows in the data table.
	 * @param DataTable The DataTable to modify.
	 * @param Renames A mapping of existing row names to their new names.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "DataTableToolset")
	static void RenameRows(UDataTable* DataTable, const TMap<FString, FString>& Renames);

	/**
	 * Returns the column values for one or more rows as a JSON string.
	 * @param DataTable The DataTable to query.
	 * @param RowNames The names of the rows to retrieve.
	 * @return A JSON object mapping each row name to an object of property names and values.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "DataTableToolset")
	static FString GetRows(UDataTable* DataTable, const TArray<FString>& RowNames);

	/**
	 * Sets column values for one or more rows.
	 * @param DataTable The DataTable to modify.
	 * @param Values A JSON object mapping row names to objects of property names and values to
	 *        update. Only specified properties are updated; others remain unchanged.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "DataTableToolset")
	static void SetRows(UDataTable* DataTable, const FString& Values);

	/**
	 * Returns a human-readable text diff between two DataTable assets.
	 * @param OldAssetPath Content path to the old DataTable.
	 * @param NewAssetPath Content path to the new DataTable.
	 * @return Diff text. Empty when the tables are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "DataTableToolset")
	static FString Diff(const FString& OldAssetPath, const FString& NewAssetPath);

private:
	/** Returns true if RowNames contains no duplicate entries. Raises and returns false otherwise. */
	static bool RequireNoDuplicateNames(const TArray<FString>& RowNames, const FString& Action);

	/** Returns true if every name in RowNames exists on DataTable. Raises and returns false otherwise. */
	static bool RequireRowsExist(UDataTable* DataTable, const TArray<FString>& RowNames);

	/** Returns true if no name in RowNames exists on DataTable. Raises and returns false otherwise. */
	static bool RequireRowsDontExist(UDataTable* DataTable, const TArray<FString>& RowNames);

	/** Returns a map of lowercased schema key to the schema's actual (case-preserved) key. */
	static TMap<FString, FString> GetSchemaLowerToKey(UDataTable* DataTable);

	/**
	 * Exports DataTable as a JSON array of row objects (see UDataTableFunctionLibrary's
	 * ExportToJSONString). Raises and returns false on failure.
	 */
	static bool ReadTable(UDataTable* DataTable, TArray<TSharedPtr<FJsonValue>>& OutRows);

	/**
	 * Replaces every row in DataTable with Rows (see UDataTableFunctionLibrary's
	 * FillFromJSONString). Rows must use the same export-format keys ReadTable produced.
	 * Returns whether the write succeeded.
	 */
	static bool WriteTable(UDataTable* DataTable, const TArray<TSharedPtr<FJsonValue>>& Rows);

	static TSharedPtr<FJsonValue> Canonicalize(UDataTable* DataTable);

	friend class FDataTableToolsetSpec;
};
