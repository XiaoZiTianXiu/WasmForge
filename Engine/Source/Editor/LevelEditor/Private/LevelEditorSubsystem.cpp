// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelEditorSubsystem.h"
#include "EditorActorFolders.h"

#include "Editor.h"
#include "Editor/UnrealEdEngine.h"
#include "EditorScriptingHelpers.h"
#include "Elements/Framework/TypedElementSelectionSet.h"
#include "Engine/Level.h"
#include "Engine/MapBuildDataRegistry.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "IAssetViewport.h"
#include "LevelEditor.h"
#include "LevelEditorMenuContext.h"
#include "Modules/ModuleManager.h"
#include "SLevelViewport.h"
#include "Subsystems/UnrealEditorSubsystem.h"
#include "ToolMenuDelegates.h"
#include "ToolMenus.h"
#include "UnrealEdGlobals.h"
#include "EditorModeManager.h"
#include "Styling/SlateIconFinder.h"
#include "Subsystems/ActorEditorContextSubsystem.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "LevelInstance/LevelInstanceInterface.h"
#include "ClassIconFinder.h"
#include "LightingBuildOptions.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "LevelEditorInternalTools.h"
#include "EditorState/EditorStateSubsystem.h"
#include "LevelEditorCameraEditorState.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "UObject/ObjectKey.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LevelEditorSubsystem)

DEFINE_LOG_CATEGORY_STATIC(LevelEditorSubsystem, Log, All);

#define LOCTEXT_NAMESPACE "LevelEditorSubsystem"

namespace UE::LevelEditor::Private
{
	FString JoinPackageNames(const TArray<UPackage*>& Packages)
	{
		constexpr int32 MaxListedPackages = 10;
		TArray<FString> PackageNames;
		for (int32 Index = 0; Index < FMath::Min(Packages.Num(), MaxListedPackages); ++Index)
		{
			PackageNames.Add(Packages[Index]->GetName());
		}
		if (Packages.Num() > MaxListedPackages)
		{
			PackageNames.Add(FString::Printf(TEXT("and %d more"), Packages.Num() - MaxListedPackages));
		}
		return FString::Join(PackageNames, TEXT(", "));
	}

	/**
	 * Packages of worlds outside the open level that stay loaded through a map transition, following UEditorEngine::Map_Load:
	 * it doesn't unload newly created worlds, UPackageTools::UnloadPackages skips worlds whose own package is dirty, and a
	 * world that stays loaded keeps its actors and their packages. Keyed by FObjectKey because saving can garbage collect.
	 */
	TSet<FObjectKey> GetPackagesSurvivingMapChange(const UWorld& EditorWorld)
	{
		TSet<FObjectKey> SurvivingPackages;
		for (TObjectIterator<UWorld> WorldIt; WorldIt; ++WorldIt)
		{
			UWorld* World = *WorldIt;
			if (!IsValid(World) || !World->PersistentLevel || EditorWorld.GetLevels().Contains(World->PersistentLevel))
			{
				continue;
			}

			UPackage* WorldPackage = World->GetPackage();
			if (!WorldPackage->IsDirty() && !WorldPackage->HasAnyPackageFlags(PKG_NewlyCreated))
			{
				continue;
			}

			SurvivingPackages.Add(WorldPackage);
			if (World->PersistentLevel->MapBuildData)
			{
				SurvivingPackages.Add(World->PersistentLevel->MapBuildData->GetPackage());
			}
			for (UPackage* ExternalPackage : World->PersistentLevel->GetLoadedExternalObjectPackages())
			{
				SurvivingPackages.Add(ExternalPackage);
			}
		}
		return SurvivingPackages;
	}

	/** Dirty packages of the open level that ListedPackages doesn't include. */
	TArray<UPackage*> GetUnlistedDirtyOpenLevelPackages(const UWorld& EditorWorld, const TArray<UPackage*>& ListedPackages)
	{
		TArray<UPackage*> UnlistedPackages;
		auto AddIfUnlistedDirty = [&UnlistedPackages, &ListedPackages](UPackage* Package)
		{
			// Like GetDirtyWorldPackages, skip actor packages that were never saved and are empty again: nothing in them is lost.
			const bool bIsEmptyNewPackage = Package->HasAnyPackageFlags(PKG_NewlyCreated) && UPackage::IsEmptyPackage(Package);
			if (Package->IsDirty() && !bIsEmptyNewPackage && !ListedPackages.Contains(Package))
			{
				UnlistedPackages.AddUnique(Package);
			}
		};

		for (const ULevel* Level : EditorWorld.GetLevels())
		{
			if (!Level)
			{
				continue;
			}

			AddIfUnlistedDirty(Level->GetPackage());
			if (Level->MapBuildData)
			{
				AddIfUnlistedDirty(Level->MapBuildData->GetPackage());
			}
			for (UPackage* ExternalPackage : Level->GetLoadedExternalObjectPackages())
			{
				AddIfUnlistedDirty(ExternalPackage);
			}
		}
		return UnlistedPackages;
	}

	/** Raises a script error for script callers; RaiseScriptError does nothing without a script frame, so native callers get a log instead. */
	void ReportLoadLevelError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			UE_LOGF(LevelEditorSubsystem, Error, "%ls", *Message);
		}
	}

	/**
	 * Applies UnsavedChangesPolicy to the unsaved level changes the map transition to ObjectPath would lose. Opening a level
	 * from the UI prompts the user with the dirty map packages first; scripts get no prompt, so the caller chooses, and the
	 * same editor code finds and saves them. Returns false, after reporting why, when the level must not be loaded.
	 */
	bool HandleUnsavedLevelChanges(const UWorld& EditorWorld, ELevelEditorUnsavedChangesPolicy UnsavedChangesPolicy, const FString& ObjectPath)
	{
		if (UnsavedChangesPolicy == ELevelEditorUnsavedChangesPolicy::Discard)
		{
			return true;
		}

		const TSet<FObjectKey> SurvivingPackages = GetPackagesSurvivingMapChange(EditorWorld);
		auto IsSurvivingPackage = [&SurvivingPackages](UPackage* Package)
		{
			return SurvivingPackages.Contains(Package);
		};

		TArray<UPackage*> DirtyWorldPackages;
		FEditorFileUtils::GetDirtyWorldPackages(DirtyWorldPackages, IsSurvivingPackage);

		// GetDirtyWorldPackages leaves out worlds outside the writable folders, like the UI prompt, which doesn't offer to
		// save them either, but the map transition still loses the changes of the open level.
		const TArray<UPackage*> UnwritablePackages = GetUnlistedDirtyOpenLevelPackages(EditorWorld, DirtyWorldPackages);

		TArray<UPackage*> AllDirtyPackages = DirtyWorldPackages;
		AllDirtyPackages.Append(UnwritablePackages);
		if (AllDirtyPackages.Num() == 0)
		{
			return true;
		}

		if (UnsavedChangesPolicy == ELevelEditorUnsavedChangesPolicy::Fail)
		{
			ReportLoadLevelError(FString::Printf(TEXT("LoadLevel: There are unsaved level changes in %s. Save them before loading a level, or load it with UnsavedChangesPolicy (unsaved_changes_policy in Python) set to Save or Discard."),
				*JoinPackageNames(AllDirtyPackages)));
			return false;
		}

		// Checked before saving anything, so a wrong path doesn't save and check out the current level for nothing. Map_Load
		// also opens a world that only exists in memory.
		const FString PackageName = FPackageName::ObjectPathToPackageName(ObjectPath);
		FString TargetFilename;
		const bool bIsMapOnDisk = FPackageName::DoesPackageExist(PackageName, &TargetFilename)
			&& FPaths::GetExtension(TargetFilename, /*bIncludeDot*/ true) == FPackageName::GetMapPackageExtension();
		UPackage* TargetPackage = FindPackage(nullptr, *PackageName);
		if (!bIsMapOnDisk && !(TargetPackage && UWorld::FindWorldInPackage(TargetPackage)))
		{
			ReportLoadLevelError(FString::Printf(TEXT("LoadLevel: %s isn't an existing level, so the unsaved level changes weren't saved."), *PackageName));
			return false;
		}

		// Saving a level that was never saved would need a Save As dialog, which scripts can't answer.
		TArray<UPackage*> UntitledPackages = AllDirtyPackages.FilterByPredicate([](const UPackage* Package)
		{
			return FPackageName::IsTempPackage(Package->GetName());
		});
		if (UntitledPackages.Num() > 0)
		{
			ReportLoadLevelError(FString::Printf(TEXT("LoadLevel: The unsaved level changes in %s can't be saved because the level was never saved. Save it with EditorLoadingAndSavingUtils.save_map first, or load the level with UnsavedChangesPolicy (unsaved_changes_policy in Python) set to Discard."),
				*JoinPackageNames(UntitledPackages)));
			return false;
		}

		if (UnwritablePackages.Num() > 0)
		{
			ReportLoadLevelError(FString::Printf(TEXT("LoadLevel: The unsaved level changes in %s can't be saved because their folder isn't writable. Load the level with UnsavedChangesPolicy (unsaved_changes_policy in Python) set to Discard to lose them."),
				*JoinPackageNames(UnwritablePackages)));
			return false;
		}

		FEditorFileUtils::SaveDirtyPackages(/*bPromptUserToSave*/ false, /*bSaveMapPackages*/ true, /*bSaveContentPackages*/ false,
			/*bFastSave*/ false, /*bNotifyNoPackagesSaved*/ false, /*bCanBeDeclined*/ true, /*bOutPackagesNeededSaving*/ nullptr, IsSurvivingPackage);

		// SaveDirtyPackages only reports a cancelled prompt, not packages that failed to save, and saving can garbage collect
		// deleted actor packages, so look up what is still dirty instead of reusing the list above.
		TArray<UPackage*> UnsavedWorldPackages;
		FEditorFileUtils::GetDirtyWorldPackages(UnsavedWorldPackages, IsSurvivingPackage);
		if (UnsavedWorldPackages.Num() > 0)
		{
			ReportLoadLevelError(FString::Printf(TEXT("LoadLevel: Failed to save the level changes in %s, so the level wasn't loaded. Other changes may have been saved."),
				*JoinPackageNames(UnsavedWorldPackages)));
			return false;
		}
		return true;
	}
}

void ULevelEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UActorEditorContextSubsystem>();

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateUObject(this, &ULevelEditorSubsystem::ExtendQuickActionMenu));
	UActorEditorContextSubsystem::Get()->RegisterClient(this);
	FWorldDelegates::LevelAddedToWorld.AddUObject(this, &ULevelEditorSubsystem::OnLevelAddedOrRemoved);
	FWorldDelegates::LevelRemovedFromWorld.AddUObject(this, &ULevelEditorSubsystem::OnLevelAddedOrRemoved);
	FWorldDelegates::OnCurrentLevelChanged.AddUObject(this, &ULevelEditorSubsystem::OnCurrentLevelChanged);

	FEditorDelegates::PreSaveWorldWithContext.AddUObject(this, &ULevelEditorSubsystem::HandleOnPreSaveWorldWithContext);
	FEditorDelegates::PostSaveWorldWithContext.AddUObject(this, &ULevelEditorSubsystem::HandleOnPostSaveWorldWithContext);

	FEditorDelegates::OnEditorCameraMoved.AddUObject(this, &ULevelEditorSubsystem::HandleOnEditorCameraMoved);

	FEditorDelegates::MapChange.AddUObject(this, &ULevelEditorSubsystem::HandleOnMapChanged);
	FEditorDelegates::OnMapOpened.AddUObject(this, &ULevelEditorSubsystem::HandleOnMapOpened);

	Collection.InitializeDependency<UEditorStateSubsystem>();
	UEditorStateSubsystem::RegisterEditorStateType<ULevelEditorCameraEditorState>();
}

void ULevelEditorSubsystem::Deinitialize()
{
	UActorEditorContextSubsystem::Get()->UnregisterClient(this);
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	FWorldDelegates::LevelRemovedFromWorld.RemoveAll(this);
	FWorldDelegates::OnCurrentLevelChanged.RemoveAll(this);
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);

	FEditorDelegates::PreSaveWorldWithContext.RemoveAll(this);
	FEditorDelegates::PostSaveWorldWithContext.RemoveAll(this);

	FEditorDelegates::OnEditorCameraMoved.RemoveAll(this);

	FEditorDelegates::MapChange.RemoveAll(this);
	FEditorDelegates::OnMapOpened.RemoveAll(this);

	UEditorStateSubsystem::UnregisterEditorStateType<ULevelEditorCameraEditorState>();
}

void ULevelEditorSubsystem::ExtendQuickActionMenu()
{
	FToolMenuOwnerScoped MenuOwner(this);
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.InViewportPanel");
	{
		FToolMenuSection& Section = Menu->FindOrAddSection("QuickActions");
		FToolMenuEntry& Entry = Section.AddDynamicEntry("LevelActors", FNewToolMenuSectionDelegate::CreateLambda([this](FToolMenuSection& InSection)
			{
				UQuickActionMenuContext* Context = InSection.FindContext<UQuickActionMenuContext>();
				if (Context && Context->CurrentSelection && Context->CurrentSelection->GetElementList()->Num() == 1)
				{
				
					FToolUIAction PilotActorAction;
					PilotActorAction.ExecuteAction = FToolMenuExecuteAction::CreateUObject(this, &ULevelEditorSubsystem::PilotLevelActor);
					FToolMenuEntry& PilotActorEntry = InSection.AddEntry(FToolMenuEntry::InitToolBarButton(
						"PilotActor",
						PilotActorAction,
						LOCTEXT("PilotSelectedActor", "Pilot Selected Actor"),
						LOCTEXT("PilotSelectedActorToolTip", "Move the selected actor around using the viewport controls, and bind the viewport to the actor's location and orientation."),
						FSlateIcon(FAppStyle::Get().GetStyleSetName(), "LevelViewport.PilotSelectedActor")
					));
				//	LevelEditorSubsystem.AddKeybindFromCommand(FLightEditingCommands::Get().SwapLightType);
				}
			}));
	}

}

void ULevelEditorSubsystem::PilotLevelActor(const FToolMenuContext& InContext)
{
	UQuickActionMenuContext* QuickMenuContext = InContext.FindContext<UQuickActionMenuContext>();
	AActor* SelectedActor = QuickMenuContext->CurrentSelection->GetTopSelectedObject<AActor>();
	PilotLevelActor(SelectedActor);
}

void ULevelEditorSubsystem::PilotLevelActor(AActor* ActorToPilot, FName ViewportConfigKey) 
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		FLevelEditorViewportClient& LevelViewportClient = LevelViewport->GetLevelViewportClient();

		LevelViewportClient.SetActorLock(ActorToPilot);
		if (LevelViewportClient.IsPerspective() && LevelViewportClient.GetActiveActorLock().IsValid())
		{
			LevelViewportClient.MoveCameraToLockedActor();
		}
	}
}

void ULevelEditorSubsystem::EjectPilotLevelActor(FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		FLevelEditorViewportClient& LevelViewportClient = LevelViewport->GetLevelViewportClient();

		if (AActor* LockedActor = LevelViewportClient.GetActiveActorLock().Get())
		{
			//// Check to see if the locked actor was previously overriding the camera settings
			//if (CanGetCameraInformationFromActor(LockedActor))
			//{
			//	// Reset the settings
			//	LevelViewportClient.ViewFOV = LevelViewportClient.FOVAngle;
			//}

			LevelViewportClient.SetActorLock(nullptr);

			// remove roll and pitch from camera when unbinding from actors
			GEditor->RemovePerspectiveViewRotation(true, true, false);
		}
	}
}

AActor* ULevelEditorSubsystem::GetPilotLevelActor(FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (!LevelViewport.IsValid())
	{
		return nullptr;
	}
	
	FLevelEditorViewportClient& LevelViewportClient = LevelViewport->GetLevelViewportClient();
	if (AActor* CinematicActorLock = LevelViewportClient.GetCinematicActorLock().GetLockedActor())
	{
		return CinematicActorLock;
	}
	return LevelViewportClient.GetActiveActorLock().Get();
}

void ULevelEditorSubsystem::SetExactCameraView(bool bExactCameraView, FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (!LevelViewport.IsValid())
	{
		return;
	}

	FLevelEditorViewportClient& LevelViewportClient = LevelViewport->GetLevelViewportClient();
	LevelViewportClient.bLockedCameraView = bExactCameraView;
}

bool ULevelEditorSubsystem::GetExactCameraView(FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (!LevelViewport.IsValid())
	{
		return false;
	}

	FLevelEditorViewportClient& LevelViewportClient = LevelViewport->GetLevelViewportClient();
	return LevelViewportClient.bLockedCameraView;
}

void ULevelEditorSubsystem::EditorPlaySimulate()
{
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");

	TSharedPtr<IAssetViewport> ActiveLevelViewport = LevelEditorModule ? LevelEditorModule->GetFirstActiveViewport() : nullptr;
	if (ActiveLevelViewport.IsValid() && GUnrealEd)
	{
		FRequestPlaySessionParams SessionParams;
		SessionParams.WorldType = EPlaySessionWorldType::SimulateInEditor;
		SessionParams.DestinationSlateViewport = ActiveLevelViewport;

		GUnrealEd->RequestPlaySession(SessionParams);
	}
}

void ULevelEditorSubsystem::EditorInvalidateViewports()
{
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");

	TSharedPtr<SLevelViewport> ActiveLevelViewport = LevelEditorModule ? LevelEditorModule->GetFirstActiveLevelViewport() : nullptr;
	if (ActiveLevelViewport.IsValid())
	{
		FLevelEditorViewportClient& LevelViewportClient = ActiveLevelViewport->GetLevelViewportClient();
		LevelViewportClient.Invalidate();
	}
}

void ULevelEditorSubsystem::EditorSetViewportRealtime(bool bInRealtime, FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		FLevelEditorViewportClient& LevelViewportClient = LevelViewport->GetLevelViewportClient();

		FText RealTimeOverrideSystemName = LOCTEXT("LevelEditorSubsystemRealtimeOverride", "Level Editor Subsystem Realtime Override");

		if (bInRealtime)
		{
			LevelViewportClient.RemoveRealtimeOverride(RealTimeOverrideSystemName);
		}
		else
		{
			LevelViewportClient.AddRealtimeOverride(false, RealTimeOverrideSystemName);
		}
	}
}

void ULevelEditorSubsystem::EditorSetGameView(bool bGameView, FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		if (LevelViewport->IsInGameView() != bGameView)
		{
			LevelViewport->ToggleGameView();
		}
	}
}

bool ULevelEditorSubsystem::EditorGetGameView(FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		return LevelViewport->IsInGameView();
	}
	return false;
}

void ULevelEditorSubsystem::EditorRequestBeginPlay()
{
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");

	TSharedPtr<IAssetViewport> ActiveLevelViewport = LevelEditorModule ? LevelEditorModule->GetFirstActiveViewport() : nullptr;
	if (ActiveLevelViewport.IsValid() && GUnrealEd)
	{
		FRequestPlaySessionParams SessionParams;
		SessionParams.WorldType = EPlaySessionWorldType::PlayInEditor;
		SessionParams.DestinationSlateViewport = ActiveLevelViewport;

		GUnrealEd->RequestPlaySession(SessionParams);
	}
}

ULevelEditorPlaySettings* ULevelEditorSubsystem::GetPlaySettings() const
{
	return DuplicateObject(GetDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
}

void ULevelEditorSubsystem::EditorRequestBeginPlayWithSettings(ULevelEditorPlaySettings* Settings)
{
	if (!Settings)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("EditorRequestBeginPlayWithSettings: Settings must not be None."));
		return;
	}

	// Python clamps the client count when it is set through set_editor_property, but not when the change notify is turned off.
	int32 NumClients = 0;
	Settings->GetPlayNumberOfClients(NumClients);
	if (NumClients < 1 || NumClients >= MAX_PIE_INSTANCES)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("EditorRequestBeginPlayWithSettings: PlayNumberOfClients must be between 1 and %d, got %d."), MAX_PIE_INSTANCES - 1, NumClients));
		return;
	}

	// GetServerPort returns false when the settings don't use the port, such as standalone in separate processes.
	uint16 ServerPort = 0;
	if (Settings->GetServerPort(ServerPort) && ServerPort < 1)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("EditorRequestBeginPlayWithSettings: ServerPort must be between 1 and 65535, got 0."));
		return;
	}

	if (!GUnrealEd)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("EditorRequestBeginPlayWithSettings: Play In Editor is not available without the level editor."));
		return;
	}

	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");

	TSharedPtr<IAssetViewport> ActiveLevelViewport = LevelEditorModule ? LevelEditorModule->GetFirstActiveViewport() : nullptr;
	if (!ActiveLevelViewport.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("EditorRequestBeginPlayWithSettings: There is no active level viewport to play in."));
		return;
	}

	// RequestPlaySession duplicates the settings, so later changes to them don't affect this session.
	FRequestPlaySessionParams SessionParams;
	SessionParams.WorldType = EPlaySessionWorldType::PlayInEditor;
	SessionParams.DestinationSlateViewport = ActiveLevelViewport;
	SessionParams.EditorPlaySettings = Settings;

	GUnrealEd->RequestPlaySession(SessionParams);
}

void ULevelEditorSubsystem::EditorRequestEndPlay()
{
	if (GUnrealEd)
	{
		GUnrealEd->RequestEndPlayMap();
	}
}

bool ULevelEditorSubsystem::IsInPlayInEditor() const
{
	return GUnrealEd && GUnrealEd->IsPlayingSessionInEditor();
}

bool ULevelEditorSubsystem::IsDedicatedServerProcessReady() const
{
	if (!GUnrealEd->HasDedicatedServerProcess())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("IsDedicatedServerProcessReady: No dedicated server process was launched."));
		return false;
	}

	const bool bIsReady = GUnrealEd->IsDedicatedServerProcessReady();
	if (GUnrealEd->IsDedicatedServerProcessRunning())
	{
		return bIsReady;
	}

	FString Error(TEXT("IsDedicatedServerProcessReady: The dedicated server process has exited."));
	const FString LogFilename = GUnrealEd->GetDedicatedServerProcessLogFilename();
	if (!LogFilename.IsEmpty())
	{
		Error += FString::Printf(TEXT(" Its log file is %s"), *LogFilename);
	}
	UKismetSystemLibrary::RaiseScriptError(Error);
	return false;
}

FString ULevelEditorSubsystem::GetDedicatedServerProcessLogFilename() const
{
	if (!GUnrealEd->HasDedicatedServerProcess())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetDedicatedServerProcessLogFilename: No dedicated server process was launched."));
		return FString();
	}
	return GUnrealEd->GetDedicatedServerProcessLogFilename();
}

TArray<FName> ULevelEditorSubsystem::GetViewportConfigKeys()
{
	TArray<FName> ViewportConfigKeys;
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");

	TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule ? LevelEditorModule->GetFirstLevelEditor() : nullptr;
	if (LevelEditor.IsValid())
	{
		for (TSharedPtr<SLevelViewport> LevelViewport : LevelEditor->GetViewports())
		{
			if (LevelViewport.IsValid())
			{
				ViewportConfigKeys.Add(LevelViewport->GetConfigKey());
			}
		}
	}

	return ViewportConfigKeys;
}

FName ULevelEditorSubsystem::GetActiveViewportConfigKey()
{
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");

	TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule ? LevelEditorModule->GetFirstLevelEditor() : nullptr;
	if (LevelEditor.IsValid())
	{
		TSharedPtr<SLevelViewport> ActiveLevelViewport = LevelEditor->GetActiveViewportInterface();
		if (ActiveLevelViewport.IsValid())
		{
			return ActiveLevelViewport->GetConfigKey();
		}
	}
	return NAME_None;
}

void ULevelEditorSubsystem::SetAllowsCinematicControl(bool bAllow, FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		return LevelViewport->SetAllowsCinematicControl(bAllow);
	}
}

bool ULevelEditorSubsystem::GetAllowsCinematicControl(FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		return LevelViewport->GetAllowsCinematicControl();
	}
	return false;
}

bool ULevelEditorSubsystem::GetLevelViewportCameraInfo(FVector& CameraLocation, FRotator& CameraRotation, FName ViewportConfigKey)
{
	CameraLocation = FVector::ZeroVector;
	CameraRotation = FRotator::ZeroRotator;
	
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		FLevelEditorViewportClient* LevelVC = &LevelViewport->GetLevelViewportClient();
		if (LevelVC)
		{
			CameraLocation = LevelVC->GetViewLocation();
			CameraRotation = LevelVC->GetViewRotation();
			return true;
		}
	}
	return false;
}

void ULevelEditorSubsystem::SetLevelViewportCameraInfo(FVector CameraLocation, FRotator CameraRotation, FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		FLevelEditorViewportClient* LevelVC = &LevelViewport->GetLevelViewportClient();
		if (LevelVC)
		{
			LevelVC->SetViewLocationForOrbiting(CameraLocation);
			LevelVC->SetViewLocation(CameraLocation);
			LevelVC->SetViewRotation(CameraRotation);
		}
	}
}

bool ULevelEditorSubsystem::GetLevelViewportFOV(float& FOV, FName ViewportConfigKey)
{
	FOV = 0.f;
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		FLevelEditorViewportClient* LevelVC = &LevelViewport->GetLevelViewportClient();
		if (LevelVC)
		{
			FOV = LevelVC->ViewFOV;
			return true;
		}
	}
	
	return false;
}

void ULevelEditorSubsystem::SetLevelViewportFOV(float FOV, FName ViewportConfigKey)
{
	TSharedPtr<SLevelViewport> LevelViewport = InternalEditorLevelLibrary::GetLevelViewport(ViewportConfigKey);
	if (LevelViewport.IsValid())
	{
		FLevelEditorViewportClient* LevelVC = &LevelViewport->GetLevelViewportClient();
		if (LevelVC)
		{
			LevelVC->ViewFOV = FMath::Clamp(FOV, 5.f, 170.f);
		}
	}
}

/**
 *
 * Editor Scripting | Level
 *
 **/

bool ULevelEditorSubsystem::NewLevel(const FString& AssetPath, bool bIsPartitionedWorld)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return false;
	}

	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();

	if (!UnrealEditorSubsystem)
	{
		return false;
	}

	FString FailureReason;
	FString ObjectPath = EditorScriptingHelpers::ConvertAnyPathToObjectPath(AssetPath, FailureReason);
	if (ObjectPath.IsEmpty())
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevel. Failed to create the level. %ls", *FailureReason);
		return false;
	}

	if (!EditorScriptingHelpers::IsAValidPathForCreateNewAsset(ObjectPath, FailureReason))
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevel. Failed to validate the destination. %ls", *FailureReason);
		return false;
	}

	if (FPackageName::DoesPackageExist(ObjectPath))
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevel. Failed to validate the destination '%ls'. There's alreay an asset at the destination.", *ObjectPath);
		return false;
	}

	UWorld* World = GEditor->NewMap(bIsPartitionedWorld);
	if (!World)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevel. Failed to create the new level.");
		return false;
	}

	FString DestinationLongPackagePath = FPackageName::ObjectPathToPackageName(ObjectPath);
	if (!UEditorLoadingAndSavingUtils::SaveMap(World, DestinationLongPackagePath))
	{
		UE_LOGF(LevelEditorSubsystem, Warning, "NewLevel. Failed to save the new level.");
		return false;
	}

	return true;
}

bool ULevelEditorSubsystem::NewLevelFromTemplate(const FString& AssetPath, const FString& TemplateAssetPath)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return false;
	}

	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();

	if (!UnrealEditorSubsystem)
	{
		return false;
	}

	FString FailureReason;
	FString ObjectPath = EditorScriptingHelpers::ConvertAnyPathToObjectPath(AssetPath, FailureReason);
	if (ObjectPath.IsEmpty())
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevelFromTemplate. Failed to create the level. %ls", *FailureReason);
		return false;
	}

	if (!EditorScriptingHelpers::IsAValidPathForCreateNewAsset(ObjectPath, FailureReason))
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevelFromTemplate. Failed to validate the destination. %ls", *FailureReason);
		return false;
	}

	// DuplicateAsset does it, but failed with a Modal
	if (FPackageName::DoesPackageExist(ObjectPath))
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevelFromTemplate. Failed to validate the destination '%ls'. There's alreay an asset at the destination.", *ObjectPath);
		return false;
	}

	FString TemplateObjectPath = EditorScriptingHelpers::ConvertAnyPathToObjectPath(TemplateAssetPath, FailureReason);
	if (TemplateObjectPath.IsEmpty())
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevelFromTemplate. Failed to create the level. %ls", *FailureReason);
		return false;
	}

	const bool bLoadAsTemplate = true;
	// Load the template map file - passes LoadAsTemplate==true making the
	// level load into an untitled package that won't save over the template
	if (!FEditorFileUtils::LoadMap(*TemplateObjectPath, bLoadAsTemplate))
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevelFromTemplate. Failed to create the new level from template.");
		return false;
	}

	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevelFromTemplate. Failed to find the new created world.");
		return false;
	}

	FString DestinationLongPackagePath = FPackageName::ObjectPathToPackageName(ObjectPath);
	if (!UEditorLoadingAndSavingUtils::SaveMap(World, DestinationLongPackagePath))
	{
		UE_LOGF(LevelEditorSubsystem, Error, "NewLevelFromTemplate. Failed to save the new level.");
		return false;
	}

	return true;
}

bool ULevelEditorSubsystem::LoadLevel(const FString& AssetPath, ELevelEditorUnsavedChangesPolicy UnsavedChangesPolicy)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return false;
	}

	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();

	if (!UnrealEditorSubsystem)
	{
		return false;
	}

	FString FailureReason;
	FString ObjectPath = EditorScriptingHelpers::ConvertAnyPathToObjectPath(AssetPath, FailureReason);
	if (ObjectPath.IsEmpty())
	{
		UE_LOGF(LevelEditorSubsystem, Error, "LoadLevel. Failed to load level: %ls", *FailureReason);
		return false;
	}

	// LoadMap refuses it too, but only after the unsaved level changes are saved, and with a dialog that scripts don't see
	FText LoadedMapErrorMessage;
	if (!FEditorFileUtils::CanOpenLoadedMap(FPackageName::ObjectPathToPackageName(ObjectPath), LoadedMapErrorMessage))
	{
		UE::LevelEditor::Private::ReportLoadLevelError(FString::Printf(TEXT("LoadLevel: %s"), *LoadedMapErrorMessage.ToString()));
		return false;
	}

	const UWorld* EditorWorld = UnrealEditorSubsystem->GetEditorWorld();
	if (EditorWorld && !UE::LevelEditor::Private::HandleUnsavedLevelChanges(*EditorWorld, UnsavedChangesPolicy, ObjectPath))
	{
		return false;
	}

	return UEditorLoadingAndSavingUtils::LoadMap(ObjectPath) != nullptr;
}

bool ULevelEditorSubsystem::SaveCurrentLevel()
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return false;
	}

	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();

	if (!UnrealEditorSubsystem)
	{
		return false;
	}

	UWorld* World = UnrealEditorSubsystem->GetEditorWorld();
	if (!World)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "SaveCurrentLevel. Can't save the current level because there is no world.");
		return false;
	}

	ULevel* Level = World->GetCurrentLevel();
	if (!Level)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "SaveCurrentLevel. Can't save the level because there is no current level.");
		return false;
	}

	FString Filename = FEditorFileUtils::GetFilename(Level->OwningWorld);
	if (Filename.Len() == 0)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "SaveCurrentLevel. Can't save the level because it doesn't have a filename. Use EditorLoadingAndSavingUtils.");
		return false;
	}

	TArray<UPackage*> MapPackages;
	MapPackages.Add(Level->GetOutermost());

	if (Level->MapBuildData)
	{
		MapPackages.AddUnique(Level->MapBuildData->GetOutermost());
	}

	// Checkout without a prompt
	TArray<UPackage*>* PackagesCheckedOut = nullptr;
	const bool bErrorIfAlreadyCheckedOut = false;
	FEditorFileUtils::CheckoutPackages(MapPackages, PackagesCheckedOut, bErrorIfAlreadyCheckedOut);

	return FEditorFileUtils::SaveLevel(Level);
}

bool ULevelEditorSubsystem::SaveAllDirtyLevels()
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return false;
	}

	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();

	if (!UnrealEditorSubsystem)
	{
		return false;
	}

	UWorld* World = UnrealEditorSubsystem->GetEditorWorld();
	if (!World)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "SaveAllDirtyLevels. Can't save the current level because there is no world.");
		return false;
	}

	TArray<UPackage*> DirtyMapPackages;
	TArray<ULevel*> DirtyLevels;
	for (ULevel* Level : World->GetLevels())
	{
		if (Level)
		{
			UPackage* OutermostPackage = Level->GetOutermost();
			if (OutermostPackage->IsDirty())
			{
				FString Filename = FEditorFileUtils::GetFilename(Level->OwningWorld);
				if (Filename.Len() == 0)
				{
					UE_LOGF(LevelEditorSubsystem, Warning, "SaveAllDirtyLevels. Can't save the level '%ls' because it doesn't have a filename. Use EditorLoadingAndSavingUtils.", *OutermostPackage->GetName());
					continue;
				}

				DirtyLevels.Add(Level);
				DirtyMapPackages.Add(OutermostPackage);

				if (Level->MapBuildData)
				{
					UPackage* BuiltDataPackage = Level->MapBuildData->GetOutermost();
					if (BuiltDataPackage->IsDirty() && BuiltDataPackage != OutermostPackage)
					{
						DirtyMapPackages.Add(BuiltDataPackage);
					}
				}
			}
		}
	}

	bool bAllSaved = true;
	if (DirtyMapPackages.Num() > 0)
	{
		// Checkout without a prompt
		TArray<UPackage*>* PackagesCheckedOut = nullptr;
		const bool bErrorIfAlreadyCheckedOut = false;
		FEditorFileUtils::CheckoutPackages(DirtyMapPackages, PackagesCheckedOut, bErrorIfAlreadyCheckedOut);

		for (ULevel* Level : DirtyLevels)
		{
			bool bSaved = FEditorFileUtils::SaveLevel(Level);
			if (!bSaved)
			{
				UE_LOGF(LevelEditorSubsystem, Warning, "SaveAllDirtyLevels. Can't save the level '%ls'.", *World->GetOutermost()->GetName());
				bAllSaved = false;
			}
		}
	}
	else
	{
		UE_LOGF(LevelEditorSubsystem, Log, "SaveAllDirtyLevels. There is no dirty level.");
	}

	return bAllSaved;
}

bool ULevelEditorSubsystem::SetCurrentLevelByName(FName LevelName)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return false;
	}

	if (LevelName == NAME_None)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "SetCurrentLevel. LevelName is invalid.");
		return false;
	}

	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();

	if (!UnrealEditorSubsystem)
	{
		return false;
	}

	UWorld* World = UnrealEditorSubsystem->GetEditorWorld();
	if (!World)
	{
		UE_LOGF(LevelEditorSubsystem, Warning, "SetCurrentLevel. Can't set the current level because there is no world.");
		return false;
	}

	bool bLevelFound = false;
	const TArray<ULevel*>& AllLevels = World->GetLevels();
	if (AllLevels.Num() > 0)
	{
		FString LevelNameStr = LevelName.ToString();
		for (ULevel* Level : AllLevels)
		{
			if (FPackageName::GetShortName(Level->GetOutermost()) == LevelNameStr)
			{
				// SetCurrentLevel return true only if the level is changed and it's not the same as the current.
				//For UEditorLevelLibrary, always return true.
				World->SetCurrentLevel(Level);
				bLevelFound = true;
				break;
			}
		}
	}

	return bLevelFound;
}

bool ULevelEditorSubsystem::DeleteActorFolder(FName FolderPath)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return false;
	}

	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();
	if (!UnrealEditorSubsystem)
	{
		return false;
	}

	UWorld* World = UnrealEditorSubsystem->GetEditorWorld();
	if (!World)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "DeleteActorFolder. Can't delete folder because there is no world.");
		return false;
	}

	FActorFolders& ActorFolders = FActorFolders::Get();
	FFolder Folder(FFolder::GetWorldRootFolder(World).GetRootObject(), FolderPath);
	if (!ActorFolders.ContainsFolder(*World, Folder))
	{
		return false;
	}

	ActorFolders.DeleteFolder(*World, Folder);
	return true;
}

ULevel* ULevelEditorSubsystem::GetCurrentLevel()
{
	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();

	if (!UnrealEditorSubsystem)
	{
		return nullptr;
	}

	UWorld* World = UnrealEditorSubsystem->GetEditorWorld();

	if (!World)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "GetCurrentLevel. Can't Get the current level because there is no world.");
		return nullptr;
	}

	return World->GetCurrentLevel();
}

UTypedElementSelectionSet* ULevelEditorSubsystem::GetSelectionSet()
{
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
	TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule ? LevelEditorModule->GetFirstLevelEditor() : nullptr;
	if (LevelEditor.IsValid())
	{
		return LevelEditor->GetMutableElementSelectionSet();
	}

	return nullptr;
}

bool ULevelEditorSubsystem::BuildLightMaps(ELightingBuildQuality Quality, bool bWithReflectionCaptures)
{
	FLightingBuildOptions LightingOptions;
	LightingOptions.QualityLevel = Quality;

	UUnrealEditorSubsystem* UnrealEditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();
	if (!UnrealEditorSubsystem)
	{
		return false;
	}

	UWorld* World = UnrealEditorSubsystem->GetEditorWorld();
	if (!World)
	{
		UE_LOGF(LevelEditorSubsystem, Error, "BuildLightMaps. Can't build the light maps of the current level because there is no world.");
		return false;
	}

	bool Success = false;

	auto BuildFailedDelegate = [&World, &Success]() {
		UE_LOGF(LevelEditorSubsystem, Error, "BuildLightMaps. Failed building lighting for %ls", *World->GetOutermost()->GetName());
		Success = false;
	};
	FDelegateHandle BuildFailedDelegateHandle = FEditorDelegates::OnLightingBuildFailed.AddLambda(BuildFailedDelegate);

	auto BuildSucceededDelegate = [&World, &Success]() {
		UE_LOGF(LevelEditorSubsystem, Log, "BuildLightMaps. Successfully built lighting for %ls", *World->GetOutermost()->GetName());
		Success = true;
	};
	FDelegateHandle BuildSucceededDelegateHandle = FEditorDelegates::OnLightingBuildSucceeded.AddLambda(BuildSucceededDelegate);

	UE_LOGF(LevelEditorSubsystem, Log, "BuildLightMaps. Start building lighting for %ls", *World->GetOutermost()->GetName());
	GEditor->BuildLighting(LightingOptions);
	while (GEditor->IsLightingBuildCurrentlyRunning())
	{
		GEditor->UpdateBuildLighting();
	}

	if (bWithReflectionCaptures)
	{
		GEditor->BuildReflectionCaptures();
	}

	FEditorDelegates::OnLightingBuildFailed.Remove(BuildFailedDelegateHandle);
	FEditorDelegates::OnLightingBuildSucceeded.Remove(BuildSucceededDelegateHandle);

	return Success;
}

FEditorModeTools* ULevelEditorSubsystem::GetLevelEditorModeManager()
{
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
	TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule ? LevelEditorModule->GetFirstLevelEditor() : nullptr;
	if (LevelEditor.IsValid() && !IsRunningCommandlet())
	{
		return &LevelEditor->GetEditorModeManager();
	}

	return nullptr;
}

// Widget used to show current level in viewport
class SCurrentLevelWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCurrentLevelWidget) {}
	SLATE_ARGUMENT(UWorld*, World)
	SLATE_END_ARGS()

	~SCurrentLevelWidget()
	{
		GEditor->GetEditorWorldContext().RemoveRef(World);
	}
	void Construct(const FArguments& InArgs)
	{
		World = (InArgs._World);
		GEditor->GetEditorWorldContext().AddRef(World);
		CommandList = MakeShareable(new FUICommandList);
				
		ChildSlot
		[
			SNew(SComboButton)
			.Cursor(EMouseCursor::Default)
			.VAlign(VAlign_Center)
			.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButton")
			.Visibility(this, &SCurrentLevelWidget::GetCurrentLevelButtonVisibility)
			.OnGetMenuContent(this, &SCurrentLevelWidget::GenerateLevelMenu)
			.ButtonContent()
			[
				// Current Level
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.Padding(0.0f, 0.0f, 2.0f, 0.0f)
				.AutoHeight()
				[
					SNew(STextBlock)
					.Visibility(this, &SCurrentLevelWidget::GetCurrentLevelTextVisibility)
					.Text(this, &SCurrentLevelWidget::GetCurrentLevelText)
				]
				// Referencing Level Instance (if any)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda([this]() { return IsEditingLevelInstanceCurrentLevel() ? EVisibility::Visible : EVisibility::Collapsed; })
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(STextBlock)
						.Text(LOCTEXT("FromBegin", "("))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(1.f, 1.f, 1.f, 1.f)
					[
						SNew(SBox)
						.WidthOverride(16.f)
						.HeightOverride(16.f)
						[
							SNew(SImage)
							.Image_Lambda([this]() { return FClassIconFinder::FindIconForActor(GetEditingLevelInstance()); })
							.ColorAndOpacity(FAppStyle::Get().GetSlateColor("Colors.AccentGreen"))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(STextBlock)
						.Text_Lambda([this]()
						{
							AActor* LevelInstance = GetEditingLevelInstance();
							return LevelInstance ? FText::FromString(LevelInstance->GetActorLabel()) : FText::GetEmpty();
						})
						.ColorAndOpacity(FAppStyle::Get().GetSlateColor("Colors.AccentGreen"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(0.f, 0.f, 4.f, 0.f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("FromEnd", ")"))
					]
				]
			]
		];
	}

private:
	AActor* GetEditingLevelInstance() const
	{
		return InternalEditorLevelLibrary::GetEditingLevelInstance(GetWorld());
	}

	bool IsEditingLevelInstanceCurrentLevel() const
	{
		return InternalEditorLevelLibrary::IsEditingLevelInstanceCurrentLevel(GetWorld());
	}

	FText GetCurrentLevelText() const
	{
		if (GetWorld() && GetWorld()->GetCurrentLevel())
		{
			// Get the level name 
			const FText ActualLevelName = FText::FromName(FPackageName::GetShortFName(GetWorld()->GetCurrentLevel()->GetOutermost()->GetFName()));
			if (GetWorld()->GetCurrentLevel() == GetWorld()->PersistentLevel)
			{
				FFormatNamedArguments Args;
				Args.Add(TEXT("ActualLevelName"), ActualLevelName);
				return FText::Format(LOCTEXT("LevelName", "{0} (Persistent)"), ActualLevelName);
			}
			return ActualLevelName;
		}
		return FText::GetEmpty();
	}
	
	bool IsVisible() const
	{
		return InternalEditorLevelLibrary::IsActorEditorContextVisible(GetWorld());
	}

	EVisibility GetCurrentLevelTextVisibility() const
	{
		return IsVisible() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
	}

	EVisibility GetCurrentLevelButtonVisibility() const
	{
		return IsVisible() ? EVisibility::Visible : EVisibility::Collapsed;
	}

	TSharedRef<SWidget> GenerateLevelMenu() const
	{
		// Get all menu extenders for this context menu from the level editor module
		FLevelEditorModule& LevelEditorModule = FModuleManager::GetModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
		TSharedRef<FUICommandList> InCommandList = CommandList.ToSharedRef();
		TSharedPtr<FExtender> MenuExtender = LevelEditorModule.AssembleExtenders(InCommandList, LevelEditorModule.GetAllLevelEditorLevelMenuExtenders());

		// Create the menu
		FMenuBuilder LevelMenuBuilder(/*bShouldCloseWindowAfterMenuSelection*/true, InCommandList, MenuExtender);
		LevelMenuBuilder.BeginSection("LevelListing", LOCTEXT("Levels", "Levels"));
		LevelMenuBuilder.EndSection();
		return LevelMenuBuilder.MakeWidget();
	}

	UWorld* GetWorld() const
	{
		return World;
	}

	TSharedPtr<FUICommandList> CommandList;
	UWorld* World;
};

bool ULevelEditorSubsystem::GetActorEditorContextDisplayInfo(UWorld* InWorld, FActorEditorContextClientDisplayInfo& OutDiplayInfo) const
{
	if (InternalEditorLevelLibrary::IsActorEditorContextVisible(InWorld))
	{
		OutDiplayInfo.Title = TEXT("Level");
		OutDiplayInfo.Brush = FSlateIconFinder::FindIconBrushForClass(UWorld::StaticClass());
		return true;
	}
	return false;
}

void ULevelEditorSubsystem::OnLevelAddedOrRemoved(ULevel* InLevel, UWorld* InWorld)
{
	if (!InWorld->IsGameWorld())
	{
		ActorEditorContextClientChanged.Broadcast(this);
	}
}

void ULevelEditorSubsystem::OnCurrentLevelChanged(ULevel* InNewLevel, ULevel* InOldLevel, UWorld* InWorld)
{
	if (!InWorld->IsGameWorld())
	{
		ActorEditorContextClientChanged.Broadcast(this);
	}
}

void ULevelEditorSubsystem::HandleOnPreSaveWorldWithContext(class UWorld* World, FObjectPreSaveContext ObjectSaveContext)
{
	OnPreSaveWorld.Broadcast(ObjectSaveContext.GetSaveFlags(), World);
}

void ULevelEditorSubsystem::HandleOnPostSaveWorldWithContext(class UWorld* World, FObjectPostSaveContext ObjectSaveContext)
{
	OnPostSaveWorld.Broadcast(ObjectSaveContext.GetSaveFlags(), World, ObjectSaveContext.SaveSucceeded());
}

void ULevelEditorSubsystem::HandleOnEditorCameraMoved(const FVector& Location, const FRotator& Rotation, ELevelViewportType ViewportType, int32 ViewIndex)
{
	OnEditorCameraMoved.Broadcast(Location, Rotation, ViewportType, ViewIndex);
}

void ULevelEditorSubsystem::HandleOnMapChanged(uint32 MapChangeFlags)
{
	OnMapChanged.Broadcast(MapChangeFlags);
}

void ULevelEditorSubsystem::HandleOnMapOpened(const FString& Filename, bool bAsTemplate)
{
	OnMapOpened.Broadcast(Filename, bAsTemplate);
}

TSharedRef<SWidget> ULevelEditorSubsystem::GetActorEditorContextWidget(UWorld* InWorld) const
{
	return SNew(SCurrentLevelWidget).World(InWorld);
}

#undef LOCTEXT_NAMESPACE
