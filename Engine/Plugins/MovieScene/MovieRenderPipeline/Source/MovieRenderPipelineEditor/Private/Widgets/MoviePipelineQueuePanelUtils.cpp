// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelineQueuePanelUtils.h"

#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphConfigFactory.h"
#include "LevelSequence.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineQueueSubsystem.h"
#include "MovieRenderPipelineSettings.h"

#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "FileHelpers.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

#define LOCTEXT_NAMESPACE "MoviePipelineQueuePanelUtils"

namespace UE::MovieRenderPipelineEditor::Private
{
	bool CanOpenMap(const FSoftObjectPath& MapPath)
	{
		const UMoviePipelineQueueSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		check(Subsystem);

		IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();
		return !Subsystem->IsRendering() && !GEditor->PlayWorld
			&& AssetRegistry.GetAssetByObjectPath(AssetRegistry.GetRedirectedObjectPath(MapPath)).IsInstanceOf(UWorld::StaticClass());
	}

	bool OpenMap(FSoftObjectPath MapPath)
	{
		if (!CanOpenMap(MapPath))
		{
			return false;
		}

		MapPath = FAssetRegistryModule::GetRegistry().GetRedirectedObjectPath(MapPath);

		const UWorld* CurrentWorld = GEditor->GetEditorWorldContext().World();
		if (CurrentWorld && CurrentWorld->GetPackage()->GetName() == MapPath.GetLongPackageName())
		{
			return true;
		}

		FString MapFilename;
		if (!FPackageName::DoesPackageExist(MapPath.GetLongPackageName(), &MapFilename))
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
				LOCTEXT("MapPackageMissing", "The map '{0}' could not be found on disk. Save the map or choose another map for this job."),
				FText::FromString(MapPath.ToString())));
			return false;
		}

		constexpr bool bPromptUserToSave = true;
		constexpr bool bSaveMapPackages = true;
		constexpr bool bSaveContentPackages = true;
		if (!FEditorFileUtils::SaveDirtyPackages(bPromptUserToSave, bSaveMapPackages, bSaveContentPackages))
		{
			return false;
		}

		return FEditorFileUtils::LoadMap(MapFilename);
	}

	bool CanOpenSequence(const FSoftObjectPath& SequencePath)
	{
		IAssetRegistry& AssetRegistry = FAssetRegistryModule::GetRegistry();
		return AssetRegistry.GetAssetByObjectPath(AssetRegistry.GetRedirectedObjectPath(SequencePath)).IsInstanceOf(ULevelSequence::StaticClass());
	}

	void OpenSequence(FSoftObjectPath SequencePath)
	{
		if (ULevelSequence* Sequence = Cast<ULevelSequence>(SequencePath.TryLoad()))
		{
			GEditor->EditObject(Sequence);
		}
		else
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
				LOCTEXT("SequenceLoadFailed", "The level sequence '{0}' could not be loaded. Choose another sequence for this job."),
				FText::FromString(SequencePath.ToString())));
		}
	}

	UMovieGraphConfig* GenerateNewShotSubgraph(const UMoviePipelineExecutorJob* InJob, UMoviePipelineExecutorShot* InShot)
	{
		UMovieGraphConfigFactory* GraphFactory = NewObject<UMovieGraphConfigFactory>();
		GraphFactory->InitialSubgraphAsset = InJob->GetGraphPreset();

		const FAssetToolsModule& AssetToolsModule = FAssetToolsModule::GetModule();
		UObject* NewAsset = AssetToolsModule.Get().CreateAssetWithDialog(GraphFactory->GetSupportedClass(), GraphFactory);

		// A cancel in the dialog returns null -- don't ensure
		UMovieGraphConfig* NewGraph = Cast<UMovieGraphConfig>(NewAsset);
		if (!NewGraph)
		{
			return nullptr;
		}

		constexpr bool bOnlyDirty = false;
		UEditorLoadingAndSavingUtils::SavePackages({ NewGraph->GetPackage() }, bOnlyDirty);

		InShot->SetGraphPreset(NewGraph);
		return NewGraph;
	}

	void SaveTransientQueueToAsset(UMoviePipelineQueue* DestinationQueue)
	{
		if (!DestinationQueue)
		{
			return;
		}

		UMoviePipelineQueueSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		check(Subsystem);

		// Copy the live (transient) queue state into the destination asset
		UMoviePipelineQueue* CurrentQueue = Subsystem->GetQueue();
		DestinationQueue->CopyFrom(CurrentQueue);
		DestinationQueue->SetQueueOrigin(nullptr);
		DestinationQueue->MarkPackageDirty();
		DestinationQueue->SetFlags(RF_Public | RF_Standalone | RF_Transactional);

		FAssetRegistryModule::AssetCreated(DestinationQueue);

		constexpr bool bCheckDirty = false;
		constexpr bool bPromptToSave = false;
		const FEditorFileUtils::EPromptReturnCode PromptReturnCode =
			FEditorFileUtils::PromptForCheckoutAndSave({ DestinationQueue->GetPackage() }, bCheckDirty, bPromptToSave);

		if (PromptReturnCode == FEditorFileUtils::EPromptReturnCode::PR_Success)
		{
			// Reload the queue from the newly saved asset so the subsystem tracks it as the origin
			constexpr bool bPromptOnReplacingDirtyQueue = false;
			Subsystem->LoadQueue(DestinationQueue, bPromptOnReplacingDirtyQueue);
		}
	}

	void SaveQueue()
	{
		UMoviePipelineQueue* QueueOrigin = GetQueueOrigin();

		// If the queue has no known origin asset, fall through to "Save As" so the user picks a path
		if (!QueueOrigin)
		{
			SaveQueueAs();
			return;
		}

		SaveTransientQueueToAsset(QueueOrigin);
	}

	void SaveQueueAs()
	{
		UMoviePipelineQueueSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		check(Subsystem);
		UMoviePipelineQueue* CurrentQueue = Subsystem->GetQueue();

		FString PackageName;
		if (!GetSavePresetPackageName(CurrentQueue->GetName(), PackageName))
		{
			return;
		}

		const FString NewAssetName = FPackageName::GetLongPackageAssetName(PackageName);
		UPackage* NewPackage = CreatePackage(*PackageName);
		NewPackage->MarkAsFullyLoaded();

		UMoviePipelineQueue* DuplicateQueue = DuplicateObject<UMoviePipelineQueue>(CurrentQueue, NewPackage, *NewAssetName);
		SaveTransientQueueToAsset(DuplicateQueue);
	}

	void ImportSavedQueueAsset(const FAssetData& InPresetAsset)
	{
		UMoviePipelineQueueSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		check(Subsystem);

		UMoviePipelineQueue* SavedQueue = CastChecked<UMoviePipelineQueue>(InPresetAsset.GetAsset());
		Subsystem->LoadQueue(SavedQueue);
	}

	bool IsQueueDirty()
	{
		const UMoviePipelineQueueSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		check(Subsystem);
		return Subsystem->IsQueueDirty();
	}

	UMoviePipelineQueue* GetQueueOrigin()
	{
		UMoviePipelineQueueSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		check(Subsystem);

		const UMoviePipelineQueue* Queue = Subsystem->GetQueue();
		return Queue ? Queue->GetQueueOrigin() : nullptr;
	}

	FString GetQueueOriginName()
	{
		const UMoviePipelineQueue* QueueOrigin = GetQueueOrigin();
		if (!QueueOrigin)
		{
			return FString();
		}

		const UPackage* Package = QueueOrigin->GetPackage();
		if (!Package)
		{
			return FString();
		}

		FString OutPackageRoot, OutPackagePath, OutPackageName;
		if (FPackageName::SplitLongPackageName(Package->GetName(), OutPackageRoot, OutPackagePath, OutPackageName))
		{
			return OutPackageName;
		}

		return FString();
	}

	bool OpenSaveDialog(const FString& InDefaultPath, const FString& InNewNameSuggestion, FString& OutPackageName)
	{
		FSaveAssetDialogConfig SaveAssetDialogConfig;
		SaveAssetDialogConfig.DefaultPath = InDefaultPath;
		SaveAssetDialogConfig.DefaultAssetName = InNewNameSuggestion;
		SaveAssetDialogConfig.AssetClassNames.Add(UMoviePipelineQueue::StaticClass()->GetClassPathName());
		SaveAssetDialogConfig.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::AllowButWarn;
		SaveAssetDialogConfig.DialogTitleOverride = LOCTEXT("SaveQueueAssetDialogTitle", "Save Queue Asset");

		FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
		const FString SaveObjectPath = ContentBrowserModule.Get().CreateModalSaveAssetDialog(SaveAssetDialogConfig);

		if (!SaveObjectPath.IsEmpty())
		{
			OutPackageName = FPackageName::ObjectPathToPackageName(SaveObjectPath);
			return true;
		}

		return false;
	}

	bool GetSavePresetPackageName(const FString& InExistingName, FString& OutName)
	{
		UMovieRenderPipelineProjectSettings* ConfigSettings = GetMutableDefault<UMovieRenderPipelineProjectSettings>();

		const FString DefaultSaveDirectory = ConfigSettings->PresetSaveDir.Path;

		FString DialogStartPath;
		FPackageName::TryConvertFilenameToLongPackageName(DefaultSaveDirectory, DialogStartPath);
		if (DialogStartPath.IsEmpty())
		{
			DialogStartPath = TEXT("/Game");
		}

		FString UniquePackageName;
		FString UniqueAssetName;

		FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
		AssetToolsModule.Get().CreateUniqueAssetName(DialogStartPath / InExistingName, TEXT(""), UniquePackageName, UniqueAssetName);

		const FString DialogStartName = FPaths::GetCleanFilename(UniqueAssetName);

		FString UserPackageName;
		FString NewPackageName;

		bool bFilenameValid = false;
		while (!bFilenameValid)
		{
			if (!OpenSaveDialog(DialogStartPath, DialogStartName, UserPackageName))
			{
				return false;
			}

			NewPackageName = UserPackageName;

			FText OutError;
			bFilenameValid = FFileHelper::IsFilenameValidForSaving(NewPackageName, OutError);
		}

		// Remember the last save location for next time
		ConfigSettings->PresetSaveDir.Path = FPackageName::GetLongPackagePath(UserPackageName);
		ConfigSettings->SaveConfig();
		OutName = MoveTemp(NewPackageName);
		return true;
	}
}

#undef LOCTEXT_NAMESPACE // MoviePipelineQueuePanelUtils
