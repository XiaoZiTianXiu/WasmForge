// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Curves/RealCurve.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "CurveTableToolset.generated.h"

class UAsyncImportResult;
class UCurveTable;
class FJsonValue;
struct FSimpleCurveKey;

/**
 * Creates, imports, and edits CurveTable assets whose rows are simple (non-rich) curves.
 */
UCLASS(BlueprintType, MinimalAPI)
class UCurveTableToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Imports a file from disk as a CurveTable asset.
	 * The file's first column is the row name; subsequent columns are sample times and values.
	 * InterpMode controls how the imported keys are interpolated between samples.
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @param SourceFile The absolute path to the source file on disk.
	 * @param InterpMode Interpolation mode applied to every imported key. Must be RCIM_Linear
	 *        or RCIM_Constant.
	 * @param bReplaceExisting Overwrite an existing CurveTable of the same name instead of failing. A
	 *        file the CSV reader cannot read fails the import and leaves the existing table untouched.
	 *        The table is refilled in place, so references to it stay valid.
	 * @param bSave Save the imported asset; otherwise it is left unsaved.
	 * @return The assets produced by the import (typically a single CurveTable).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveTableToolset")
	static UAsyncImportResult* ImportFile(
		const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
		ERichCurveInterpMode InterpMode, bool bReplaceExisting = false, bool bSave = false);

	/**
	 * Creates a new CurveTable asset.
	 * @param FolderPath The path to the folder that will contain the asset.
	 * @param AssetName The name of the asset.
	 * @return The created CurveTable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveTableToolset")
	static UCurveTable* Create(const FString& FolderPath, const FString& AssetName);

	/**
	 * Lists the names of all rows in the curve table.
	 * @param CurveTable The CurveTable to query.
	 * @return A list of row names.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CurveTableToolset")
	static TArray<FString> ListRows(UCurveTable* CurveTable);

	/**
	 * Adds a new row to the curve table with an optional default value.
	 * @param CurveTable The CurveTable to modify.
	 * @param RowName The name for the new row.
	 * @param DefaultValue The default value returned when sampling outside the key range.
	 *        If unset, no default value is applied.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveTableToolset")
	static void AddRow(UCurveTable* CurveTable, const FString& RowName, TOptional<float> DefaultValue);

	/**
	 * Removes a row from the curve table.
	 * @param CurveTable The CurveTable to modify.
	 * @param RowName The name of the row to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveTableToolset")
	static void RemoveRow(UCurveTable* CurveTable, const FString& RowName);

	/**
	 * Renames a row in the curve table.
	 * @param CurveTable The CurveTable to modify.
	 * @param RowName The current name of the row.
	 * @param NewRowName The new name for the row.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveTableToolset")
	static void RenameRow(UCurveTable* CurveTable, const FString& RowName, const FString& NewRowName);

	/**
	 * Adds a key to a row.
	 * @param CurveTable The CurveTable to modify.
	 * @param RowName The name of the row to modify.
	 * @param Key The key to add, containing the time and value.
	 * @return True if the key was added successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveTableToolset")
	static bool AddKey(UCurveTable* CurveTable, const FString& RowName, const FSimpleCurveKey& Key);

	/**
	 * Replaces all keys in a row with the provided list.
	 * @param CurveTable The CurveTable to modify.
	 * @param RowName The name of the row to modify.
	 * @param Keys The keys to set in the row.
	 * @return True if all keys were set successfully.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CurveTableToolset")
	static bool SetKeys(UCurveTable* CurveTable, const FString& RowName, const TArray<FSimpleCurveKey>& Keys);

	/**
	 * Returns all keys for a row.
	 * @param CurveTable The CurveTable to query.
	 * @param RowName The name of the row to query.
	 * @return A list of keys for the row.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CurveTableToolset")
	static TArray<FSimpleCurveKey> GetKeys(UCurveTable* CurveTable, const FString& RowName);

	/**
	 * Returns a human-readable text diff between two CurveTable assets.
	 * @param OldAssetPath Content path to the old CurveTable.
	 * @param NewAssetPath Content path to the new CurveTable.
	 * @return Diff text. Empty when the tables are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CurveTableToolset")
	static FString Diff(const FString& OldAssetPath, const FString& NewAssetPath);

private:
	/** Returns true if RowName exists on CurveTable. Raises and returns false otherwise. */
	static bool RequireRowExists(UCurveTable* CurveTable, FName RowName);

	/** Returns true if RowName does not exist on CurveTable. Raises and returns false otherwise. */
	static bool RequireRowDoesntExist(UCurveTable* CurveTable, FName RowName);

	/** Returns true unless CurveTable stores rich curves, which this toolset cannot edit. */
	static bool RequireSimpleCurveMode(UCurveTable* CurveTable);

	static TSharedPtr<FJsonValue> Canonicalize(UCurveTable* CurveTable);

	friend class FCurveTableToolsetSpec;
};
