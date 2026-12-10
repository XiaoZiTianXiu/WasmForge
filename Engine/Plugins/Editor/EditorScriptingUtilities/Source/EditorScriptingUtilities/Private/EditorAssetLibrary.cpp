// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorAssetLibrary.h"

#include "EditorScriptingUtils.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraphUtilities.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Misc/PackageName.h"
#include "AIGraph.h"                        // UAIGraph: AIGraph-derived destinations get subnode-aware paste
#include "AIGraphNode.h"                    // UAIGraphNode::IsSubNode / AddSubNode / RemoveAllSubNodes
#include "K2Node.h"
#include "Kismet2/BlueprintEditorUtils.h"   // FindBlueprintForGraph, MarkBlueprintAs{Structurally}Modified
#include "Misc/ScopeExit.h"                  // ON_SCOPE_EXIT (UAIGraph lock RAII)
#include "ScopedTransaction.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "UObject/UObjectHash.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorAssetLibrary)

#define LOCTEXT_NAMESPACE "EditorAssetLibrary"

namespace InternalEditorLevelLibrary
{
	bool ListAssetDatas(const FString& AnyAssetPathOrAnyDirectoryPath, bool bRecursive, bool& bOutIsFolder, TArray<FAssetData>& OutResult, FString& OutValidDirectoryPath, FString& OutFailureReason);
	bool ListAssetDatasForDirectory(const FString& AnyDirectoryPath, bool bRecursive, TArray<FAssetData>& OutResult, FString& OutValidDirectoryPath, FString& OutFailureReason);

	bool IsAssetRegistryModuleLoading()
	{
		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		if (AssetRegistryModule.Get().IsLoadingAssets())
		{
			UE_LOGF(LogEditorScripting, Error, "The AssetRegistry is currently loading.");
			return false;
		}
		return true;
	}

	UObject* LoadAsset(const FString& AssetPath, bool bAllowMapAsset, FString& OutFailureReason)
	{
		FAssetData AssetData = EditorScriptingUtils::FindAssetDataFromAnyPath(AssetPath, OutFailureReason);
		if (!AssetData.IsValid())
		{
			return nullptr;
		}
		return EditorScriptingUtils::LoadAsset(AssetData, bAllowMapAsset, OutFailureReason);
	}

	bool GetContentBrowserPackagesForDirectory(const FString& AnyDirectoryPath, bool bOnlyIfIsDirty, bool bRecursive, TArray<UPackage*>& OutResult, FString& OutFailureReason)
	{
		FString ValidDirectoryPath;
		TArray<FAssetData> AssetDatas;
		if (!ListAssetDatasForDirectory(AnyDirectoryPath, bRecursive, AssetDatas, ValidDirectoryPath, OutFailureReason))
		{
			return false;
		}

		if (bOnlyIfIsDirty)
		{
			for (const FAssetData& AssetData : AssetDatas)
			{
				// Can't be dirty is not loaded
				if (AssetData.IsAssetLoaded())
				{
					UPackage* Package = AssetData.GetPackage();
					if (Package && Package->IsDirty())
					{
						Package->FullyLoad();
						OutResult.AddUnique(Package);
					}
				}
			}
		}
		else
		{
			// load all assets
			for (const FAssetData& AssetData : AssetDatas)
			{
				UPackage* Package = AssetData.GetPackage();
				if (Package)
				{
					Package->FullyLoad();
					OutResult.AddUnique(Package);
				}
			}
		}

		return true;
	}

	// Valid inputs: "/Game/MyFolder/", "/Game/MyFolder", "/Game/", "/Game"
	bool ListAssetDatasForDirectory(const FString& AnyPathDirectoryPath, bool bRecursive, TArray<FAssetData>& OutResult, FString& OutValidDirectoryPath, FString& OutFailureReason)
	{
		OutResult.Reset();
		OutValidDirectoryPath.Reset();

		OutValidDirectoryPath = EditorScriptingUtils::ConvertAnyPathToLongPackagePath(AnyPathDirectoryPath, OutFailureReason);
		if (OutValidDirectoryPath.IsEmpty())
		{
			return false;
		}

		TArray<FAssetData> MapAssetDatas;
		return EditorScriptingUtils::GetAssetsInPath(OutValidDirectoryPath, bRecursive, OutResult, MapAssetDatas, OutFailureReason);
	}

	// Valid inputs: "/Game/MyFolder/MyAsset.MyAsset", "/Game/MyFolder/MyAsset", "/Game/MyFolder/", "/Game/MyFolder", "/Game/", "/Game"
	bool ListAssetDatas(const FString& AnyAssetPathOrAnyDirectoryPath, bool bRecursive, bool& bOutIsFolder, TArray<FAssetData>& OutResult, FString& OutValidDirectoryPath, FString& OutFailureReason)
	{
		OutResult.Reset();
		OutValidDirectoryPath.Reset();
		bOutIsFolder = false;

		// Ask the AssetRegistry if it's a file
		FAssetData AssetData = EditorScriptingUtils::FindAssetDataFromAnyPath(AnyAssetPathOrAnyDirectoryPath, OutFailureReason);
		if (AssetData.IsValid())
		{
			if (EditorScriptingUtils::IsPackageFlagsSupportedForAssetLibrary(AssetData.PackageFlags))
			{
				OutResult.Add(AssetData);
			}
		}
		else
		{
			bOutIsFolder = true;
			return ListAssetDatasForDirectory(AnyAssetPathOrAnyDirectoryPath, bRecursive, OutResult, OutValidDirectoryPath, OutFailureReason);
		}

		return true;
	}

	struct FValidatedPaths
	{
		FString SourceValidDirectoryPath;
		FString SourceFilePath;
		FString DestinationValidDirectoryPath;
		FString DestinationFilePath;
	};
	struct FValidatedObjectInfos
	{
		TArray<UObject*> PreviousLoadedAssets;
		TArray<FString> NewAssetsDirectoryPath;
		void Reset()
		{
			PreviousLoadedAssets.Reset();
			NewAssetsDirectoryPath.Reset();
		}
	};
	bool ValidateSourceAndDestinationForOperation(const FString& SourceDirectoryPath, const FString& DestinationDirectoryPath, bool bValidIfOnlyAllAssetCanBeOperatedOn, const TCHAR* CommandName, FValidatedPaths& OutValidatedPaths, FValidatedObjectInfos& OutObjectInfos)
	{
		// Test the path to see if they are valid
		FString FailureReason;
		OutValidatedPaths.SourceValidDirectoryPath = EditorScriptingUtils::ConvertAnyPathToLongPackagePath(SourceDirectoryPath, FailureReason);
		if (OutValidatedPaths.SourceValidDirectoryPath.IsEmpty())
		{
			UE_LOGF(LogEditorScripting, Error, "%ls. Failed to convert the source path. %ls", CommandName, *FailureReason);
			return false;
		}

		OutValidatedPaths.SourceFilePath = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(OutValidatedPaths.SourceValidDirectoryPath));
		if (OutValidatedPaths.SourceFilePath.IsEmpty())
		{
			UE_LOGF(LogEditorScripting, Error, "%ls. Failed to convert the source path '%ls' to a full path. Was it rooted?", CommandName, *OutValidatedPaths.SourceValidDirectoryPath);
			return false;
		}

		OutValidatedPaths.DestinationValidDirectoryPath = EditorScriptingUtils::ConvertAnyPathToLongPackagePath(DestinationDirectoryPath, FailureReason);
		if (OutValidatedPaths.DestinationValidDirectoryPath.IsEmpty())
		{
			UE_LOGF(LogEditorScripting, Error, "%ls. Failed to convert the destination path. %ls", CommandName, *FailureReason);
			return false;
		}

		OutValidatedPaths.DestinationFilePath = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(OutValidatedPaths.DestinationValidDirectoryPath));
		if (OutValidatedPaths.DestinationFilePath.IsEmpty())
		{
			UE_LOGF(LogEditorScripting, Error, "%ls. Failed to convert the destination path '%ls' to a full path. Was it rooted?", CommandName, *OutValidatedPaths.DestinationFilePath);
			return false;
		}

		// If the directory doesn't exist on drive then can't rename/duplicate it
		if (!IFileManager::Get().DirectoryExists(*OutValidatedPaths.SourceFilePath))
		{
			UE_LOGF(LogEditorScripting, Error, "%ls. The source directory do not exist.", CommandName);
			return false;
		}

		// Create the distination directory if it doesn't already exist
		if (!IFileManager::Get().DirectoryExists(*OutValidatedPaths.DestinationFilePath))
		{
			const bool bTree = true;
			if (!IFileManager::Get().MakeDirectory(*OutValidatedPaths.DestinationFilePath, bTree))
			{
				UE_LOGF(LogEditorScripting, Error, "%ls. The destination directory could not be created.", CommandName);
				return false;
			}
		}

		// Select all the asset the folder contains
		// Because we want to rename a folder, we can't rename any files that can't be deleted
		TArray<FAssetData> CouldNotLoadAssetData;
		TArray<FString> FailureReasons;
		bool bFailedToGetLoadedAssets = !EditorScriptingUtils::GetAssetsInPath(OutValidatedPaths.SourceValidDirectoryPath, true, OutObjectInfos.PreviousLoadedAssets, CouldNotLoadAssetData, FailureReasons);
		if (bFailedToGetLoadedAssets && bValidIfOnlyAllAssetCanBeOperatedOn)
		{
			bFailedToGetLoadedAssets = CouldNotLoadAssetData.Num() > 0;
		}
		if (bFailedToGetLoadedAssets)
		{
			UE_LOGF(LogEditorScripting, Error, "%ls. Failed to validate all assets.", CommandName);
			for (const FString& Reason : FailureReasons)
			{
				UE_LOGF(LogEditorScripting, Error, "  %ls", *Reason);
			}
			return false;
		}

		// Test to see if the destination will be valid
		if (OutObjectInfos.PreviousLoadedAssets.Num())
		{
			for (UObject* Object : OutObjectInfos.PreviousLoadedAssets)
			{
				FString ObjectPackageName = Object->GetOutermost()->GetName();
				FString ObjectLongPackagePath = FPackageName::GetLongPackagePath(ObjectPackageName);

				// Remove source from the object name
				ObjectLongPackagePath.MidInline(OutValidatedPaths.SourceValidDirectoryPath.Len(), MAX_int32, EAllowShrinking::No);

				// Create AssetPath /Game/MyFolder/MyAsset.MyAsset
				FString NewAssetPackageName;
				if (ObjectLongPackagePath.IsEmpty())
				{
					NewAssetPackageName = FString::Printf(TEXT("%s/%s.%s"), *OutValidatedPaths.DestinationValidDirectoryPath, *Object->GetName(), *Object->GetName());
				}
				else
				{
					NewAssetPackageName = FString::Printf(TEXT("%s%s/%s.%s"), *OutValidatedPaths.DestinationValidDirectoryPath, *ObjectLongPackagePath, *Object->GetName(), *Object->GetName());
				}

				if (!EditorScriptingUtils::IsAValidPathForCreateNewAsset(NewAssetPackageName, FailureReason))
				{
					UE_LOGF(LogEditorScripting, Error, "%ls. Failed to validate the destination for asset '%ls'. %ls", CommandName, *Object->GetName(), *FailureReason);
					OutObjectInfos.Reset();
					return false;
				}

				// Rename should do it, but will suggest another location via a Modal
				if (FPackageName::DoesPackageExist(NewAssetPackageName))
				{
					UE_LOGF(LogEditorScripting, Error, "%ls. Failed to validate the destination for asset '%ls'. There's alreay an asset at the destination.", CommandName, *NewAssetPackageName);
					OutObjectInfos.Reset();
					return false;
				}

				// Keep AssetPath /Game/MyFolder
				OutObjectInfos.NewAssetsDirectoryPath.Add(FPackageName::GetLongPackagePath(NewAssetPackageName));
			}
		}

		return true;
	}

	UEditorAssetSubsystem* GetEditorSubsystem()
	{
		if (GEditor)
		{
			return GEditor->GetEditorSubsystem<UEditorAssetSubsystem>();
		}
		// just use the CDO if there is no subsystem collection - UEditorAssetSubsystem doesn't have any members or anything
		return UEditorAssetSubsystem::StaticClass()->GetDefaultObject<UEditorAssetSubsystem>();
	}
}

/**
 *
 * Load operations
 *
 **/

// A wrapper around
//unreal.AssetRegistryHelpers.get_asset(unreal.AssetRegistryHelpers.get_asset_registry().get_asset_by_object_path("/Game/NewDataTable.NewDataTable"))
UObject* UEditorAssetLibrary::LoadAsset(const FString& AssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->LoadAsset(AssetPath);
}

UClass* UEditorAssetLibrary::LoadBlueprintClass(const FString& AssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->LoadBlueprintClass(AssetPath);
}

FString UEditorAssetLibrary::GetPathNameForLoadedAsset(UObject* LoadedAsset)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->GetPathNameForLoadedAsset(LoadedAsset);
}

FAssetData UEditorAssetLibrary::FindAssetData(const FString& AssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->FindAssetData(AssetPath);
}

bool UEditorAssetLibrary::DoesAssetExist(const FString& AssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DoesAssetExist(AssetPath);
}

bool UEditorAssetLibrary::DoAssetsExist(const TArray<FString>& AssetPaths)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DoAssetsExist(AssetPaths);
}

UPackage* UEditorAssetLibrary::GetPackageForObject(UObject* Object)
{
	return Object ? Object->GetPackage() : nullptr;
}

TArray<FString> UEditorAssetLibrary::FindPackageReferencersForAsset(const FString& AnyAssetPath, bool bLoadAssetsToConfirm)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->FindPackageReferencersForAsset(AnyAssetPath, bLoadAssetsToConfirm);
}

bool UEditorAssetLibrary::ConsolidateAssets(UObject* AssetToConsolidateTo, const TArray<UObject*>& AssetsToConsolidate)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->ConsolidateAssets(AssetToConsolidateTo, AssetsToConsolidate);
}

/**
 *
 * Delete operations
 *
 **/

bool UEditorAssetLibrary::DeleteLoadedAsset(UObject* AssetToDelete)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DeleteLoadedAsset(AssetToDelete);
}

bool UEditorAssetLibrary::DeleteLoadedAssets(const TArray<UObject*>& AssetsToDelete)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DeleteLoadedAssets(AssetsToDelete);
}

bool UEditorAssetLibrary::DeleteAsset(const FString& AssetPathToDelete)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DeleteAsset(AssetPathToDelete);
}

bool UEditorAssetLibrary::DeleteDirectory(const FString& DirectoryPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DeleteDirectory(DirectoryPath);
}

/**
 *
 * Duplicate operations
 *
 **/

UObject* UEditorAssetLibrary::DuplicateLoadedAsset(UObject* SourceAsset, const FString& DestinationAssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DuplicateLoadedAsset(SourceAsset, DestinationAssetPath);
}

UObject* UEditorAssetLibrary::DuplicateAsset(const FString& SourceAssetPath, const FString& DestinationAssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DuplicateAsset(SourceAssetPath, DestinationAssetPath);
}

bool UEditorAssetLibrary::DuplicateDirectory(const FString& SourceDirectoryPath, const FString& DestinationDirectoryPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DuplicateDirectory(SourceDirectoryPath, DestinationDirectoryPath);
}

/**
 *
 * Rename operations
 *
 **/

bool UEditorAssetLibrary::RenameLoadedAsset(UObject* SourceAsset, const FString& DestinationAssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->RenameLoadedAsset(SourceAsset, DestinationAssetPath);
}

bool UEditorAssetLibrary::RenameAsset(const FString& SourceAssetPath, const FString& DestinationAssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->RenameAsset(SourceAssetPath, DestinationAssetPath);
}

bool UEditorAssetLibrary::RenameDirectory(const FString& SourceDirectoryPath, const FString& DestinationDirectoryPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->RenameDirectory(SourceDirectoryPath, DestinationDirectoryPath);
}

/**
 *
 * Checkout operations
 *
 **/

bool UEditorAssetLibrary::CheckoutLoadedAsset(UObject* AssetToCheckout)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->CheckoutLoadedAsset(AssetToCheckout);
}

bool UEditorAssetLibrary::CheckoutLoadedAssets(const TArray<UObject*>& AssetsToCheckout)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->CheckoutLoadedAssets(AssetsToCheckout);
}

bool UEditorAssetLibrary::CheckoutAsset(const FString& AssetsToCheckout)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->CheckoutAsset(AssetsToCheckout);
}

bool UEditorAssetLibrary::CheckoutDirectory(const FString& DirectoryPath, bool bRecursive)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->CheckoutDirectory(DirectoryPath, bRecursive);
}

/**
 *
 * Save operation
 *
 **/

bool UEditorAssetLibrary::SaveLoadedAsset(UObject* AssetToSave, bool bOnlyIfIsDirty)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->SaveLoadedAsset(AssetToSave, bOnlyIfIsDirty);
}

bool UEditorAssetLibrary::SaveLoadedAssets(const TArray<UObject*>& AssetsToSave, bool bOnlyIfIsDirty)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->SaveLoadedAssets(AssetsToSave, bOnlyIfIsDirty);
}

bool UEditorAssetLibrary::SaveAsset(const FString& AssetsToSave, bool bOnlyIfIsDirty)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->SaveAsset(AssetsToSave, bOnlyIfIsDirty);
}

bool UEditorAssetLibrary::SaveDirectory(const FString& DirectoryPath, bool bOnlyIfIsDirty, bool bRecursive)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->SaveDirectory(DirectoryPath, bOnlyIfIsDirty, bRecursive);
}

/**
 *
 * Directory operations
 *
 **/

bool UEditorAssetLibrary::DoesDirectoryExist(const FString& DirectoryPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DoesDirectoryExist(DirectoryPath);
}

bool UEditorAssetLibrary::DoesDirectoryHaveAssets(const FString& DirectoryPath, bool bRecursive)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->DoesDirectoryContainAssets(DirectoryPath, bRecursive);
}

bool UEditorAssetLibrary::MakeDirectory(const FString& DirectoryPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->MakeDirectory(DirectoryPath);
}

/**
 *
 * List operations
 *
 **/

TArray<FString> UEditorAssetLibrary::ListAssets(const FString& DirectoryPath, bool bRecursive /*= false*/, bool bIncludeFolder /*= false*/)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->ListAssets(DirectoryPath, bRecursive, bIncludeFolder);
}

TArray<FString> UEditorAssetLibrary::ListAssetByTagValue(FName TagName, const FString& TagValue)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->ListAssetsByTagValue(TagName, TagValue);
}

TMap<FName, FString> UEditorAssetLibrary::GetTagValues(const FString& AssetPath)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->GetTagValues(AssetPath);
}

namespace UE{ namespace Private {
	// This is a long standing convention, but not encoded in an obvious owner
	// that I could find:
	static const TCHAR* DefaultRootAssetDirectory = TEXT("Game");
	static FString ProjectRootAssetDirectory = TEXT("Game");
}}

FString UEditorAssetLibrary::GetProjectRootAssetDirectory()
{
	using namespace UE::Private;
	return ProjectRootAssetDirectory;
}

void UEditorAssetLibrary::OverrideProjectRootAssetDirectory(FStringView InProjectRootAssetDirectory)
{
	using namespace UE::Private;
	if(ensureMsgf(!InProjectRootAssetDirectory.StartsWith(TEXT("/")), TEXT("Expected root directory name without path")))
	{
		ProjectRootAssetDirectory = InProjectRootAssetDirectory;
	}

}

void UEditorAssetLibrary::ResetProjectRootAssetDirectory()
{
	using namespace UE::Private;
	ProjectRootAssetDirectory = DefaultRootAssetDirectory;
}

TMap<FName, FString> UEditorAssetLibrary::GetMetadataTagValues(UObject* Object)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->GetMetadataTagValues(Object);
}

FString UEditorAssetLibrary::GetMetadataTag(UObject* Object, FName Tag)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->GetMetadataTag(Object, Tag);
}

void UEditorAssetLibrary::SetMetadataTag(UObject* Object, FName Tag, const FString& Value)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->SetMetadataTag(Object, Tag, Value);
}

void UEditorAssetLibrary::RemoveMetadataTag(UObject* Object, FName Tag)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = InternalEditorLevelLibrary::GetEditorSubsystem();
	return EditorAssetSubsystem->RemoveMetadataTag(Object, Tag);
}

void UEditorAssetLibrary::SyncBrowserToObjects(const TArray<FString>& AssetPaths)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingUtils::IsInEditorAndNotPlaying() || !InternalEditorLevelLibrary::IsAssetRegistryModuleLoading())
	{
		return;
	}

	if (GEditor)
	{
		TArray<FAssetData> Assets;
		for (const FString& AssetPath : AssetPaths)
		{
			FString FailureReason;
			FAssetData Asset = EditorScriptingUtils::FindAssetDataFromAnyPath(AssetPath, FailureReason);
			if (Asset.IsValid())
			{
				Assets.Add(Asset);
			}
			else
			{
				UE_LOGF(LogEditorScripting, Warning, "SyncBrowserToObjects. Cannot sync %ls : %ls", *AssetPath, *FailureReason);
			}
		}
		if (Assets.Num() > 0)
		{
			GEditor->SyncBrowserToObjects(Assets);
		}
	}
}

TArray<UEdGraphNode*> UEditorAssetLibrary::ImportNodesFromText(UEdGraph* DestinationGraph, const FString& TextToImport)
{
	check(IsInGameThread());

	TArray<UEdGraphNode*> ImportedNodes;

	if (!DestinationGraph)
	{
		UE_LOGF(LogEditorScripting, Error, "ImportNodesFromText. DestinationGraph is null");
		return ImportedNodes;
	}

	if (!FEdGraphUtilities::CanImportNodesFromText(DestinationGraph, TextToImport))
	{
		UE_LOGF(LogEditorScripting, Warning, "ImportNodesFromText. Text is not importable into graph '%ls'", *DestinationGraph->GetName());
		return ImportedNodes;
	}

	FScopedTransaction Transaction(LOCTEXT("ImportNodesFromText", "Import Nodes From Text"));
	DestinationGraph->Modify();

	TSet<UEdGraphNode*> ImportedSet;
	FEdGraphUtilities::ImportNodesFromText(DestinationGraph, TextToImport, /*out*/ ImportedSet);

	ImportedNodes.Reserve(ImportedSet.Num());
	for (UEdGraphNode* Node : ImportedSet)
	{
		if (Node)
		{
			ImportedNodes.Add(Node);
		}
	}

	if (ImportedNodes.IsEmpty())
	{
		Transaction.Cancel();
		UE_LOGF(LogEditorScripting, Warning,
			"ImportNodesFromText. Parsed text but produced 0 spawnable nodes for graph '%ls'",
			*DestinationGraph->GetName());
		return ImportedNodes;
	}

	for (UEdGraphNode* Node : ImportedNodes)
	{
		Node->CreateNewGuid();
	}

	// AIGraph-derived destinations (BehaviorTree, EQS, ConversationGraph) need a
	// subnode-reparenting + finalization pass that mirrors FAIGraphEditor::PasteNodesHere.
	// Without it, subnode-bearing pastes orphan the subnodes as peer top-level nodes.
	if (UAIGraph* AIGraph = Cast<UAIGraph>(DestinationGraph))
	{
		AIGraph->LockUpdates();
		ON_SCOPE_EXIT { AIGraph->UnlockUpdates(); };

		// Pass 1: non-subnodes — clear stale subnodes, build ParentMap keyed by CopySubNodeIndex.
		TMap<int32, UAIGraphNode*> ParentMap;
		for (UEdGraphNode* Node : ImportedNodes)
		{
			if (UAIGraphNode* AINode = Cast<UAIGraphNode>(Node); AINode && !AINode->IsSubNode())
			{
				AINode->RemoveAllSubNodes();
				ParentMap.Add(AINode->CopySubNodeIndex, AINode);
			}
		}

		// Pass 2: subnodes — detach from graph, reparent via AddSubNode.
		// Iterate in reverse so RemoveAt is safe on indices we've already processed.
		for (int32 Idx = ImportedNodes.Num() - 1; Idx >= 0; --Idx)
		{
			UAIGraphNode* AINode = Cast<UAIGraphNode>(ImportedNodes[Idx]);
			if (AINode && AINode->IsSubNode())
			{
				AINode->NodePosX = 0;
				AINode->NodePosY = 0;
				AINode->DestroyNode();

				if (UAIGraphNode** ParentPtr = ParentMap.Find(AINode->CopySubNodeIndex))
				{
					AINode->ParentNode = *ParentPtr;
					(*ParentPtr)->AddSubNode(AINode, DestinationGraph);
				}
				else
				{
					UE_LOGF(LogEditorScripting, Warning,
						"ImportNodesFromText. Subnode '%ls' (CopySubNodeIndex=%d) had no matching parent in pasted set; dropping.",
						*AINode->GetName(), AINode->CopySubNodeIndex);
				}

				// Returned-array hygiene: subnodes aren't graph nodes after reparenting.
				ImportedNodes.RemoveAt(Idx);
			}
		}

		AIGraph->UpdateClassData();
		AIGraph->OnNodesPasted(TextToImport);
		// UnlockUpdates() runs via ON_SCOPE_EXIT above; UpdateAsset() fires once at scope exit.

		if (UObject* GraphOwner = DestinationGraph->GetOuter())
		{
			GraphOwner->PostEditChange();
			GraphOwner->MarkPackageDirty();
		}
	}

	DestinationGraph->NotifyGraphChanged();

	if (UBlueprint* OwnerBlueprint = FBlueprintEditorUtils::FindBlueprintForGraph(DestinationGraph))
	{
		bool bStructural = false;
		for (UEdGraphNode* Node : ImportedNodes)
		{
			if (UK2Node* K2 = Cast<UK2Node>(Node))
			{
				if (K2->NodeCausesStructuralBlueprintChange())
				{
					bStructural = true;
					break;
				}
			}
		}

		if (bStructural)
		{
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(OwnerBlueprint);
		}
		else
		{
			FBlueprintEditorUtils::MarkBlueprintAsModified(OwnerBlueprint);
		}
	}

	UE_LOGF(LogEditorScripting, Display,
		"ImportNodesFromText. %d node(s) landed in graph '%ls' (class=%ls)",
		ImportedNodes.Num(),
		*DestinationGraph->GetName(),
		*DestinationGraph->GetClass()->GetName());

	return ImportedNodes;
}

bool UEditorAssetLibrary::CanImportNodesFromText(const UEdGraph* DestinationGraph, const FString& TextToImport)
{
	check(IsInGameThread());

	if (!DestinationGraph)
	{
		UE_LOGF(LogEditorScripting, Verbose, "CanImportNodesFromText. DestinationGraph is null");
		return false;
	}
	return FEdGraphUtilities::CanImportNodesFromText(DestinationGraph, TextToImport);
}

TArray<UEdGraph*> UEditorAssetLibrary::GetGraphsForObject(UObject* Asset)
{
	check(IsInGameThread());

	TArray<UEdGraph*> Result;
	if (!Asset)
	{
		UE_LOGF(LogEditorScripting, Warning, "GetGraphsForObject. Asset is null");
		return Result;
	}

	ForEachObjectWithOuter(Asset,
		[&Result](UObject* InObject)
		{
			if (UEdGraph* Graph = Cast<UEdGraph>(InObject))
			{
				if (IsValid(Graph))
				{
					Result.Add(Graph);
				}
			}
		},
		EGetObjectsFlags::IncludeNestedObjects,
		/*ExclusionFlags*/ RF_NoFlags,
		/*ExclusionInternalFlags*/ EInternalObjectFlags::Garbage);

	return Result;
}

#undef LOCTEXT_NAMESPACE


