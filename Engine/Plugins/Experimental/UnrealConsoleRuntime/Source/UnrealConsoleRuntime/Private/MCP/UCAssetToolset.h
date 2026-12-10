// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "../UnrealConsoleCompat.h"

#include "UCAssetToolset.generated.h"

USTRUCT(BlueprintType)
struct FUCAssetData
{
	GENERATED_BODY()

	/** Long-package name (e.g. "/Game/Foo/Bar"). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString PackageName;

	/** Asset name (e.g. "Bar"). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString AssetName;

	/** Class path (e.g. "/Script/Engine.Material"). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString AssetClassPath;

	/** Full object path (e.g. "/Game/Foo/Bar.Bar"). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString ObjectPath;

	/** AR tag values (Key -> raw string). Only populated when bIncludeTags is true on the query. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	TMap<FString, FString> Tags;
};

USTRUCT(BlueprintType)
struct FUCDependencyOptions
{
	GENERATED_BODY()

	// GetDependencies/GetReferencers query EDependencyCategory::Package only, so just the hard/soft
	// package-reference flags are meaningful here. (SearchableName and Manage categories would need
	// their own query — add dedicated options if/when they're actually wired up, rather than exposing
	// flags that silently do nothing.)
	UPROPERTY(BlueprintReadWrite, Category = "UnrealConsoleAssetToolset")
	bool bIncludeHardPackageReferences = true;

	UPROPERTY(BlueprintReadWrite, Category = "UnrealConsoleAssetToolset")
	bool bIncludeSoftPackageReferences = true;
};

USTRUCT(BlueprintType)
struct FUCDependencyResult
{
	GENERATED_BODY()

	/** Echoed back so the caller can correlate when batching. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString PackageName;

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	TArray<FString> PackageNames;
};

USTRUCT(BlueprintType)
struct FUCAssetFilter
{
	GENERATED_BODY()

	/** Class paths to filter by (e.g. "/Script/Engine.Material"). Empty matches all classes. */
	UPROPERTY(BlueprintReadWrite, Category = "UnrealConsoleAssetToolset")
	TArray<FString> ClassPaths;

	/** Long-package paths to scope the search (e.g. "/Game/Weapons"). Empty matches all. */
	UPROPERTY(BlueprintReadWrite, Category = "UnrealConsoleAssetToolset")
	TArray<FString> PackagePaths;

	UPROPERTY(BlueprintReadWrite, Category = "UnrealConsoleAssetToolset")
	bool bRecursivePaths = true;

	UPROPERTY(BlueprintReadWrite, Category = "UnrealConsoleAssetToolset")
	bool bRecursiveClasses = true;

	/** Include AR tag values on each returned asset (slower). Default off. */
	UPROPERTY(BlueprintReadWrite, Category = "UnrealConsoleAssetToolset")
	bool bIncludeTags = false;
};

USTRUCT(BlueprintType)
struct FUCMutationResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	bool bOk = false;

	/** Asset that was operated on, echoed back. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString AssetPath;

	/** For duplicate, the destination path. Empty for other ops. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString DestPath;

	/** Non-empty on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString Error;
};

USTRUCT(BlueprintType)
struct FUCDumpThumbnailResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	bool bOk = false;

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString AssetPath;

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString AssetClass;

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString DiskPath;

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString OutPath;

	/** "image/png", "image/jpeg", or "application/octet-stream" when unknown. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString MimeType;

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	int32 ImageWidth = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	int32 ImageHeight = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	int64 ByteCount = 0;

	/** Non-empty on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleAssetToolset")
	FString Error;
};

/**
 * Inspection and mutation of .uasset files via the Asset Registry, thumbnail extraction,
 * and the editor asset library. Read tools (AR queries, dependency/referencer walks,
 * dump-thumbnail) mirror the asset-inspect skill's daemon recipes. Write tools
 * (SetProperty, SaveAsset, DuplicateAsset, DeleteAsset) require UnrealConsole to be
 * launched with -p4 so saves can auto-check-out through Perforce.
 */
UCLASS(MinimalAPI)
class UUnrealConsoleAssetToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/** Look up one asset by full object path (e.g. "/Game/Foo/Bar.Bar"). Returns a default-constructed result (empty PackageName/ObjectPath) when not found. */
	UFUNCTION(meta = (AICallable))
	static FUCAssetData GetAssetByObjectPath(const FString& ObjectPath, bool bIncludeTags);

	/** Packages this one depends on. PackageName is the long-package name (no asset suffix). */
	UFUNCTION(meta = (AICallable))
	static FUCDependencyResult GetDependencies(const FString& PackageName, const FUCDependencyOptions& Options);

	/** Packages that reference this one. */
	UFUNCTION(meta = (AICallable))
	static FUCDependencyResult GetReferencers(const FString& PackageName, const FUCDependencyOptions& Options);

	/** Filtered enumeration. MaxResults caps the returned list; pass 0 for unlimited. */
	UFUNCTION(meta = (AICallable))
	static TArray<FUCAssetData> GetAssets(const FUCAssetFilter& Filter, int32 MaxResults);

	/**
	 * Force the AR to rescan one or more package paths. Returns the number of paths scanned.
	 * The AR is loaded cached at startup; call this when the user has p4-sync'd new content.
	 */
	UFUNCTION(meta = (AICallable))
	static int32 ScanPaths(const TArray<FString>& Paths, bool bForceRescan);

	/**
	 * Extract the stored PNG/JPEG thumbnail bytes for an asset and write them to OutPath.
	 * Same surface as the legacy daemon dump-thumbnail built-in.
	 */
	UFUNCTION(meta = (AICallable))
	static FUCDumpThumbnailResult DumpThumbnail(const FString& AssetPath, const FString& OutPath);

	// --- Mutations. All require UnrealConsole to have been launched with -p4. ---

	/** Save the asset to disk (auto-checks out via Perforce). */
	UFUNCTION(meta = (AICallable))
	static FUCMutationResult SaveAsset(const FString& AssetPath);

	/**
	 * Set a single UPROPERTY on the asset, then save. Value is a JSON literal — e.g. "BLEND_Translucent"
	 * for an enum, 1.5 for a float, "/Game/Foo.Foo" for an object reference.
	 */
	UFUNCTION(meta = (AICallable))
	static FUCMutationResult SetProperty(const FString& AssetPath, const FString& PropertyName, const FString& ValueJson);

	/** Duplicate the asset to a new long-package path; the duplicate is auto-opened for `p4 add`. */
	UFUNCTION(meta = (AICallable))
	static FUCMutationResult DuplicateAsset(const FString& SourceAssetPath, const FString& DestPackagePath);

	/**
	 * Drop the asset from memory and the registry. For depot-resident files the caller still needs to run
	 * `p4 delete <file>` afterwards (UEditorAssetLibrary::DeleteAsset uses the ForceDelete path).
	 */
	UFUNCTION(meta = (AICallable))
	static FUCMutationResult DeleteAsset(const FString& AssetPath);

#if UC_WITH_TOOLSETCORE // UE59_COMPAT: 5.8's UToolsetDefinition has no IsToolsetHidden / permission provider
	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface
#endif
};
