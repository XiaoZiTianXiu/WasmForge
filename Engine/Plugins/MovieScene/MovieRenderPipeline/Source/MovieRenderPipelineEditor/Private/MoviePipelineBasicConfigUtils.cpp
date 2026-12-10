// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelineBasicConfigUtils.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserModule.h"
#include "EdGraph/EdGraph.h"
#include "FileHelpers.h"
#include "Graph/MovieGraphConfig.h"
#include "IContentBrowserSingleton.h"
#include "Internationalization/Text.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "MoviePipelineBasicConfig.h"
#include "PackageTools.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MovieRenderPipelineEditor::Private
{
namespace
{
/**
 * Duplicates InGeneratedGraph into InPackage as InAssetName and saves the package. InPackage must already be fully loaded, and any
 * object already at the destination must be of a class compatible with InGeneratedGraph. An existing graph is overwritten in place so
 * references to it stay valid; if the save then fails, the graph keeps the new data in memory and its package is left dirty.
 */
bool SaveGeneratedGraphToPackage(UMovieGraphConfig* InGeneratedGraph, UPackage* InPackage, const FString& InAssetName, UMovieGraphConfig*& OutGraphConfig, FText& OutErrorReason)
{
	// The runtime graph is authoritative here. Discard the duplicated editor graph so it is rebuilt from runtime data when opened.
	if (InGeneratedGraph->PipelineEdGraph)
	{
		InGeneratedGraph->PipelineEdGraph->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		InGeneratedGraph->PipelineEdGraph = nullptr;
	}

	UMovieGraphConfig* SavedGraph = Cast<UMovieGraphConfig>(StaticDuplicateObject(InGeneratedGraph, InPackage, FName(*InAssetName)));
	if (!SavedGraph)
	{
		OutErrorReason = FText::Format(
			NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraph_DuplicateFailed", "Could not create the Movie Render Graph config at '{0}'."),
			FText::FromString(InPackage->GetName()));
		return false;
	}
	SavedGraph->SetFlags(RF_Public | RF_Transactional | RF_Standalone);
	SavedGraph->MarkPackageDirty();

	// MarkPackageDirty() is a no-op in some editor states (PIE, undo/redo, package loading), and saving only dirty packages would then
	// skip this one yet still report success. Save regardless of the dirty flag so success always means the file was written.
	if (!UEditorLoadingAndSavingUtils::SavePackages({ InPackage }, /*bOnlyDirty*/ false))
	{
		OutErrorReason = FText::Format(
			NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraph_WriteFailed", "Failed to write the Movie Render Graph config package '{0}' to disk."),
			FText::FromString(InPackage->GetName()));
		return false;
	}

	FAssetRegistryModule::AssetCreated(SavedGraph);
	OutGraphConfig = SavedGraph;

	return true;
}
}

bool SaveBasicConfigAsGraphConfig(UMoviePipelineBasicConfig* InBasicConfig, UMovieGraphConfig*& OutGraphConfig)
{
	OutGraphConfig = nullptr;

	if (!InBasicConfig)
	{
		return false;
	}

	UMovieGraphConfig* GeneratedGraph = UMoviePipelineBasicConfig::GenerateGraph(InBasicConfig, GetTransientPackage());
	if (!GeneratedGraph)
	{
		return false;
	}

	// Show Save As dialog for the user to choose asset path/name.
	FSaveAssetDialogConfig SaveDialogConfig;
	SaveDialogConfig.DialogTitleOverride = NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraph_DialogTitle", "Save As Movie Render Graph Config");
	SaveDialogConfig.DefaultPath = TEXT("/Game/");
	SaveDialogConfig.DefaultAssetName = TEXT("NewMovieRenderGraphConfig");
	SaveDialogConfig.AssetClassNames.Add(UMovieGraphConfig::StaticClass()->GetClassPathName());
	SaveDialogConfig.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::AllowButWarn;

	const FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	const FString SaveObjectPath = ContentBrowserModule.Get().CreateModalSaveAssetDialog(SaveDialogConfig);
	if (SaveObjectPath.IsEmpty())
	{
		return false;
	}

	const FString NewPackageName = FPackageName::ObjectPathToPackageName(SaveObjectPath);
	const FString NewAssetName = FPaths::GetBaseFilename(NewPackageName);

	UPackage* NewPackage = CreatePackage(*NewPackageName);
	const TArray<UPackage*> PackagesToSave = { NewPackage };

	// Force the target package fully loaded before the class check below, which only sees objects already in memory. An existing
	// package that is still on disk would otherwise pass that check and get silently overwritten by the save. For a package that
	// does not exist on disk this is also what marks it fully loaded, so it covers the new-asset case too.
	if (!UPackageTools::HandleFullyLoadingPackages(
		PackagesToSave, NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraph_FullyLoadOperation", "Save Movie Render Graph Config")))
	{
		return false;
	}

	// StaticDuplicateObject() is fatal, not recoverable, when an object of an incompatible class already occupies the target path, so
	// refuse the save instead of reaching it. The dialog above validates against the asset registry, but duplication cares about every
	// object in memory, including objects that were never registered as assets.
	if (const UObject* ExistingObject = FindObject<UObject>(NewPackage, *NewAssetName))
	{
		if (!ExistingObject->GetClass()->IsChildOf(GeneratedGraph->GetClass()))
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
				NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraph_IncompatibleExistingObject",
					"Cannot save the Movie Render Graph config to '{0}' because an object of type '{1}' already exists there. Choose a different name or location."),
				FText::FromString(SaveObjectPath), FText::FromName(ExistingObject->GetClass()->GetFName())));

			return false;
		}
	}

	FText SaveErrorReason;
	if (!SaveGeneratedGraphToPackage(GeneratedGraph, NewPackage, NewAssetName, OutGraphConfig, SaveErrorReason))
	{
		FMessageDialog::Open(EAppMsgType::Ok, SaveErrorReason);
		return false;
	}

	return true;
}

bool SaveBasicConfigAsGraphConfigToAsset(UMoviePipelineBasicConfig* InBasicConfig, const FString& InAssetPath, const bool bInOverwriteExisting, UMovieGraphConfig*& OutGraphConfig, FText& OutErrorReason)
{
	OutGraphConfig = nullptr;

	if (!InBasicConfig)
	{
		OutErrorReason = NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraphToAsset_NullConfig", "Can't save a null Basic config as a Movie Render Graph config.");
		return false;
	}

	const FString NewPackageName = FPackageName::ObjectPathToPackageName(InAssetPath);
	FText InvalidPathReason;
	if (!FPackageName::IsValidObjectPath(InAssetPath, &InvalidPathReason) ||
		!FPackageName::IsValidLongPackageName(NewPackageName, /*bIncludeReadOnlyRoots*/ false, &InvalidPathReason))
	{
		OutErrorReason = FText::Format(
			NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraphToAsset_InvalidPath", "'{0}' is not a valid asset path: {1}"),
			FText::FromString(InAssetPath), InvalidPathReason);
		return false;
	}

	const FString NewAssetName = FPackageName::GetShortName(NewPackageName);
	if (InAssetPath.Contains(TEXT(".")) && InAssetPath != NewPackageName + TEXT(".") + NewAssetName)
	{
		OutErrorReason = NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraphToAsset_MismatchedObjectName",
			"The object path must name a top-level asset whose name matches its package name.");
		return false;
	}

	if (FName(*NewAssetName).IsNone())
	{
		OutErrorReason = NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraphToAsset_NoneAssetName", "The asset name cannot be None.");
		return false;
	}

	// An in-memory package alone is not an existing asset; a failed load, for example, can leave an empty one behind.
	UPackage* ExistingPackage = FindPackage(nullptr, *NewPackageName);
	const bool bPackageExistsOnDisk = FPackageName::DoesPackageExist(NewPackageName);
	const bool bAssetExists = (ExistingPackage && FindObject<UObject>(ExistingPackage, *NewAssetName)) || bPackageExistsOnDisk;
	if (!bInOverwriteExisting && bAssetExists)
	{
		OutErrorReason = FText::Format(
			NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraphToAsset_AlreadyExists", "An asset already exists at '{0}'. Enable overwriting to replace it."),
			FText::FromString(NewPackageName));
		return false;
	}

	UMovieGraphConfig* GeneratedGraph = UMoviePipelineBasicConfig::GenerateGraph(InBasicConfig, GetTransientPackage());
	if (!GeneratedGraph)
	{
		OutErrorReason = NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraphToAsset_GenerateFailed", "Failed to generate a Movie Render Graph config from the Basic config.");
		return false;
	}

	UPackage* NewPackage = CreatePackage(*NewPackageName);

	// FullyLoad() discards the load result, and HandleFullyLoadingPackages() may prompt. Check LoadPackage() directly
	// so a failed load cannot be mistaken for an empty destination. IsFullyLoaded() also handles new packages without a disk file.
	if (!NewPackage->IsFullyLoaded())
	{
		if (!LoadPackage(nullptr, *NewPackageName, LOAD_None) || !NewPackage->IsFullyLoaded())
		{
			OutErrorReason = FText::Format(
				NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraphToAsset_LoadFailed", "Cannot overwrite '{0}' because its package could not be fully loaded."),
				FText::FromString(NewPackageName));
			return false;
		}
	}

	const UObject* ExistingObject = FindObject<UObject>(NewPackage, *NewAssetName);

	// A package can load successfully without containing the expected asset. Overwrite requires an existing graph to validate.
	if (bPackageExistsOnDisk && !ExistingObject)
	{
		OutErrorReason = FText::Format(
			NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraphToAsset_MissingExistingAsset", "Cannot overwrite '{0}' because the expected asset was not found in its package."),
			FText::FromString(NewPackageName));
		return false;
	}

	if (ExistingObject)
	{
		if (!ExistingObject->GetClass()->IsChildOf(GeneratedGraph->GetClass()))
		{
			OutErrorReason = FText::Format(
				NSLOCTEXT("MoviePipelineEditorBasicConfigUtils", "SaveAsGraph_IncompatibleExistingObject",
					"Cannot save the Movie Render Graph config to '{0}' because an object of type '{1}' already exists there. Choose a different name or location."),
				FText::FromString(NewPackageName), FText::FromName(ExistingObject->GetClass()->GetFName()));
			return false;
		}
	}

	return SaveGeneratedGraphToPackage(GeneratedGraph, NewPackage, NewAssetName, OutGraphConfig, OutErrorReason);
}
}
