// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "MetaHumanTypes.h"

#include "AssetRegistry/AssetData.h"
#include "Async/Future.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "MetaHumanAssetManager.generated.h"

#define UE_API METAHUMANSDKEDITOR_API

class UMetaHumanAssetReport;
class USkeleton;
class FZipArchiveWriter;

/**
 * Options to apply during the import of a MetaHuman Asset Archive
 */
USTRUCT(BlueprintType)
struct FMetaHumanImportOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ImportOptions")
	bool bVerbose = false;

	/**
	 * Ignores version information and always replaces files in the project with files in the imported archive
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ImportOptions")
	bool bForceUpdate = false;
};


/**
 * Describes the types of MetaHuman Assets that can be managed and packaged
 */
UENUM(BlueprintType)
enum class EMetaHumanAssetType : uint8
{
	Character,
	CharacterAssembly,
	SkeletalClothing,
	OutfitClothing,
	Groom,
	None
};


/**
 * Details about the assets contained in a MetaHuman Package
 */
USTRUCT(BlueprintType)
struct FMetaHumanAggregateDetails
{
	GENERATED_BODY()

	// From the spec found here: https://docs.google.com/spreadsheets/d/1coHD8hnr4lxpDCfPCGCkCkZyffWCh3px83rAHTGXYTs/edit?gid=1418369635#gid=1418369635
	// Clothing
	/**
	 * Clothing will resize to blendable bodies in UEMHC
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	bool bResizesWithBlendableBodies = false;

	/**
	 * Clothing has a mask for hidden face removal in UEMHC
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	bool bHasClothingMask = false;

	/**
	 * Which LODs are included for this item
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 IncludedLods = 0;

	/**
	 * Vert Count for LOD0 (if single item in listing)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 Lod0VertCount = 0;

	/**
	 * Number of clothing items
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 NumUniqueClothingItems = 0;

	// Characters

	/**
	 * Does this character contain one or more grooms
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	bool bContainsGrooms = false;

	/**
	 * Does this character come with clothing
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	bool bContainsClothing = false;

	/**
	 * Is this a character a user can open up in UEMHC and edit?
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	bool bIsEditableCharacter = false;

	/**
	 * Cinematic and/or Optimized
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	TArray<EMetaHumanQualityLevel> PlatformsIncluded;

	/**
	 * How many Characters are included in this listing
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 NumUniqueCharacters = 0;

	/**
	 * Number of Virtual Textures in this package
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 NumVirtualTextures = 0;

	/**
	 * Number of Substrate-only materials in this package
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 NumSubstrateMaterials = 0;

	// Grooms
	/**
	 * Number of grooms
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 NumUniqueGrooms = 0;

	/**
	 * Simulation enabled
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	bool bPhysics = false;

	/**
	 * Number of curves
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 StrandsCount = 0;

	/**
	 * Number of CVs
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 StrandsPointCount = 0;

	/**
	 * LODs available
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	bool bHasLods = false;

	/**
	 * Number of card assets
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 CardMeshCount = 0;

	/**
	 * Number of verts
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 CardMeshVertices = 0;

	/**
	 * Texture Atlas resolution
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	FIntVector2 CardMeshTextureResolution = FIntVector2::ZeroValue;

	/**
	 * Number of meshes
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 VolumeMeshCount = 0;

	/**
	 * Number of verts
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 VolumeMeshVertices = 0;

	/**
	 * Textures resolution
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	FIntVector2 VolumeMeshTextureResolution = FIntVector2::ZeroValue;

	/**
	 * Number of material or material instances
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 NumMaterials = 0;

	/**
	 * UE Version asset was packaged with
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	FString EngineVersion;
};

/**
 * Description of a MetaHuman asset including verification status
 */
USTRUCT(BlueprintType)
struct FMetaHumanAssetDescription
{
	GENERATED_BODY()

	FMetaHumanAssetDescription() = default;
	UE_API FMetaHumanAssetDescription(const FAssetData& InAssetData, EMetaHumanAssetType InAssetType, const FName& DisplayName = FName());

	/**
	 * The display name for the Asset. Normally the name of the Root Asset.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	FName Name;

	/**
	 * The FAssetData describing the Root Asset
	 */
	UPROPERTY(SkipSerialization, EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	FAssetData AssetData;

	/**
	 * A list of all the packages included in the asset
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	TArray<FName> DependentPackages;

	/**
	 * The asset type, i.e. Groom, Clothing, etc.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	EMetaHumanAssetType AssetType = EMetaHumanAssetType::CharacterAssembly;


	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	FMetaHumanAggregateDetails Details;

	/**
	 * The total size of all assets
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	int32 TotalSize = 0;

	/**
	 * If present, the verification report for this Asset
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Verification")
	TObjectPtr<UMetaHumanAssetReport> VerificationReport;

	/**
	 * Root packages of sub-assets excluded by the user (e.g. specific Grooms or Clothing).
	 * These are skipped during dependency walking for both verification and packaging.
	 */
	TSet<FName> ExcludedSubAssetRoots;

	/**
	 * Package path redirects for assets that were remapped into the archive.
	 * Key: archive-relative package path (e.g. "Ada/CaptainOutfit/OA_CaptainOutfit")
	 * Value: original source package path (e.g. "/Game/Outfits/CaptainOutfit/OA_CaptainOutfit")
	 * On import, these are registered as scoped FCoreRedirects so existing references resolve correctly.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AssetDescription")
	TMap<FString, FString> PackageRedirects;
};

/**
 * Description of the contents of a multi-item archive
 */
USTRUCT(BlueprintType)
struct FMetaHumanMultiArchiveDescription
{
	GENERATED_BODY()

	/**
	 * A list of all the sub-archives included in the archive
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="ArchiveDescription")
	TArray<FString> ContainedArchives;
};

/**
 * A single item in a MetaHuman Archive
 */
USTRUCT(BlueprintType)
struct FMetaHumanArchiveEntry
{
	GENERATED_BODY()

	/**
	 * The path to this file relative to the root of the archive
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ArchiveContents")
	FString Path;

	/**
	 * The version of the file in format Major.Minor. If no version is available the version should be 0.0
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ArchiveContents")
	FString Version;
};

/**
 * Description of the contents of a MetaHuman Archive
 */
USTRUCT(BlueprintType)
struct FMetaHumanArchiveContents
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ArchiveContents")
	TArray<FMetaHumanArchiveEntry> Files;
};

/**
 * Describes an excludable sub-asset (e.g. a Groom or Clothing item) discovered
 * within the dependency tree of a parent asset.
 */
struct FMetaHumanExcludableSubAsset
{
	/** Display name for UI presentation. */
	FName Name;

	/** The asset type of this sub-asset. */
	EMetaHumanAssetType AssetType = EMetaHumanAssetType::None;

	/** The root package of this sub-asset. */
	FName RootPackage;

	/** Whether this sub-asset should be included in the package (default true). */
	bool bIncluded = true;
};

/**
 * Manages MetaHuman characters and compatible assets in the project
 */
UCLASS(MinimalAPI, BlueprintType)
class UMetaHumanAssetManager : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Finds all assets in the project that ore of the correct type and in the correct location to be packaged
	 *
	 * @param AssetType The type of asset to find
	 * @return The found assets
	 */
	UFUNCTION(BlueprintCallable, Category = " MetaHuman | AssetManager ")
	static UE_API TArray<FMetaHumanAssetDescription> FindAssetsForPackaging(EMetaHumanAssetType AssetType);

	/**
	 * Performs some simple tests to see if an asset is of the correct type and in the correct location to be
	 * a Root Asset of the given type of MetaHuman Asset.
	 *
	 * @param RootPackage The Root Package of the asset to be tested
	 * @param AssetType The type of asset to be tested against
	 * @return Whether the asset is a packageable asset of the given type
	 */
	UFUNCTION(BlueprintCallable, Category = " MetaHuman | AssetManager ")
	static UE_API bool IsAssetOfType(const FName& RootPackage, EMetaHumanAssetType AssetType);


	/**
	 * Tests whether the joint names and hierarchy in a skeleton match with those in the standard MetaHuman body skeleton
	 *
	 * @param ToTest The Skeleton to test
	 * @return whether ToTest is MetaHuman compatible
	 */
	static UE_API bool IsMetaHumanBodyCompatibleSkeleton(const USkeleton* ToTest);

	/**
	 * Tests whether the joint names and hierarchy in a skeleton match with those in the standard MetaHuman face skeleton
	 *
	 * @param ToTest The Skeleton to test
	 * @return whether ToTest is MetaHuman compatible
	 */
	static UE_API bool IsMetaHumanFaceCompatibleSkeleton(const USkeleton* ToTest);

	/**
	 * Packages up the described MetaHuman Asset (including dependencies) into a zip file
	 *
	 * @param Assets The MetaHuman Assets to be packaged
	 * @param ArchivePath The file to package up to
	 * @return Whether the archive was successfully created
	 */
	UFUNCTION(BlueprintCallable, Category = " MetaHuman | AssetManager ")
	static UE_API bool CreateArchive(const TArray<FMetaHumanAssetDescription>& Assets, const FString& ArchivePath);


	/**
	 * Updates the stored package dependencies for a MetaHuman Asset
	 *
	 * @param Asset The MetaHuman Asset to update
	 */
	UFUNCTION(BlueprintCallable, Category = " MetaHuman | AssetManager ")
	static UE_API FMetaHumanAssetDescription& UpdateAssetDependencies(UPARAM(ref)
		FMetaHumanAssetDescription& Asset);


	/**
	 * Updates the stored asset details for a MetaHuman Asset
	 *
	 * @param Asset The MetaHuman Asset to update
	 */
	UFUNCTION(BlueprintCallable, Category = " MetaHuman | AssetManager ")
	static UE_API FMetaHumanAssetDescription& UpdateAssetDetails(UPARAM(ref)
		FMetaHumanAssetDescription& Asset);

	/**
	 * Asynchronously imports a MetaHuman Asset in to a project
	 *
	 * @param ArchivePath The file to import
	 * @param ImportOptions Options such as whether to ignore version information
	 * @param Report A report to fill out with the information about the import operation
	 * @return a Future which will complete with the import status when the import is completed
	 */
	static UE_API TFuture<bool> ImportArchive(const FString& ArchivePath, const FMetaHumanImportOptions& ImportOptions, UMetaHumanAssetReport* Report);

	/**
	 * Gives the root folder to use for discovering packageable Asset Groups
	 * @param AssetType The type of asset to get the folder for
	 * @return The root folder to use for discovering packageable Asset Groups of this type
	 */
	UE_DEPRECATED(5.8, "Per-type packaging folders are no longer honored; packageable assets are discovered across all of /Game/.")
	static UE_API FString GetPackagingFolderForAssetType(const EMetaHumanAssetType AssetType);

	/**
	 * Gives the UCLass corresponding to the main asset for an AssetGroup
	 * @param AssetType The type of asset to get the Class for
	 * @return The UCLass corresponding to the main asset for an AssetGroup of this type
	 */
	static UE_API FTopLevelAssetPath GetMainAssetClassPathForAssetType(const EMetaHumanAssetType AssetType);

	/**
	 * Given a main asset from an Asset Group, find the package containing the relevant Wardrobe Item if it exists
	 *
	 * @param MainAssetPackage The main asset to use to look for a wardrobe item
	 * @return The package containing the wardrobe Item or FName::None
	 */
	static UE_API FName GetWardrobeItemPackage(FName MainAssetPackage);

	/**
	 * Identifies excludable sub-assets (Grooms, Clothing) within the dependency tree of a parent asset.
	 * Must be called after UpdateAssetDependencies.
	 *
	 * @param Asset The parent asset whose dependencies have been computed
	 * @return Array of excludable sub-assets found in the dependency tree
	 */
	static UE_API TArray<FMetaHumanExcludableSubAsset> FindExcludableSubAssets(const FMetaHumanAssetDescription& Asset);

};

#undef UE_API
