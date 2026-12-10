// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RevertUtils.h"

#include "ObjectTools.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/ArrayView.h"
#include "Data/ManifestData.h"
#include "Engine/Level.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

namespace UE::FileSandboxCore
{
FRevertItems ComputeRevertedItems(TConstArrayView<FString> InFilesToRevert, const FFileSandboxCore_ManifestData& InManifest)
{
	FRevertItems Result;
	TArray<FAssetData>& AddedFiles = Result.AddedFiles; 
	TArray<FString>& DeletedOrEdited = Result.DeletedOrEdited;

	IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	for (const FString& File : InFilesToRevert)
	{
		const FString Absolute = FPaths::ConvertRelativePathToFull(File);
		if (InManifest.AddedFiles.GetFiles().Contains(Absolute))
		{
			FString PackageName;
			if (FPackageName::TryConvertFilenameToLongPackageName(File, PackageName))
			{
				AssetRegistry.GetAssetsByPackageName(*PackageName, AddedFiles);
			}
		}
		else
		{
			DeletedOrEdited.Add(Absolute);
		}
	}
	
	return Result;
}

namespace DeleteDetail
{
struct FDeleteItems
{
	TArray<TWeakObjectPtr<UPackage>> PackageFilesToDelete;
	TArray<UObject*> ObjectsToDelete;
};

static FDeleteItems ComputeDeletedItems(TConstArrayView<FAssetData> InAssetsToDelete)
{
	FDeleteItems Result;
	TArray<TWeakObjectPtr<UPackage>>& PackageFilesToDelete = Result.PackageFilesToDelete;
	TArray<UObject*>& ObjectsToDelete = Result.ObjectsToDelete;

	for (const FAssetData& AssetData : InAssetsToDelete)
	{
		UObject* ObjectToDelete = AssetData.GetAsset({ULevel::LoadAllExternalObjectsTag});
		// Assets can be loaded even when their underlying type/class no longer exists...
		if (ObjectToDelete != nullptr)
		{
			ObjectsToDelete.Add(ObjectToDelete);
		}
		else if (AssetData.IsUAsset())
		{
			// ... In this cases there is no underlying asset or type so remove the package itself directly after confirming it's valid to do so.
			FString PackageFilename;
			if (!FPackageName::DoesPackageExist(AssetData.PackageName.ToString(), &PackageFilename))
			{
				// Could not determine filename for package so we can not delete
				ensureMsgf(false, TEXT("Could not determine filename for package %s so we can not delete"), *AssetData.PackageName.ToString());
				continue;
			}

			if (UPackage* Package = FindPackage(nullptr, *AssetData.PackageName.ToString()))
			{
				PackageFilesToDelete.Add(Package);
			}
		}
	}
	
	return Result;
}
}

bool DeleteAssets(TConstArrayView<FAssetData> InAssetsToDelete, const bool bShowConfirmation)
{
#if WITH_EDITOR
	const auto [PackageFilesToDelete, ObjectsToDelete] = DeleteDetail::ComputeDeletedItems(InAssetsToDelete);

	int32 NumObjectsToDelete = ObjectsToDelete.Num();
	if (NumObjectsToDelete > 0)
	{
		// First try with regular delete objects
		const ObjectTools::FDeleteItemsParameters Parameters 
		{ 
			.ObjectsToDelete = ObjectsToDelete,
			.bShowConfirmation = bShowConfirmation, 
			.AllowCancelDuringDelete = ObjectTools::EAllowCancelDuringDelete::CancelNotAllowed 
		}; 
		const ObjectTools::FDeleteItemsResult Result = ObjectTools::DeleteItems(Parameters);
		
		if (Result.EarlyOutError.IsSet())
		{
			return false;
		}
		
		if (Result.ObjectsDeleted != ObjectsToDelete.Num())
		{
			// If delete objects failed, then fallback to force delete
			NumObjectsToDelete = ObjectTools::ForceDeleteObjects(ObjectsToDelete, bShowConfirmation);
		}
	}

	const int32 NumPackagesToDelete = PackageFilesToDelete.Num();
	if (NumPackagesToDelete > 0)
	{
		TArray<UPackage*> PackagePointers;
		for (const TWeakObjectPtr<UPackage>& PkgIt : PackageFilesToDelete)
		{
			if (UPackage* Package = PkgIt.Get())
			{
				PackagePointers.Add(Package);
			}
		}

		if (PackagePointers.Num() > 0)
		{
			constexpr bool bPerformReferenceCheck = true;
			ObjectTools::CleanupAfterSuccessfulDelete(PackagePointers, bPerformReferenceCheck);
		}
	}

	const int32 TotalDeletedObjects = NumPackagesToDelete + NumObjectsToDelete;
	return TotalDeletedObjects == InAssetsToDelete.Num();
#else
	return true;
#endif
}
}
