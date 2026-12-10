// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlFocus.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dialogs/Dialogs.h"
#include "Editor/UnrealEdEngine.h"
#include "Misc/PackageName.h"
#include "AssetManagerEditorModule.h"
#include "ContentBrowserModule.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "IContentBrowserSingleton.h"
#include "LevelEditor.h"
#include "LoreSourceControlUtils.h"
#include "Selection.h"
#include "SourceControlHelpers.h"
#include "SourceControlWindows.h"
#include "UnrealEdGlobals.h"
#include "UObject/ObjectSaveContext.h"

#define LOCTEXT_NAMESPACE "LoreSourceControlFocus"

FLoreSourceControlFocus::FLoreSourceControlFocus()
	: FocusMapFilename()
	, FocusActorFilename()
	, FocusActorCycleCount(0)
	, bActorListChanged(true)
{
}

FLoreSourceControlFocus::~FLoreSourceControlFocus()
{
	if (GEditor != nullptr)
	{
		GEditor->UnregisterForUndo(this);
	}

	if (GEngine != nullptr)
	{
		GEngine->OnLevelActorListChanged().Remove(OnActorListChangedHandle);
		GEngine->OnLevelActorAdded().Remove(OnActorAddedHandle);
		GEngine->OnLevelActorDeleted().Remove(OnActorDeletedHandle);
	}

	OnActorListChangedHandle.Reset();
	OnActorAddedHandle.Reset();
	OnActorDeletedHandle.Reset();

	if (FModuleManager::Get().IsModuleLoaded(TEXT("AssetRegistry")))
	{
		if (IAssetRegistry* AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).TryGet())
		{
			AssetRegistry->OnAssetAdded().RemoveAll(this);
			AssetRegistry->OnAssetRemoved().RemoveAll(this);
		}
	}

	UPackage::PackageSavedWithContextEvent.RemoveAll(this);
	FEditorDelegates::MapChange.RemoveAll(this);
	FEditorDelegates::OnMapOpened.RemoveAll(this);
}

void FLoreSourceControlFocus::Initialize()
{
	// When a new level is opened, we might need to focus on an actor in it.
	FEditorDelegates::OnMapOpened.AddSP(this, &FLoreSourceControlFocus::OnMapOpened);
	// When a level is changed, we need to reset the cache.
	FEditorDelegates::MapChange.AddSP(this, &FLoreSourceControlFocus::OnMapChanged);
	// Keep track of when a package is saved to disk.
	UPackage::PackageSavedWithContextEvent.AddSP(this, &FLoreSourceControlFocus::OnPackageSavedWithContextEvent);

	// Keep track of asset changes.
	if (FModuleManager::Get().IsModuleLoaded(TEXT("AssetRegistry")))
	{
		if (IAssetRegistry* AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).TryGet())
		{
			AssetRegistry->OnAssetAdded().AddRaw(this, &FLoreSourceControlFocus::OnAssetAdded);
			AssetRegistry->OnAssetRemoved().AddRaw(this, &FLoreSourceControlFocus::OnAssetRemoved);
		}
	}

	// Keep track of actor changes so we can focus on them if requested.
	OnActorDeletedHandle = GEngine->OnLevelActorDeleted().AddSP(this, &FLoreSourceControlFocus::OnActorRemoved);
	OnActorAddedHandle = GEngine->OnLevelActorAdded().AddSP(this, &FLoreSourceControlFocus::OnActorAdded);
	OnActorListChangedHandle = GEngine->OnLevelActorListChanged().AddSP(this, &FLoreSourceControlFocus::OnActorListChanged);

	GEditor->RegisterForUndo(this);
}

bool FLoreSourceControlFocus::FocusViewport(const FString& File)
{
	// Keep track of which file the user is interested in.

	if (FocusActorFilename != File)
	{
		FocusActorFilename = File;
		FocusActorCycleCount = 0;
	}

	// Grab the actors we want to focus on.

	TArray<AActor*> Actors;
	if (!GatherFileActors(Actors, File))
	{
		// If no actors were found associated with this file, let's see if there are
		// any actors that reference the asset from this file. We will focus on those
		// actors instead if we find any.
		GatherFileReferencingActors(Actors, File);
	}

	// Did we find any?

	if (Actors.Num() > 0)
	{
		// Make sure the order is deterministic.

		Actors.Sort(
			[](const AActor& A, const AActor& B)
			{
				FString LevelNameA = A.GetLevel()->GetWorld()->GetMapName();
				FString LevelNameB = B.GetLevel()->GetWorld()->GetMapName();

				if (LevelNameA != LevelNameB)
				{
					// Sort by level.
					return LevelNameA < LevelNameB;
				}
				else
				{
					// Sort by name within the same level.
					return A.GetName() < B.GetName();
				}
			}
		);

		// Grab the current level that's in the viewport.

		ULevel* CurrentLevel = nullptr;
		if (UWorld* World = GEditor->GetEditorWorldContext().World())
		{
			CurrentLevel = World->GetCurrentLevel();
		}

		// Stats on actors in the current level.

		int32 CurrentLevelActorStart = -1;	// Index of first actor in Actors array that's in the current level.
		int32 CurrentLevelActorCount = 0;	// Count of actors in Actors array that are in the current level.

		for (int32 Index = 0; Index < Actors.Num(); ++Index)
		{
			AActor* Actor = Actors[Index];
			if (Actor->GetLevel() == CurrentLevel)
			{
				CurrentLevelActorStart = (CurrentLevelActorStart == -1) ? Index : CurrentLevelActorStart;
				CurrentLevelActorCount++;
			}
		}

		// Inspect the current selected actor as a means to cycle through the actor
		// list when clicking the 'focus viewport' button repeatedly.

		int32 NextIndex = (CurrentLevelActorCount > 0) ? CurrentLevelActorStart : 0;
		if (GEditor->GetSelectedActorCount() == 1)
		{
			for (FSelectionIterator It(GEditor->GetSelectedActorIterator()); It; ++It)
			{
				if (AActor* SelectedActor = Cast<AActor>(*It))
				{
					int32 PreviousIndex = 0;
					if (Actors.Find(SelectedActor, PreviousIndex))
					{
						const bool bHasMultipleActorsInLevel = CurrentLevelActorCount > 1;
						const bool bHasActorsInOtherLevel   = CurrentLevelActorCount < Actors.Num();
						const bool bIsCyclingWithinLevel = FocusActorCycleCount < CurrentLevelActorCount;
						const bool bKeepCyclingWithinLevel = bHasMultipleActorsInLevel && (bIsCyclingWithinLevel || !bHasActorsInOtherLevel);

						if (bKeepCyclingWithinLevel)
						{
							// Keep cycling within the current level when we still have actors to visit here, or when there is
							// no other level to jump to (all matching actors are in this level — don't waste a press).
							NextIndex = CurrentLevelActorStart + (PreviousIndex - CurrentLevelActorStart + 1) % CurrentLevelActorCount;
							FocusActorCycleCount = bIsCyclingWithinLevel ? FocusActorCycleCount + 1 : 1;
						}
						else if (bHasActorsInOtherLevel)
						{
							// Cycled through this level — jump to the first actor in another level.
							NextIndex = (CurrentLevelActorStart + CurrentLevelActorCount) % Actors.Num();
							FocusActorCycleCount = 0;
						}
						else
						{
							FocusActorCycleCount = 0;
						}
					}
				}
			}
		}

		AActor* NextActor = Actors[NextIndex];
		if (ensure(NextActor))
		{
			ULevel* NextActorLevel = NextActor->GetLevel();
			if (NextActorLevel != nullptr && NextActorLevel != CurrentLevel)
			{
				if (ShowLoadLevelModal())
				{
					// Open the other level and focus on the actor again once it's loaded.
					if (FEditorFileUtils::SaveDirtyPackages(/*bPromptUserToSave=*/true, /*bSaveMapPackages=*/true, /*bSaveContentPackages=*/true))
					{
						const FString FileToOpen = SourceControlHelpers::PackageFilename(NextActorLevel->GetPackage());

						FocusMapFilename = FileToOpen;

						const bool bLoadAsTemplate = false;
						const bool bShowProgress = true;
						FEditorFileUtils::LoadMap(FileToOpen, bLoadAsTemplate, bShowProgress);
					}
				}
				else
				{
					// Stick at the current actor in the list, allowing the user to cycle through
					// the list once more before being asked again to load another map.
				}
			}
			else
			{
				GEditor->SelectNone(/*bNoteSelectionChange=*/false, /*bDeselectBSPSurfs=*/true, /*WarnAboutManyActors=*/false);
				GEditor->SelectActor(NextActor, /*bInSelected=*/true, /*bNotify=*/true, /*bSelectEvenIfHidden=*/true);
				GUnrealEd->Exec(NextActor->GetWorld(), TEXT("CAMERA ALIGN ACTIVEVIEWPORTONLY"));
			}
		}

		return true;
	}

	return false;
}

bool FLoreSourceControlFocus::FocusContentBrowser(const FString& File)
{
	TArray<AActor*> Actors;
	if (GatherFileActors(Actors, File))
	{
		GEditor->SelectNone(/*bNoteSelectionChange=*/false, /*bDeselectBSPSurfs=*/false, /*bWarnAboutManyActors=*/false);
		for (AActor* Actor : Actors)
		{
			GEditor->SelectActor(Actor, /*bSelected=*/true, /*bNotify=*/true, /*bSelectEvenIfHidden=*/true);
		}
		GEditor->NoteSelectionChange();
		GEditor->SyncToContentBrowser();
		return true;
	}

	TArray<FAssetData> Assets;
	if (GatherFileAssetDatas(Assets, File))
	{
		FContentBrowserModule& ContentBrowserModule = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
		ContentBrowserModule.Get().SyncBrowserToAssets(Assets, /*bAllowLockedBrowsers=*/false, /*bfocusContentBrowser=*/true);

		return true;
	}

	return false;
}

bool FLoreSourceControlFocus::FocusReferenceViewer(const FString& File)
{
	TArray<FAssetIdentifier> AssetIdentifiers;
	if (GatherFileAssetIdentifiers(AssetIdentifiers, File))
	{
		IAssetManagerEditorModule::Get().OpenReferenceViewerUI(AssetIdentifiers);
		return true;
	}

	return false;
}

bool FLoreSourceControlFocus::FocusHistoryViewer(const FString& File)
{
	FSourceControlWindows::DisplayRevisionHistory(TArray<FString>{ File });
	return true;
}

bool FLoreSourceControlFocus::IsFocusableInViewport(const FString& File)
{
	if (bool* Value = FocusableInViewport.Find(File))
	{
		return *Value;
	}
	else
	{
		GatherFocusableData(File);
		return FocusableInViewport[File];
	}
}

bool FLoreSourceControlFocus::IsFocusableInContentBrowser(const FString& File)
{
	if (bool* Value = FocusableInContentBrowser.Find(File))
	{
		return *Value;
	}
	else
	{
		GatherFocusableData(File);
		return FocusableInContentBrowser[File];
	}
}

bool FLoreSourceControlFocus::IsFocusableInReferenceViewer(const FString& File)
{
	if (bool* Value = FocusableInReferenceViewer.Find(File))
	{
		return *Value;
	}
	else
	{
		GatherFocusableData(File);
		return FocusableInReferenceViewer[File];
	}
}

bool FLoreSourceControlFocus::IsFocusableInHistoryViewer(const FString& File)
{
	return true;
}

/** Populates the Focusable fields */
void FLoreSourceControlFocus::GatherFocusableData(const FString& Filename)
{
	TArray<AActor*> Actors;
	GatherFileActors(Actors, Filename);

	TArray<AActor*> ReferencingActors;
	GatherFileReferencingActors(ReferencingActors, Filename);

	TArray<FAssetData> Assets;
	GatherFileAssetDatas(Assets, Filename);

	TArray<FAssetIdentifier> AssetIdentifiers;
	GatherFileAssetIdentifiers(AssetIdentifiers, Filename);

	bool bIsActorPackage = (Filename.Contains(FPackagePath::GetExternalActorsFolderName()));
	bool bFocusableInViewport = (Actors.Num() > 0) || (ReferencingActors.Num() > 0);
	bool bFocusableInContentBrowser = (bIsActorPackage && Actors.Num() > 0) || (!bIsActorPackage && Assets.Num() > 0);
	bool bFocusableInReferenceViewer = (AssetIdentifiers.Num() > 0);

	FocusableInViewport.Add(Filename, bFocusableInViewport);
	FocusableInContentBrowser.Add(Filename, bFocusableInContentBrowser);
	FocusableInReferenceViewer.Add(Filename, bFocusableInReferenceViewer);

}

/** Gathers all actors instantiated from given file */
bool FLoreSourceControlFocus::GatherFileActors(TArray<AActor*>& OutActors, const FString& InFile)
{
	if (FPackageName::IsPackageFilename(InFile))
	{
		OnActorListAccess();

		TArray<TWeakObjectPtr<AActor>> Actors;
		SourceFileActors.MultiFind(InFile, Actors, /*bMaintainOrder=*/false);

		OutActors.Reserve(Actors.Num());
		for (TWeakObjectPtr<AActor>& Actor : Actors)
		{
			if (Actor.IsValid() && !Actor->IsActorBeingDestroyed())
			{
				OutActors.Add(Actor.Get());
			}
		}
	}

	return OutActors.Num() > 0;
}

/** Gathers all actors referencering an asset from given file */
bool FLoreSourceControlFocus::GatherFileReferencingActors(TArray<AActor*>& OutActors, const FString& InFile)
{
	if (FPackageName::IsPackageFilename(InFile))
	{
		TArray<FName> PackagesToProcess;

		FString RootPackageName;
		if (FPackageName::TryConvertFilenameToLongPackageName(InFile, RootPackageName))
		{
			PackagesToProcess.Add(FName(*RootPackageName));
		}

		TSet<FName> PackagesThatReferenceAsset;
		do
		{
			TArray<FName> NextPackagesToProcess;
			for (const FName& PackageName : PackagesToProcess)
			{
				TArray<FName> Referencers;
				if (IAssetRegistry::GetChecked().GetReferencers(PackageName, Referencers, UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Hard))
				{
					for (const FName& ReferencerName : Referencers)
					{
						if (PackagesThatReferenceAsset.Contains(ReferencerName))
						{
							// Ignore if already processed.
							continue;
						}

						PackagesThatReferenceAsset.Add(ReferencerName);

						// Load package - it could be in another level.
						UPackage* Package = FindPackage(NULL, *ReferencerName.ToString());
						if (Package != nullptr)
						{
							Package->FullyLoad();
						}
						else
						{
							Package = LoadPackage(NULL, *ReferencerName.ToString(), LOAD_None);
						}

						if (Package != nullptr)
						{
							if (UWorld* World = UWorld::FindWorldInPackage(Package))
							{
								// Ignore world.
								continue;
							}
							else if (AActor* Actor = AActor::FindActorInPackage(Package, /*bEvenIfPendingKill*/false))
							{
								// Actor found!
								if (!Actor->IsActorBeingDestroyed())
								{
									OutActors.Add(Actor);
								}
							}
							else
							{
								// Actor could be further up the hierarchy - keep looking.
								NextPackagesToProcess.Add(ReferencerName);
							}
						}
					}
				}
			}

			PackagesToProcess = MoveTemp(NextPackagesToProcess);

		} while (PackagesToProcess.Num() > 0);
	}

	return OutActors.Num() > 0;
}

/** Gathers all asset data editor knows about from given file */
bool FLoreSourceControlFocus::GatherFileAssetDatas(TArray<FAssetData>& OutAssets, const FString& InFile)
{
	if (FPackageName::IsPackageFilename(InFile))
	{
		FString PackageName;
		if (FPackageName::TryConvertFilenameToLongPackageName(InFile, PackageName))
		{
			if (IAssetRegistry::GetChecked().GetAssetsByPackageName(*PackageName, OutAssets, true))
			{
				return OutAssets.Num() > 0;
			}
		}
	}

	return false;
}

/** Gathers all asset identifiers from given file */
bool FLoreSourceControlFocus::GatherFileAssetIdentifiers(TArray<FAssetIdentifier>& OutAssetIdentifiers, const FString& InFile)
{
	TArray<FAssetData> Assets;
	if (GatherFileAssetDatas(Assets, InFile))
	{
		IAssetManagerEditorModule::ExtractAssetIdentifiersFromAssetDataList(Assets, OutAssetIdentifiers);
		return OutAssetIdentifiers.Num() > 0;
	}

	return false;
}

/* To receive actors that are added/removed to/from the world */
void FLoreSourceControlFocus::OnActorAdded(AActor* InActor)
{
	TWeakObjectPtr<AActor> Actor = MakeWeakObjectPtr(InActor);

	if (Actor->GetPackage() == nullptr)
	{
		return;
	}
	if (Actor->HasAnyFlags(RF_Transient))
	{
		return;
	}

	FString Filename = SourceControlHelpers::PackageFilename(Actor->GetPackage());
	SourceFileActors.Add(Filename, Actor);
	ActorSourceFiles.Add(Actor, Filename);

	FocusableInViewport.Remove(Filename);
	FocusableInContentBrowser.Remove(Filename);
	FocusableInReferenceViewer.Remove(Filename);
}

void FLoreSourceControlFocus::OnActorRemoved(AActor* InActor)
{
	TWeakObjectPtr<AActor> Actor = MakeWeakObjectPtr(InActor);

	if (FString* Filename = ActorSourceFiles.Find(Actor))
	{
		FocusableInReferenceViewer.Remove(*Filename);
		FocusableInContentBrowser.Remove(*Filename);
		FocusableInViewport.Remove(*Filename);

		SourceFileActors.Remove(*Filename, Actor);
		ActorSourceFiles.Remove(Actor);
	}
}

void FLoreSourceControlFocus::OnActorListChanged()
{
	bActorListChanged = true;

	SourceFileActors.Empty();
	ActorSourceFiles.Empty();
	FocusableInViewport.Empty();
	FocusableInContentBrowser.Empty();
	FocusableInReferenceViewer.Empty();
}

void FLoreSourceControlFocus::OnActorListAccess()
{
	if (bActorListChanged)
	{
		SourceFileActors.Empty();
		ActorSourceFiles.Empty();
		FocusableInViewport.Empty();
		FocusableInContentBrowser.Empty();
		FocusableInReferenceViewer.Empty();

		if (UWorld* World = GEditor->GetEditorWorldContext().World())
		{
			for (TActorIterator<AActor> ActorItr(World); ActorItr; ++ActorItr)
			{
				OnActorAdded(*ActorItr);
			}
		}

		bActorListChanged = false;
	}
}

/** To focus on specific actor in another map after the map load completes. */
void FLoreSourceControlFocus::OnMapOpened(const FString& InFilename, bool bAsTemplate)
{
	if (FocusMapFilename == InFilename)
	{
		if (FocusActorFilename.Len() > 0)
		{
			FocusViewport(FocusActorFilename);
		}
	}

	FocusMapFilename.Empty();
}

void FLoreSourceControlFocus::OnMapChanged(uint32 Flags)
{
	InvalidateCache();
}

void FLoreSourceControlFocus::OnPackageSavedWithContextEvent(const FString& InFilename, UPackage* InPackage, FObjectPostSaveContext InContext)
{
	InvalidateCache(InFilename);
}

void FLoreSourceControlFocus::OnAssetAdded(const FAssetData& InAssetData)
{
	InvalidateCache(InAssetData);
}

void FLoreSourceControlFocus::OnAssetRemoved(const FAssetData& InAssetData)
{
	InvalidateCache(InAssetData);
}

void FLoreSourceControlFocus::InvalidateCache()
{
	FocusableInViewport.Empty();
	FocusableInContentBrowser.Empty();
	FocusableInReferenceViewer.Empty();
}

void FLoreSourceControlFocus::InvalidateCache(const FAssetData& InAssetData)
{
	if (FocusableInReferenceViewer.Num() > 0 || FocusableInContentBrowser.Num() > 0 || FocusableInViewport.Num() > 0)
	{
		if (InAssetData.IsAssetLoaded())
		{
			if (UPackage* Package = InAssetData.GetPackage())
			{
				const FString Filename = USourceControlHelpers::PackageFilename(Package);
				InvalidateCache(Filename);
			}
		}
		else
		{
			const FString PackageName = InAssetData.PackageName.ToString();
			const FString Filename = USourceControlHelpers::PackageFilename(PackageName);
			InvalidateCache(Filename);
		}
	}
}

void FLoreSourceControlFocus::InvalidateCache(const FString& InFilename)
{
	FocusableInReferenceViewer.Remove(*InFilename);
	FocusableInContentBrowser.Remove(*InFilename);
	FocusableInViewport.Remove(*InFilename);
}

void FLoreSourceControlFocus::PostUndo(bool bSuccess)
{
	OnActorListChanged();
}

void FLoreSourceControlFocus::PostRedo(bool bSuccess)
{
	OnActorListChanged();
}

bool FLoreSourceControlFocus::ShowLoadLevelModal()
{
	if (LoreSourceControlUtils::CanPromptUser())
	{
		const FText Title = LOCTEXT("LoadLevel_Title", "Loading Level");
		const FText Message = LOCTEXT("LoadLevel_Message",
			"This actor is in a different level. Would you like to load that level in order to preview it?");
		const FText ActionConfirm = LOCTEXT("LoadLevel_Confirm", "Yes");
		const FText ActionCancel = LOCTEXT("LoadLevel_Cancel", "No");

		FSuppressableWarningDialog::FSetupInfo Info(Message, Title, "Focus_LoadLevel_Warning");
		Info.ConfirmText = ActionConfirm;
		Info.CancelText = ActionCancel;
		Info.Image = const_cast<FSlateBrush*>(FAppStyle::GetBrush(TEXT("Icons.WarningWithColor")));

		FSuppressableWarningDialog ResolveConflicts(Info);
		return (ResolveConflicts.ShowModal() != FSuppressableWarningDialog::Cancel);
	}
	else
	{
		return false;
	}
}

#undef LOCTEXT_NAMESPACE