// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "StringTableToolset.generated.h"

class UStringTable;
class FJsonValue;

/**
 * Creates, imports, and edits StringTable assets.
 */
UCLASS(BlueprintType, MinimalAPI)
class UStringTableToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Imports a file from disk as a StringTable asset.
	 * The file must have a header row with at least 'Key' and 'SourceString' columns. Additional
	 * meta-data columns are imported but the namespace is not - the StringTable's namespace is
	 * derived from its asset path.
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @param SourceFile The absolute path to the source file on disk.
	 * @param bReplaceExisting Overwrite an existing StringTable of the same name instead of failing.
	 *        Its entries are replaced in place, so references to it stay valid. A file with no
	 *        usable entries fails the import and leaves the existing table untouched.
	 * @param bSave Save the imported asset; otherwise it is left unsaved.
	 * @return The assets produced by the import (a single StringTable).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StringTableToolset")
	static TArray<UObject*> ImportFile(
		const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
		bool bReplaceExisting = false, bool bSave = false);

	/**
	 * Creates a new StringTable asset.
	 * @param FolderPath The path to the folder that will contain the asset.
	 * @param AssetName The name of the asset.
	 * @return The created StringTable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StringTableToolset")
	static UStringTable* Create(const FString& FolderPath, const FString& AssetName);

	/**
	 * Returns the table ID for a StringTable asset.
	 * The table ID is derived from the asset's package path and is used to reference the string
	 * table in text properties and localisation.
	 * @param StringTable The StringTable asset to query.
	 * @return The table ID as a string.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StringTableToolset")
	static FString GetTableId(UStringTable* StringTable);

	/**
	 * Returns the namespace of a StringTable asset.
	 * @param StringTable The StringTable asset to query.
	 * @return The namespace string.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StringTableToolset")
	static FString GetNamespace(UStringTable* StringTable);

	/**
	 * Lists all keys in the string table.
	 * @param StringTable The StringTable asset to query.
	 * @return A list of key strings.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StringTableToolset")
	static TArray<FString> ListKeys(UStringTable* StringTable);

	/**
	 * Returns the source string for a specific key.
	 * @param StringTable The StringTable asset to query.
	 * @param Key The key whose string value to retrieve.
	 * @return The source string for the key.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StringTableToolset")
	static FString GetEntry(UStringTable* StringTable, const FString& Key);

	/**
	 * Adds or updates an entry in the string table.
	 * If the key already exists its value is replaced; otherwise a new entry is created.
	 * @param StringTable The StringTable asset to modify.
	 * @param Key The key for the entry.
	 * @param Value The source string value for the entry.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StringTableToolset")
	static void SetEntry(UStringTable* StringTable, const FString& Key, const FString& Value);

	/**
	 * Removes an entry from the string table.
	 * @param StringTable The StringTable asset to modify.
	 * @param Key The key of the entry to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "StringTableToolset")
	static void RemoveEntry(UStringTable* StringTable, const FString& Key);

	/**
	 * Returns a human-readable text diff between two StringTable assets.
	 * @param OldAssetPath Content path to the old StringTable.
	 * @param NewAssetPath Content path to the new StringTable.
	 * @return Diff text. Empty when the tables are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "StringTableToolset")
	static FString Diff(const FString& OldAssetPath, const FString& NewAssetPath);

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface

private:
	/** Returns true if Key exists in StringTable. Raises and returns false otherwise. */
	static bool RequireKeyExists(UStringTable* StringTable, const FString& Key);

	/** Returns every key mapped to its source string. */
	static TMap<FString, FString> GetAllEntries(UStringTable* StringTable);

	static TSharedPtr<FJsonValue> Canonicalize(UStringTable* StringTable);

	friend class FStringTableToolsetSpec;
};
