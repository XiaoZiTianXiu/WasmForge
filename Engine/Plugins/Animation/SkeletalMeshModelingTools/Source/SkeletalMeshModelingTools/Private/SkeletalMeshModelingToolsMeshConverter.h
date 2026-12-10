// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BoneContainer.h"
#include "Factories/Factory.h"
#include "ReferenceSkeleton.h"
#include "Animation/BoneSocketReference.h"
#include "Interfaces/Interface_BoneReferenceSkeletonProvider.h"

#include "SkeletalMeshModelingToolsMeshConverter.generated.h"


class USkeleton;
class UStaticMesh;
struct FAssetData;

UENUM()
enum class ERootBonePositionReference
{
	Relative,
	Absolute
};


UCLASS(Hidden, MinimalAPI)
class USkeletonFromStaticMeshFactory :
	public UFactory
{
	GENERATED_BODY()
public:
	USkeletonFromStaticMeshFactory(const FObjectInitializer& InObjectInitializer);

	// UFactory overrides
	virtual UObject* FactoryCreateNew(
		UClass* InClass,
		UObject* InParent,
		FName InName,
		EObjectFlags InFlags,
		UObject* InContext,
		FFeedbackContext* InWarn
		) override;

	virtual bool ShouldShowInNewMenu() const override { return false; }
	
	UPROPERTY()
	TObjectPtr<UStaticMesh> StaticMesh;

	UPROPERTY()
	FVector RootPosition = {0.5, 0.5, 0.0};

	UPROPERTY()
	ERootBonePositionReference PositionReference = ERootBonePositionReference::Relative;
};


UCLASS(Hidden, MinimalAPI)
class USkeletalMeshFromStaticMeshFactory :
	public UFactory
{
	GENERATED_BODY()
public:
	USkeletalMeshFromStaticMeshFactory(const FObjectInitializer& InObjectInitializer);

	// UFactory overrides
	virtual UObject* FactoryCreateNew(
		UClass* InClass,
		UObject* InParent,
		FName InName,
		EObjectFlags InFlags,
		UObject* InContext,
		FFeedbackContext* InWarn
		) override;
	
	virtual bool ShouldShowInNewMenu() const override { return false; }

	FReferenceSkeleton ReferenceSkeleton;

	UPROPERTY()
	TObjectPtr<USkeleton> Skeleton;
	
	UPROPERTY()
	TObjectPtr<UStaticMesh> StaticMesh;

	UPROPERTY()
	FName BindBoneName;
};


UENUM(BlueprintType)
enum class EReferenceSkeletonImportOption : uint8
{
	CreateNew UMETA(ToolTip="Create a new skeleton with a single root bone"),
	UseExistingSkeleton UMETA(ToolTip="Use an already created skeleton asset"),
	UseExistingSkeletalMesh UMETA(ToolTip="Use a skeleton use by another skeletal mesh asset")
};

UENUM(BlueprintType)
enum class ERootBonePlacementOptions : uint8
{
	BottomCenter UMETA(DisplayName="Bottom center", ToolTip="Bottom-center of the static mesh's bounding box"),
	Center UMETA(DisplayName="Center", ToolTip="Center of the static mesh's bounding box"),
	Origin UMETA(DisplayName="Origin", ToolTip="At the static mesh's origin (0,0,0)"),
};



UCLASS(config=EditorPerProjectUserSettings, HideCategories=Object, MinimalAPI)
class UStaticMeshToSkeletalMeshConvertOptions :
	public UObject,
	public IBoneReferenceSkeletonProvider
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Config, Category="Location", meta=(ContentDir))
	FDirectoryPath DestinationPath;
	

	UPROPERTY(EditAnywhere, Config, Category="Skeleton", meta=(DisplayName="Creation Type"))
	EReferenceSkeletonImportOption SkeletonImportOption = EReferenceSkeletonImportOption::CreateNew;

	UPROPERTY(EditAnywhere, Config, Category="Skeleton", meta=(EditCondition="SkeletonImportOption==EReferenceSkeletonImportOption::CreateNew", EditConditionHides))
	ERootBonePlacementOptions RootBonePlacement = ERootBonePlacementOptions::BottomCenter;
	
	UPROPERTY(EditAnywhere, Config, Category="Skeleton", meta=(AllowedClasses="/Script/Engine.Skeleton", EditCondition="SkeletonImportOption==EReferenceSkeletonImportOption::UseExistingSkeleton", EditConditionHides))
	FSoftObjectPath Skeleton;

	UPROPERTY(EditAnywhere, Config, Category="Skeleton", meta=(AllowedClasses="/Script/Engine.SkeletalMesh", EditCondition="SkeletonImportOption==EReferenceSkeletonImportOption::UseExistingSkeletalMesh", EditConditionHides))
	FSoftObjectPath SkeletalMesh;

	UPROPERTY(EditAnywhere, Config, Category="Skeleton", meta=(EditCondition="SkeletonImportOption!=EReferenceSkeletonImportOption::CreateNew", EditConditionHides))
	FBoneReference BindingBoneName;

	UPROPERTY(EditAnywhere, Config, Category="Naming")
	FString PrefixToRemove = TEXT("SM_");
	
	UPROPERTY(EditAnywhere, Config, Category="Naming", meta=(DisplayName="Skeletal Mesh Prefix"))
	FString SkeletalMeshPrefixToAdd = TEXT("SKM_");

	UPROPERTY(EditAnywhere, Config, Category="Naming", meta=(DisplayName="Skeletal Mesh Suffix"))
	FString SkeletalMeshSuffixToAdd;
	
	UPROPERTY(EditAnywhere, Config, Category="Naming", meta=(DisplayName="Skeleton Prefix", EditCondition="SkeletonImportOption==EReferenceSkeletonImportOption::CreateNew"))
	FString SkeletonPrefixToAdd = TEXT("SK_");

	UPROPERTY(EditAnywhere, Config, Category="Naming", meta=(DisplayName="Skeleton Suffix", EditCondition="SkeletonImportOption==EReferenceSkeletonImportOption::CreateNew"))
	FString SkeletonSuffixToAdd;
	
	// IBoneReferenceSkeletonProvider implementation.
	virtual USkeleton* GetSkeleton(bool& bInvalidSkeletonIsError, const IPropertyHandle* PropertyHandle) override;
	
	// UObject overrides.
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
};


/** Converts a static mesh to a skeletal mesh, creating both a skeletal mesh and a skeleton assets that link up. */
void ConvertStaticMeshAssetsToSkeletalMeshesInteractive(const TArray<FAssetData>& InStaticMeshAssets);

/**
 * The packages ConvertSingleMeshToSkeletalMesh would create its assets in, given the assets that exist now.
 * @param InOptions The conversion options, which name the assets and say whether to create a skeleton.
 * @param InStaticMesh The mesh to convert, whose name and folder the assets take by default.
 * @param OutSkeletonPackageName Empty unless the options create a new skeleton.
 * @param OutSkeletalMeshPackageName The package of the skeletal mesh. The same as OutSkeletonPackageName if the options name both
 *        assets the same, in which case the conversion adds a number to the name of the skeletal mesh.
 */
void GetConvertedAssetPackageNames(
	const UStaticMeshToSkeletalMeshConvertOptions* InOptions,
	const UStaticMesh* InStaticMesh,
	FString& OutSkeletonPackageName,
	FString& OutSkeletalMeshPackageName
	);

/**
 * Converts a static mesh to a skeletal mesh, and creates its skeleton if the options ask for a new one.
 * @param InOptions The conversion options, as the Convert to Skeletal Mesh dialog sets them.
 * @param InStaticMesh The mesh to convert.
 * @param OutObjectsAdded The assets created, also when the conversion fails part way.
 * @return Whether the conversion succeeded.
 */
bool ConvertSingleMeshToSkeletalMesh(
	const UStaticMeshToSkeletalMeshConvertOptions* InOptions,
	UStaticMesh* InStaticMesh,
	TArray<UObject*>& OutObjectsAdded
	);

/**
 * Whether a prefix or suffix added to the names of the converted assets has only characters asset names allow.
 * @param InNamePart The prefix or suffix to check.
 * @param InNamePartName The option, to name it in OutFailureReason.
 * @param OutFailureReason Set to why the name part is not valid. Can be null.
 */
bool IsValidConvertedAssetNamePart(const FString& InNamePart, FStringView InNamePartName, FText* OutFailureReason);

/**
 * Deletes the assets a failed conversion created.
 * @param InObjectsAdded The assets ConvertSingleMeshToSkeletalMesh returned.
 */
void DeleteConvertedAssets(const TArray<UObject*>& InObjectsAdded);
