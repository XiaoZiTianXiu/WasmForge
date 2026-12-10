// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasDragImports.h"

#include "AssetImportTask.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetSelection.h"
#include "AssetToolsModule.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "ObjectTools.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "UObject/StrongObjectPtr.h"

namespace UnrealCanvasDragImportsDefs
{
	/** Whether Folder holds an asset, or a folder of them, named Name: saved or not (HasAssets sees only saved ones). */
	bool IsTaken(IAssetRegistry& Registry, const FString& Folder, const FString& Name)
	{
		const FString Path = Folder / Name;
		TArray<FAssetData> Under;
		Registry.GetAssetsByPath(FName(*Path), Under, /*bRecursive*/ true, /*bIncludeOnlyOnDiskAssets*/ false);
		return !Under.IsEmpty() || FPackageName::DoesPackageExist(Path) || FindPackage(nullptr, *Path) != nullptr;
	}
}

FString FUnrealCanvasDragImports::MakeUniqueSource(const FString& File, const FString& Folder)
{
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	const FString Base = FPaths::GetBaseFilename(File);
	if (!UnrealCanvasDragImportsDefs::IsTaken(Registry, Folder, Base))
	{
		return File;
	}
	IFileManager& FileManager = IFileManager::Get();
	const FString Sidecar = FPaths::SetExtension(File, TEXT("c2pa"));
	for (int32 Suffix = 2; Suffix < 1000; ++Suffix)
	{
		const FString Name = FString::Printf(TEXT("%s_%d"), *Base, Suffix);
		const FString Copy = FPaths::GetPath(File) / Name + TEXT(".") + FPaths::GetExtension(File);
		const FString CopySidecar = FPaths::SetExtension(Copy, TEXT("c2pa"));
		// The file can be anywhere a caller names (DragFilesAt), so a file of that name beside it is the user's, and a
		// sidecar left there would vouch for the copy.
		if (UnrealCanvasDragImportsDefs::IsTaken(Registry, Folder, Name)
			|| FileManager.FileExists(*Copy) || FileManager.FileExists(*CopySidecar))
		{
			continue;
		}
		if (FileManager.Copy(*Copy, *File, /*Replace*/ false) != COPY_OK)
		{
			return File;
		}
		if (FileManager.FileExists(*Sidecar))
		{
			FileManager.Copy(*CopySidecar, *Sidecar, /*Replace*/ false);
		}
		return Copy;
	}
	return File;
}

FUnrealCanvasDragImports::FUnrealCanvasDragImports(TArray<FString> InFiles, FString InFolder)
	: Files(MoveTemp(InFiles))
	, Folder(MoveTemp(InFolder))
{
	if (GEditor)
	{
		if (UEditorAssetSubsystem* EditorAssets = GEditor->GetEditorSubsystem<UEditorAssetSubsystem>())
		{
			ExtractAssetHandle = EditorAssets->GetOnExtractAssetFromFile().AddRaw(this, &FUnrealCanvasDragImports::ExtractAssetsFromFiles);
		}
		ActorAddedHandle = GEditor->OnLevelActorAdded().AddRaw(this, &FUnrealCanvasDragImports::HandleLevelActorAdded);
	}
}

FUnrealCanvasDragImports::~FUnrealCanvasDragImports()
{
	StopListening();
}

void FUnrealCanvasDragImports::StopListening()
{
	if (GEditor)
	{
		if (UEditorAssetSubsystem* EditorAssets = GEditor->GetEditorSubsystem<UEditorAssetSubsystem>())
		{
			EditorAssets->GetOnExtractAssetFromFile().Remove(ExtractAssetHandle);
		}
		GEditor->OnLevelActorAdded().Remove(ActorAddedHandle);
	}
	ExtractAssetHandle.Reset();
	ActorAddedHandle.Reset();
}

void FUnrealCanvasDragImports::ExtractAssetsFromFiles(const TArray<FString>& InFiles, TArray<FAssetData>& OutAssets)
{
	// Another listener made something of the files already (Media Plate's, for a video): the viewport places that.
	if (bFinished || !OutAssets.IsEmpty() || InFiles != Files)
	{
		return;
	}

	if (!bImportTried)
	{
		bImportTried = true;

		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		TArray<TStrongObjectPtr<UAssetImportTask>> Tasks;
		TArray<UAssetImportTask*> TaskList;
		for (const FString& File : Files)
		{
			const FString Source = MakeUniqueSource(File, Folder);
			UAssetImportTask* Task = NewObject<UAssetImportTask>();
			Task->Filename = Source;
			Task->DestinationPath = Folder;
			Task->DestinationName = FPaths::GetBaseFilename(Source);
			Task->bAutomated = true;
			Task->bSave = false;
			Task->bAsync = false;
			TaskList.Add(Task);
			Tasks.Emplace(Task);
		}
		AssetTools.ImportAssetTasks(TaskList);

		for (const TStrongObjectPtr<UAssetImportTask>& Task : Tasks)
		{
			// The materials and textures an import makes beside its mesh come along with it.
			UObject* Placeable = nullptr;
			for (UObject* Object : Task->GetObjects())
			{
				if (Object != nullptr && Placeable == nullptr && FActorFactoryAssetProxy::GetFactoryForAssetObject(Object) != nullptr)
				{
					Placeable = Object;
				}
			}
			TArray<TWeakObjectPtr<UObject>>& Made = Placeable != nullptr ? Imported : Unplaceable;
			for (UObject* Object : Task->GetObjects())
			{
				if (Object != nullptr)
				{
					Made.Add(Object);
				}
			}
			if (Placeable != nullptr)
			{
				Assets.Emplace(Placeable);
			}
		}
	}
	OutAssets.Append(Assets);
}

void FUnrealCanvasDragImports::HandleLevelActorAdded(AActor* Actor)
{
	bPlacedActor = true;
}

void FUnrealCanvasDragImports::Finish()
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;
	StopListening();

	TArray<UObject*> Unused;
	const auto CollectLive = [&Unused](const TArray<TWeakObjectPtr<UObject>>& Made)
	{
		for (const TWeakObjectPtr<UObject>& Object : Made)
		{
			if (UObject* Live = Object.Get())
			{
				Unused.Add(Live);
			}
		}
	};
	CollectLive(Unplaceable);
	if (!bPlacedActor)
	{
		CollectLive(Imported);
	}
	if (!Unused.IsEmpty())
	{
		ObjectTools::DeleteObjects(Unused, /*bShowConfirmation*/ false);
	}
	Assets.Reset();
	Imported.Reset();
	Unplaceable.Reset();
}
