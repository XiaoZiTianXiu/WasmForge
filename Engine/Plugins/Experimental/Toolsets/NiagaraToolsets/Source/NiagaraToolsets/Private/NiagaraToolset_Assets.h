// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraToolset.h"
#include "NiagaraScript.h"
#include "AssetRegistry/AssetData.h"

#include "NiagaraToolset_Assets.generated.h"

USTRUCT(BlueprintType)
struct FNiagaraExt_ScriptDigest
{
	GENERATED_BODY()

	/// Full object path: /Path/To/Package.AssetName
	UPROPERTY(EditAnywhere, Category = "Script")
	FString ObjectPath;

	/// Long package name: /Path/To/Package
	UPROPERTY(EditAnywhere, Category = "Script")
	FString PackageName;

	/// Asset name without package
	UPROPERTY(EditAnywhere, Category = "Script")
	FString AssetName;

	/// Script kind: Module, DynamicInput, Function, or one of the stage scripts
	UPROPERTY(EditAnywhere, Category = "Script")
	ENiagaraScriptUsage Usage = ENiagaraScriptUsage::Module;

	/// Library visibility: Unexposed, Library (= "Exposed" in editor UI), or Hidden
	UPROPERTY(EditAnywhere, Category = "Script")
	ENiagaraScriptLibraryVisibility LibraryVisibility = ENiagaraScriptLibraryVisibility::Unexposed;

	/// Stack contexts a Module is compatible with. Empty for non-Module scripts.
	UPROPERTY(EditAnywhere, Category = "Script")
	TArray<ENiagaraScriptUsage> SupportedUsages;

	/// Library category text (empty if unset)
	UPROPERTY(EditAnywhere, Category = "Script")
	FString Category;

	/// Library description text (empty if unset)
	UPROPERTY(EditAnywhere, Category = "Script")
	FString Description;

	/// Library search keywords (empty if unset)
	UPROPERTY(EditAnywhere, Category = "Script")
	FString Keywords;

	/// True if the script is marked deprecated
	UPROPERTY(EditAnywhere, Category = "Script")
	bool bDeprecated = false;

	/// True if the script is marked suggested
	UPROPERTY(EditAnywhere, Category = "Script")
	bool bSuggested = false;
};

/// Selects which version(s) of a versioned Niagara script a metadata write targets.
UENUM()
enum class ENiagaraToolsetScriptVersionTarget : uint8
{
	/// Update only the exposed (published) version. Default; matches editor UI behavior.
	Exposed,
	/// Update only the latest version in VersionData (may equal Exposed).
	Latest,
	/// Update every version returned by GetAllAvailableVersions.
	All
};

USTRUCT(BlueprintType)
struct FNiagaraExt_SetScriptMetadataResult
{
	GENERATED_BODY()

	/// True when at least one version's metadata was updated in memory.
	UPROPERTY(EditAnywhere, Category = "Result")
	bool bSuccess = false;

	/// Number of FVersionedNiagaraScriptData entries that were modified.
	UPROPERTY(EditAnywhere, Category = "Result")
	int32 VersionsUpdated = 0;
};

USTRUCT(BlueprintType)
struct FNiagaraToolsetAssetDiscoveryGroup
{
	GENERATED_BODY()

	/// Description of what types of assets are in these paths and when to use them
	UPROPERTY(EditAnywhere, Category="Asset Group")
	FString Description;

	/// Content directory paths containing assets for this group
	UPROPERTY(EditAnywhere, Category="Asset Group")
	TArray<FString> Paths;
};

/// Niagara Toolset for asset-registry-backed discovery and metadata editing of UNiagaraScript assets.
/// Read paths use the asset registry only. Write paths load the script and refresh registry tags.
UCLASS(Blueprintable)
class UNiagaraToolset_Assets : public UNiagaraToolset
{
	GENERATED_BODY()

public:

	/**
	 * Returns the project's configured asset discovery groups.
	 *
	 * @return Configured groups, or an empty array if none are configured in NiagaraToolsetsSettings.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "Assets")
	static TArray<FNiagaraToolsetAssetDiscoveryGroup> GetAssetDiscoveryInfo();

	/**
	 * Searches for UNiagaraScript assets matching the given filters.
	 *
	 * @param FolderPath Folder to search within; empty searches the whole project.
	 * @param Name Substring filter on asset name (case-insensitive); empty matches all.
	 * @param Usages Allowed Usage values; empty matches all.
	 * @param Visibilities Allowed LibraryVisibility values; empty defaults to {Library}.
	 * @param SupportedUsages Restricts results to Module scripts whose supported stack contexts include any of these; empty disables the gate.
	 * @param bRecursive Whether to search subfolders. Ignored when FolderPath is empty.
	 * @param bIncludeDeprecated When false, assets marked deprecated are excluded.
	 * @return Matching AssetData rows. Round-trip through GetNiagaraScriptDigest to decode tag metadata (FAssetData JSON does not serialize the tag map).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "Assets")
	static TArray<FAssetData> FindNiagaraScripts(
		FString FolderPath,
		FString Name,
		TArray<ENiagaraScriptUsage> Usages,
		TArray<ENiagaraScriptLibraryVisibility> Visibilities,
		TArray<ENiagaraScriptUsage> SupportedUsages,
		bool bRecursive,
		bool bIncludeDeprecated);

	/**
	 * Returns the decoded asset-registry tag metadata for a Niagara script asset.
	 *
	 * @param ObjectPath Full object path of the script (e.g. "/Niagara/Modules/Spawn/Initialize Particle.Initialize Particle").
	 * @return Decoded digest, or a default-initialized digest on lookup failure.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "Assets")
	static FNiagaraExt_ScriptDigest GetNiagaraScriptDigest(FString ObjectPath);

	/**
	 * Sets the Description field on a Niagara script's FVersionedNiagaraScriptData.
	 *
	 * Does not checkout or save the asset but will update the asset registry tags.
	 *
	 * @param ObjectPath Full object path of the script.
	 * @param NewDescription New description text.
	 * @param VersionTarget Which version(s) of the script to update.
	 * @return Result reporting success and the number of versions touched.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Assets")
	static FNiagaraExt_SetScriptMetadataResult SetNiagaraScriptDescription(
		FString ObjectPath,
		FString NewDescription,
		ENiagaraToolsetScriptVersionTarget VersionTarget);

	//~ Begin UToolsetDefinition Interface
	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface
};
