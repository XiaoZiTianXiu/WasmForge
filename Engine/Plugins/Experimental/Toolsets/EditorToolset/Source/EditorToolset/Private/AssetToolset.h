// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Misc/EnumClassFlags.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "AssetToolset.generated.h"

class UUserAssetTagsEditorSubsystem;
struct FAssetData;

/** A single asset registry tag key/value pair to match in UAssetToolset::FindAssets. */
USTRUCT()
struct FAssetTagFilter
{
	GENERATED_BODY()

	UPROPERTY()
	FString Key;

	UPROPERTY()
	FString Value;
};

/** Search criteria for UAssetToolset::FindAssets. */
USTRUCT()
struct FAssetSearchFilter
{
	GENERATED_BODY()

	/** The folder to search within. Empty searches the entire project (/Game/ and all plugin
	 *  content folders including project plugins and engine plugins). */
	UPROPERTY()
	FString FolderPath;

	/** If set, only return assets whose name contains this string (case-insensitive). */
	UPROPERTY()
	FString Name;

	/** If set, only return assets that are of this type. */
	UPROPERTY()
	TObjectPtr<UClass> AssetType = nullptr;

	/** Whether to search subfolders. */
	UPROPERTY()
	bool bRecursive = true;

	/** If set, only return assets whose asset registry tags contain all specified key-value pairs
	 *  with exact value matches. */
	UPROPERTY()
	TArray<FAssetTagFilter> Tags;

	/** If set, only return assets whose packages have (true) or lack (false) the PKG_EditorOnly flag. */
	UPROPERTY()
	TOptional<bool> bEditorOnly;

	/** The maximum number of results to return, or 0 for no limit. */
	UPROPERTY()
	int32 MaxResults = 100;
};

/** Async result for UAssetToolset::FindAssets. */
UCLASS(BlueprintType, MinimalAPI)
class UToolCallAsyncResultAssetPaths : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "AssetToolset")
	bool SetValue(TArray<FString> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	TArray<FString> Value;
};

/** Existence requirement flags for UAssetToolset::RequireValidPath. */
enum class EAssetPathExistence : uint8
{
	None = 0,
	Folder = 1 << 0,
	Asset = 1 << 1,
};
ENUM_CLASS_FLAGS(EAssetPathExistence)

/** A validation message and the asset it came from. */
USTRUCT(BlueprintType)
struct FAssetValidationMessage
{
	GENERATED_BODY()

	/** Content path of the asset the message applies to. */
	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	FString AssetPath;

	/** The validation message text. */
	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	FString Message;
};

/** The outcome of validating one or more assets. */
USTRUCT(BlueprintType)
struct FAssetValidationResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	int32 NumChecked = 0;

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	int32 NumValid = 0;

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	int32 NumInvalid = 0;

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	int32 NumWarnings = 0;

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	int32 NumSkipped = 0;

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	bool bAssetLimitReached = false;

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	TArray<FAssetValidationMessage> Errors;

	UPROPERTY(BlueprintReadOnly, Category = "AssetToolset")
	TArray<FAssetValidationMessage> Warnings;
};

/**
 * Generic, type-agnostic operations on project assets: finding and loading them; managing the
 * asset and folder lifecycle; inspecting class, tags, metadata, and dependencies; and running
 * content validation.
 */
UCLASS(BlueprintType, MinimalAPI)
class UAssetToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Creates a folder at the specified path.
	 * @param Path The project relative path at which to create the folder.
	 * @return True if the folder could be created or already exists.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static bool CreateFolder(const FString& Path);

	/**
	 * Lists the folders contained within a folder.
	 * @param RootPath The project relative path to the folder to search from.
	 * @param bRecursive Subfolders will be searched when this is set to true.
	 * @return A list of paths to folders.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static TArray<FString> ListFolders(const FString& RootPath, bool bRecursive = true);

	/**
	 * Determines if a folder or asset exists.
	 * @param Path The path at which an asset or folder might exist.
	 * @return True if an asset or folder exists at the path and is visible.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static bool Exists(const FString& Path);

	/**
	 * Makes a copy of a folder or asset.
	 * @param Path The current location of folder or asset.
	 * @param NewPath The location of the copy.
	 * @return True if the copy happened successfully. False otherwise.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static bool Duplicate(const FString& Path, const FString& NewPath);

	/**
	 * Moves or renames an asset or folder.
	 * @param Path The current location of the folder or asset.
	 * @param NewPath The new location and/or name.
	 * @return True if the rename happened successfully. False otherwise.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static bool Move(const FString& Path, const FString& NewPath);

	/**
	 * Deletes an asset or folder.
	 * @param Path The current location of the folder or asset.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static void Delete(const FString& Path);

	/**
	 * Fixes up object redirectors at or under a path, rewiring the assets that reference them to
	 * point at each redirector's target. A folder also fixes up every other redirector under it,
	 * including ones a rename did not create - pass the specific asset path instead when only
	 * cleaning up after a move or rename.
	 * @param Path A folder, searched recursively, or a single redirector asset.
	 * @param bDeleteRedirectors When true, also deletes each redirector after its references are
	 *        fixed up.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static void FixUpRedirectors(const FString& Path, bool bDeleteRedirectors = false);

	/**
	 * Searches the project for assets that match specific criteria. Only considers assets saved
	 * to disk; an asset that only exists in memory (e.g. newly created, not yet saved) is not
	 * found.
	 * @param Filter The search criteria. Defaults to searching the entire project with no filtering.
	 * @return A list of full object paths that match the criteria.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static UToolCallAsyncResultAssetPaths* FindAssets(const FAssetSearchFilter& Filter = FAssetSearchFilter());

	/**
	 * Validates the given assets and returns the errors and warnings found.
	 * @param AssetPaths The content paths of the assets to validate.
	 * @return The validation outcome, including per-asset error and warning messages.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static FAssetValidationResult ValidateAssets(const TArray<FString>& AssetPaths);

	/**
	 * Gets the asset registry tags for an asset.
	 * @param AssetPath Content path to the asset.
	 * @return A map of tag names to their string values.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static TMap<FString, FString> GetAssetTags(const FString& AssetPath);

	/**
	 * Gets the class of an asset.
	 * @param AssetPath Content path to the asset.
	 * @return The class name of the asset (e.g. "StaticMesh", "Material", "HeroCharacter_C").
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static FString GetAssetClass(const FString& AssetPath);

	/**
	 * Gets the metadata tags for an asset.
	 * @param AssetPath Content path to the asset.
	 * @return A map of tag names to their string values.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static TMap<FString, FString> GetMetadataTags(const FString& AssetPath);

	/**
	 * Sets or removes metadata tags on an asset.
	 * @param AssetPath Content path to the asset.
	 * @param SetTags Tag key/value pairs to set. Values are overwritten if the key already exists.
	 * @param RemoveTags Tag names to remove. Removing a tag that does not exist is a no-op.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static void UpdateMetadataTags(
		const FString& AssetPath, const TOptional<TArray<FAssetTagFilter>>& SetTags,
		const TOptional<TArray<FString>>& RemoveTags);

	/**
	 * Gets the User Asset Tags on an asset.
	 *
	 * User Asset Tags are user-authored labels stored in the asset's package metadata. They are
	 * surfaced by the Manage Tags editor and the Tagged Asset Browser, and are distinct from asset
	 * registry tags and metadata tags.
	 *
	 * @param AssetPath Content path to the asset.
	 * @return The tag names currently set on the asset, without the UAT. prefix.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static TArray<FString> GetUserAssetTags(const FString& AssetPath);

	/**
	 * Adds the given User Asset Tags to an asset.
	 *
	 * Pass tag names without the UAT. prefix; the prefix is added internally.
	 *
	 * @param AssetPath Content path to the asset.
	 * @param Tags Tag names to add.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static void AddUserAssetTags(const FString& AssetPath, const TArray<FString>& Tags);

	/**
	 * Removes the given User Asset Tags from an asset.
	 *
	 * Pass tag names without the UAT. prefix.
	 *
	 * @param AssetPath Content path to the asset.
	 * @param Tags Tag names to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static void RemoveUserAssetTags(const FString& AssetPath, const TArray<FString>& Tags);

	/**
	 * Loads an asset from the project.
	 * @param AssetPath The path to the asset to load.
	 * @return The loaded asset.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static UObject* LoadAsset(const FString& AssetPath);

	/**
	 * Saves an asset to disk.
	 * @param AssetPath The path to the asset to save.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static void SaveAsset(const FString& AssetPath);

	/**
	 * Checks whether an asset has unsaved changes.
	 * @param AssetPath The path to the asset to check.
	 * @return True if the asset has unsaved changes, False if it is saved.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static bool IsDirty(const FString& AssetPath);

	/**
	 * Reloads an asset from disk, discarding any unsaved in-memory changes.
	 * @param AssetPath The path to the asset to reload.
	 * @return The reloaded asset.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "AssetToolset")
	static UObject* ReloadAsset(const FString& AssetPath);

	/**
	 * Lists assets that reference the specified asset.
	 * @param AssetPath Content path to the asset.
	 * @return A list of full object paths for assets that reference the given asset.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static TArray<FString> GetReferencers(const FString& AssetPath);

	/**
	 * Lists assets that the specified asset depends on.
	 * @param AssetPath Content path to the asset.
	 * @return A list of full object paths for assets that the given asset depends on.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static TArray<FString> GetDependencies(const FString& AssetPath);

	/**
	 * Returns the known content-browser roots in the current project.
	 * @param Contains If set, only returns roots containing this string (case-insensitive). A
	 *        project can have well over a hundred roots (one per content plugin), so pass this to
	 *        look for a specific plugin by name instead of scanning the full list.
	 * @param bWritable If true, only returns roots you can actually create/write to (e.g. a
	 *        UEFN project narrows this to plugins it owns) -- use this instead of trying
	 *        CreateFolder/Move against roots one at a time to find a writable one.
	 * @return The project's own root plus the content mount of every enabled plugin that has
	 *         content, including engine plugins (e.g. ["/Game/", "/PluginName/"]).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static TArray<FString> GetAssetContentRoots(const FString& Contains = TEXT(""), bool bWritable = false);

	/**
	 * Converts internal asset/folder paths to their Content Browser virtual path.
	 *
	 * In most projects this is the same as the input. In a UEFN project it can differ
	 * (e.g. an engine plugin's content grouped under a friendly display path) -- use this only to
	 * present a path to the user in conversation. The result may not be a valid input to other
	 * tools; pass the original path (e.g. from FindAssets) to other tools instead.
	 * @param Paths The internal asset/folder paths to convert.
	 * @return The corresponding Content Browser virtual paths.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AssetToolset")
	static TArray<FString> GetVirtualPaths(const TArray<FString>& Paths);

private:
	/**
	 * Returns whether Path is a legitimate place to read (or, if bRequireWritable, write), raising
	 * and returning false otherwise.
	 *
	 * A missing asset/folder and a hidden one raise the same "does not exist" error, matching what
	 * a human sees in the Content Browser.
	 */
	static bool RequireValidPath(
		const FString& Path, EAssetPathExistence Existence = EAssetPathExistence::None,
		bool bRequireWritable = false);

	/** Builds the canonical /Pkg.Asset object path string from an FAssetData. */
	static FString AssetDataToObjectPath(const FAssetData& AssetData);

	/**
	 * Expands a sequence of package names to the full object path of every visible asset they
	 * hold. Packages not in the registry are skipped.
	 */
	static TArray<FString> PackageNamesToObjectPaths(const TArray<FName>& PackageNames);

	/**
	 * Fixes up the redirectors at or under Path, raising and returning false if any could not be.
	 * Returns true (a no-op) when there are no redirectors to fix up.
	 */
	static bool FixupRedirectorsUnder(const FString& Path, bool bDeleteRedirectors);

	/** Returns true if the asset at AssetPath is an object redirector. */
	static bool IsRedirector(const FString& AssetPath);

	/**
	 * Returns the object paths of every redirector at or under Path. A folder path is searched
	 * recursively; an asset path yields the redirectors in that package (usually one), or nothing
	 * when it holds none.
	 */
	static TArray<FString> FindRedirectorsUnder(const FString& Path);

	/**
	 * Returns true if Path resolves to exactly one of the project's asset content roots
	 * (e.g. "/Game" or "/MyPlugin"), rather than a location beneath one.
	 */
	static bool IsMountPointRoot(const FString& Path);

	static UUserAssetTagsEditorSubsystem* Uats();

	friend class FAssetToolsetSpec;
};
