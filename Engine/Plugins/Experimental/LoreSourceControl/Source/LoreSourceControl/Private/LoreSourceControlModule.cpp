// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlModule.h"
#include "LoreSourceControlConflictResolutionController.h"
#include "LoreSourceControlBranchHistoryController.h"
#include "LoreSourceControlBranchExplorerController.h"
#include "LoreSourceControlCVars.h"
#include "LoreSourceControlOperations.h"
#include "LoreSourceControlUtils.h"
#include "LoreSourceControlTasks.h"
#include "LoreSourceControlAPI.h"
#include "ILoreSourceControlSlateModule.h"
#include "ISourceControlModule.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Interfaces/IPluginManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/LayoutExtender.h"
#include "Features/IModularFeatures.h"
#include "Settings/EditorLoadingSavingSettings.h"
#include "Widgets/Docking/SDockTab.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeLock.h"
#include "Misc/Paths.h"
#include "Misc/PathViews.h"
#include "HAL/FileManager.h"
#include "LevelEditor.h"
#include "SourceControlHelpers.h"
#include "SourceControlProviders.h"
#include "SourceControlWindows.h"
#include "SSourceControlControls.h"

#define LOCTEXT_NAMESPACE "LoreSourceControl"

template<typename Type>
static TSharedRef<ILoreSourceControlWorker, ESPMode::ThreadSafe> CreateWorker()
{
	return MakeShareable(new Type());
}

static void BringEditorToFront()
{
	TSharedPtr<SWindow> RootWindow = FGlobalTabmanager::Get()->GetRootWindow();
	if (RootWindow.IsValid() && RootWindow->IsWindowMinimized())
	{
		RootWindow->Maximize();
	}
	if (RootWindow.IsValid())
	{
		RootWindow->HACK_ForceToFront();
	}
}

static bool IsUsingLoreSourceControl()
{
	return !IsEngineExitRequested() && ISourceControlModule::Get().GetProvider().GetName() == SourceControlProviders::GetLoreProviderName();
}

static const FName LoreSourceControlConflictResolutionTabName = FName(TEXT("LoreSourceControlConflictResolution"));
static const FName LoreSourceControlBranchHistoryTabName = FName(TEXT("LoreSourceControlBranchHistory"));
static const FName LoreSourceControlBranchExplorerTabName = FName(TEXT("LoreSourceControlBranchExplorer"));

static const TCHAR* LoreSourceControlSettingsSection = TEXT("LoreSourceControl.Settings");

void FLoreSourceControlModule::StartupModule()
{
	// Create helper classes
	LoreSourceControlProvider = MakeUnique<FLoreSourceControlProvider>();
	LoreSourceControlClientInfo = MakeUnique<FLoreSourceControlClientInfo>();
	LoreSourceControlNotification = MakeUnique<FLoreSourceControlNotification>();
	LoreSourceControlCheckoutStatusCache = MakeUnique<FLoreSourceControlCheckoutStatusCache>();
	LoreAssetsTracker = MakeShared<FLoreAssetsTracker>();
	LoreMenuExtensions = MakeUnique<FLoreSourceControlMenuExtensions>();
	LoreDrawerManager = MakeUnique<FLoreSourceControlDrawerManager>();
	if(!IsRunningCommandlet()) // LoreSourceControlFocus is only required when running with a UI.
	{
		LoreSourceControlFocus = MakeShared<FLoreSourceControlFocus>();
		LoreSourceControlFocus->Initialize();
	}
	LoreSourceControlGuidCache = MakeShared<FLoreSourceControlGuidCache>();

	// Must happen here, so integrations that apply their own values after loading this module take precedence.
	LoadSettings();

	// Register our operations
	LoreSourceControlProvider->RegisterWorker("Connect", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreConnectWorker>));
	LoreSourceControlProvider->RegisterWorker("CheckOut", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreCheckOutWorker>));
	LoreSourceControlProvider->RegisterWorker("CheckIn", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreCheckInWorker>));
	LoreSourceControlProvider->RegisterWorker("MarkForAdd", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreMarkForAddWorker>));
	LoreSourceControlProvider->RegisterWorker("Delete", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreDeleteWorker>));
	LoreSourceControlProvider->RegisterWorker("Revert", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreRevertWorker>));
	LoreSourceControlProvider->RegisterWorker("SyncPreview", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreSyncPreviewWorker>));
	LoreSourceControlProvider->RegisterWorker("Sync", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreSyncWorker>));
	LoreSourceControlProvider->RegisterWorker("UpdateStatus", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreUpdateStatusWorker>));
	LoreSourceControlProvider->RegisterWorker("Copy", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreCopyWorker>));
	LoreSourceControlProvider->RegisterWorker("GetSubmittedChangelists", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreGetSubmittedChangelistsWorker>));
	LoreSourceControlProvider->RegisterWorker("GetChangelistDetails", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreGetChangelistDetailsWorker>));
	LoreSourceControlProvider->RegisterWorker("GetChangedFiles", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreGetChangedFilesWorker>));
	LoreSourceControlProvider->RegisterWorker("GetWorkspaceRevision", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreGetWorkspaceRevisionWorker>));
	LoreSourceControlProvider->RegisterWorker("CompareRevisions", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreCompareRevisionsWorker>));
	LoreSourceControlProvider->RegisterWorker("Where", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreWhereWorker>));
	LoreSourceControlProvider->RegisterWorker("GetFileList", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreGetFileListWorker>));
	LoreSourceControlProvider->RegisterWorker("GetFile", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreGetFileWorker>));
	LoreSourceControlProvider->RegisterWorker("Clone", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreCloneWorker>));
	LoreSourceControlProvider->RegisterWorker("Prepare", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLorePrepareWorker>));
	LoreSourceControlProvider->RegisterWorker("ResolveMine", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreResolveMineWorker>));
	LoreSourceControlProvider->RegisterWorker("ResolveTheirs", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreResolveTheirsWorker>));
	LoreSourceControlProvider->RegisterWorker("Resolve", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreResolveWorker>));
	LoreSourceControlProvider->RegisterWorker("ResolveComplete", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreResolveCompleteWorker>));
	LoreSourceControlProvider->RegisterWorker("GetSnapshotFileList", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreGetSnapshotFileListWorker>));
	LoreSourceControlProvider->RegisterWorker("Restore", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreRestoreWorker>));
	LoreSourceControlProvider->RegisterWorker("Unlock", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreUnlockWorker>));
	LoreSourceControlProvider->RegisterWorker("Save", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreSaveWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchPush", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchPushWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchDelete", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchDeleteWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchRestore", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchRestoreWorker>));
	LoreSourceControlProvider->RegisterWorker("Invoke", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreInvokeWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchList", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchListWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchInfo", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchInfoWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchCreate", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchCreateWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchSwitch", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchSwitchWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchSwitchPreview", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchSwitchPreviewWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchMerge", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchMergeWorker>));
	LoreSourceControlProvider->RegisterWorker("BranchMergePreview", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreBranchMergePreviewWorker>));
	LoreSourceControlProvider->RegisterWorker("DownloadFile", FGetLoreSourceControlWorker::CreateStatic(&CreateWorker<FLoreDownloadFileWorker>));

	// Create task support
	LoreSourceControlTasks::Startup();

	// Register listener(s)
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		LevelEditorModule->OnMapChanged().AddRaw(this, &FLoreSourceControlModule::OnMapChanged);
	}

	// Register tab spawner(s)
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		LevelEditorTabManagerChangedHandle = LevelEditorModule->OnTabManagerChanged().AddLambda(
			[this, LevelEditorModule]()
			{
				TSharedPtr<FTabManager> LevelEditorTabManager = LevelEditorModule->GetLevelEditorTabManager();
				LevelEditorTabManager->RegisterTabSpawner(LoreSourceControlConflictResolutionTabName, FOnSpawnTab::CreateRaw(this, &FLoreSourceControlModule::SpawnConflictResolution))
					.SetDisplayName(LOCTEXT("Tab_ConflictResolution_DisplayName", "Conflict Resolution"))
					.SetTooltipText(LOCTEXT("Tab_ConflictResolution_ToolTip", "Opens a tab to resolve conflicts in-editor."))
					.SetAutoGenerateMenuEntry(false)
					.SetIcon(FSlateIcon(FRevisionControlStyleManager::Get().GetStyleSetName(), "RevisionControl.ConflictResolutionTab"));
				LevelEditorTabManager->RegisterTabSpawner(LoreSourceControlBranchHistoryTabName, FOnSpawnTab::CreateRaw(this, &FLoreSourceControlModule::SpawnBranchHistory))
					.SetDisplayName(LOCTEXT("Tab_BranchHistory_DisplayName", "Branch History"))
					.SetTooltipText(LOCTEXT("Tab_BranchHistory_ToolTip", "Opens a tab to switch between revisions in-editor."))
					.SetAutoGenerateMenuEntry(false)
					.SetIcon(FSlateIcon(FRevisionControlStyleManager::Get().GetStyleSetName(), "RevisionControl.BranchHistoryTab"));
			}
		);

		LevelEditorModule->OnRegisterLayoutExtensions().AddLambda(
			[this](FLayoutExtender& Extender)
			{
				Extender.ExtendLayout(FName("WorldBrowserPartitionEditor"), ELayoutExtensionPosition::After, FTabManager::FTab(LoreSourceControlConflictResolutionTabName, ETabState::ClosedTab));
				Extender.ExtendLayout(FName("WorldBrowserPartitionEditor"), ELayoutExtensionPosition::After, FTabManager::FTab(LoreSourceControlBranchHistoryTabName, ETabState::ClosedTab));
				Extender.ExtendLayout(FName("ContentBrowserTab1"), ELayoutExtensionPosition::After, FTabManager::FTab(LoreSourceControlBranchExplorerTabName, ETabState::ClosedTab));
			}
		);
	}

	// Nomad rather than level-editor-local so "Dock in Layout" can place the explorer in whichever tab manager
	// hosts the drawer - an asset editor, or a window of its own - instead of always the level editor. Sub-tab
	// managers fall back to the nomad spawner map, so the level editor layout above still resolves it.
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(LoreSourceControlBranchExplorerTabName, FOnSpawnTab::CreateRaw(this, &FLoreSourceControlModule::SpawnBranchExplorer))
		.SetDisplayName(LOCTEXT("Tab_BranchExplorer_DisplayName", "Branch Explorer"))
		.SetTooltipText(LOCTEXT("Tab_BranchExplorer_ToolTip", "Opens a tab to explorer branches"))
		.SetAutoGenerateMenuEntry(false)
		.SetIcon(FSlateIcon(FRevisionControlStyleManager::Get().GetStyleSetName(), "RevisionControl.BranchExplorerTab"));

	// Bind our source control provider to the editor
	IModularFeatures::Get().RegisterModularFeature("SourceControl", LoreSourceControlProvider.Get());

	// Instantiate controllers, which have a static lifetime
	TSharedPtr<ILoreSourceControlConflictResolutionController> ConflictResolutionController = LoreSourceControlConflictResolution::Get();
	TSharedPtr<ILoreSourceControlBranchHistoryController> BranchHistoryController = LoreSourceControlBranchHistoryController::Get();
	TSharedPtr<ILoreSourceControlBranchExplorerController> BranchExplorerController = LoreSourceControlBranchExplorerController::Get();

	// Bind SSourceControlControls to the branch history controller
	if (BranchHistoryController.IsValid())
	{
		SSourceControlControls::SetNumConflictsRemaining(
			FNumConflicts::CreateLambda(
				[]()
				{
					return IsUsingLoreSourceControl() ? FLoreSourceControlModule::Get().GetProvider().GetNumConflictsRemaining() : 0;
				}
			)
		);
		SSourceControlControls::SetNumConflictsUpcoming(
			FNumConflicts::CreateLambda(
				[]()
				{
					return IsUsingLoreSourceControl() ? FLoreSourceControlModule::Get().GetProvider().GetNumConflictsUpcoming() : 0;
				}
			)
		);
		SSourceControlControls::SetIsSyncLatestEnabled(
			FIsEnabled::CreateLambda(
				[BranchHistoryController]()
				{
					return BranchHistoryController->IsSyncLatestAllowed();
				}
			)
		);
		SSourceControlControls::SetIsCheckInChangesEnabled(
			FIsEnabled::CreateLambda(
				[BranchHistoryController]()
				{
					return BranchHistoryController->IsCheckInChangesAllowed() && !BranchHistoryController->IsRewound();
				}
			)
		);
		SSourceControlControls::SetIsRestoreAsLatestEnabled(
			FIsEnabled::CreateLambda(
				[BranchHistoryController]()
				{
					return BranchHistoryController->IsRewound();
				}
			)
		);

		SSourceControlControls::SetIsSyncLatestVisible(
			FIsVisible::CreateLambda(
				[BranchHistoryController]()
				{
					return IsUsingLoreSourceControl();
				}
			)
		);
		SSourceControlControls::SetIsCheckInChangesVisible(
			FIsVisible::CreateLambda(
				[BranchHistoryController]()
				{
					return IsUsingLoreSourceControl();
				}
			)
		);

		SSourceControlControls::SetOnSyncLatestClicked(
			FOnClicked::CreateLambda(
				[BranchHistoryController]()
				{
					return BranchHistoryController->SyncLatest();
				}
			)
		);
		SSourceControlControls::SetOnCheckInChangesClicked(
			FOnClicked::CreateLambda(
				[BranchHistoryController]()
				{
					return BranchHistoryController->CheckInChanges();
				}
			)
		);
	}

	// Register our menu extensions
	LoreMenuExtensions->RegisterMenuExtensions();

	// Register drawer manager
	LoreDrawerManager->RegisterStatusBarDrawers();

	// Log environment overrides
	const FString BackendOverride = GetBackendServerOverride();
	if (BackendOverride.Len() > 0)
	{
		UE_LOGF(LogSourceControl, Display, "Lore environment with server override '%ls'", *BackendOverride);
	}
}

void FLoreSourceControlModule::ShutdownModule()
{
	// Unregister status bar drawer
	LoreDrawerManager->UnRegisterStatusBarDrawers();

	// Unregister our menu extensions
	LoreMenuExtensions->UnregisterMenuExtensions();
	LoreMenuExtensions.Reset();

	// Unregister tab(s)
	if (FSlateApplication::IsInitialized())
	{
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(LoreSourceControlBranchExplorerTabName);

		if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
		{
			TSharedPtr<FTabManager> LevelEditorTabManager = LevelEditorModule->GetLevelEditorTabManager();
			LevelEditorTabManager->UnregisterTabSpawner(LoreSourceControlBranchHistoryTabName);
			LevelEditorTabManager->UnregisterTabSpawner(LoreSourceControlConflictResolutionTabName);

			LevelEditorModule->OnTabManagerChanged().Remove(LevelEditorTabManagerChangedHandle);
			LevelEditorTabManagerChangedHandle.Reset();
		}

		if (LoreBranchHistoryTab.IsValid())
		{
			LoreBranchHistoryTab.Pin()->RequestCloseTab();
		}

		if (LoreConflictResolutionTab.IsValid())
		{
			LoreConflictResolutionTab.Pin()->RequestCloseTab();
		}
	}

	// Unregister listener(s)
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		LevelEditorModule->OnMapChanged().RemoveAll(this);
	}

	// Shut down the provider
	LoreSourceControlProvider->Close();

	// Destroy task support
	LoreSourceControlTasks::Shutdown();

	// Unbind provider from editor
	IModularFeatures::Get().UnregisterModularFeature("SourceControl", LoreSourceControlProvider.Get());

	// Destroy the helper classes
	LoreSourceControlGuidCache.Reset();
	LoreSourceControlFocus.Reset();
	LoreAssetsTracker.Reset();
	LoreSourceControlCheckoutStatusCache.Reset();
	LoreSourceControlNotification.Reset();
	LoreSourceControlClientInfo.Reset();
	LoreSourceControlProvider.Reset();
}

void FLoreSourceControlModule::PreUnloadCallback()
{
	// Worker commands and the CheckoutStatusCache threads call into FLoreSourceControlModule::Get(), which returns null off the
	// game thread once the module manager starts unloading this module. Closing the provider here drains pending commands (and the
	// ones it issues itself to release locks and back up) and stops those threads while Get() still works.
	LoreSourceControlProvider->Close();
}

void FLoreSourceControlModule::SetAutoUndoOnFailedCheckout(bool bUse)
{
	LoreAssetsTracker->SetAutoUndoOnFailedCheckout(bUse);
}

void FLoreSourceControlModule::SetAutoBackupOnSave(bool bUse)
{
	bUseAutoBackupOnSave = bUse;
}

void FLoreSourceControlModule::SetAutoBackupOnExternalSave(bool bUse)
{
	bUseAutoBackupOnExternalSave = bUse;
}

void FLoreSourceControlModule::SetEosCredentials(const FString& InUserId, const FString& InUserName, const FString& InUserAccessToken)
{
	FScopeLock Lock(&CachedLock);

	EosUserId = InUserId;
	EosUserName = InUserName;
	EosUserAccessToken = InUserAccessToken;

	// Should be used by whatever process (such as Commandlets) spawns as a child as well.
	if (!IsRunningCommandlet())
	{
		FPlatformMisc::SetEnvironmentVar(TEXT("LORE_EOS_USER_ID"), *InUserId);
		FPlatformMisc::SetEnvironmentVar(TEXT("LORE_EOS_USER_NAME"), *InUserName);
		FPlatformMisc::SetEnvironmentVar(TEXT("LORE_EOS_USER_ACCESSTOKEN"), *InUserAccessToken);
	}
}

void FLoreSourceControlModule::SetBackendEnvironment(const FString& InBackendEnvironment)
{
	FScopeLock Lock(&CachedLock);

	// Should be either Prod, Staging or NonProd.
	BackendEnvironment = InBackendEnvironment;

	const FString EnvBackendEnvironment = FPlatformMisc::GetEnvironmentVariable(TEXT("LORE_UE_BACKEND"));
	if (!EnvBackendEnvironment.IsEmpty())
	{
		return;
	}

	// Should be used by whatever process (such as Commandlets) spawns as a child as well.
	if (!IsRunningCommandlet())
	{
		FPlatformMisc::SetEnvironmentVar(TEXT("LORE_UE_BACKEND"), *InBackendEnvironment);
	}
}

void FLoreSourceControlModule::SetBackendServer(const FString& InBackendServer)
{
	FScopeLock Lock(&CachedLock);

	BackendServer = InBackendServer;
}

void FLoreSourceControlModule::SetCompatibilityVersion(const FString& InCompatibilityVersion)
{
	FScopeLock Lock(&CachedLock);

	CompatibilityVersion = InCompatibilityVersion;
}

bool FLoreSourceControlModule::GetAutoCheckout()
{
	return GetDefault<UEditorLoadingSavingSettings>()->GetAutomaticallyCheckoutOnAssetModification();
}

bool FLoreSourceControlModule::GetAutoUndoOnFailedCheckout()
{
	return LoreAssetsTracker->GetAutoUndoOnFailedCheckout();
}

bool FLoreSourceControlModule::GetAutoBackupOnSave()
{
	return bUseAutoBackupOnSave;
}

bool FLoreSourceControlModule::GetAutoBackupOnExternalSave()
{
	return bUseAutoBackupOnSave && bUseAutoBackupOnExternalSave;
}

void FLoreSourceControlModule::LoadSettings()
{
	if (!IsRunningCommandlet())
	{
		bool bAutoUndo = true;
		GConfig->GetBool(LoreSourceControlSettingsSection, TEXT("bAutoUndoOnFailedCheckout"), bAutoUndo, GEditorPerProjectIni);
		SetAutoUndoOnFailedCheckout(bAutoUndo);

		bool bAutoBackup = true;
		GConfig->GetBool(LoreSourceControlSettingsSection, TEXT("bAutoBackupOnSave"), bAutoBackup, GEditorPerProjectIni);
		SetAutoBackupOnSave(bAutoBackup);

		bool bAutoBackupOnExternalSave = true;
		GConfig->GetBool(LoreSourceControlSettingsSection, TEXT("bAutoBackupOnExternalSave"), bAutoBackupOnExternalSave, GEditorPerProjectIni);
		SetAutoBackupOnExternalSave(bAutoBackupOnExternalSave);
	}
}

void FLoreSourceControlModule::SaveSetting(FName PropertyName, bool bValue)
{
	if (ConfigurationSettingChangedDelegate.IsBound())
	{
		ConfigurationSettingChangedDelegate.Broadcast(PropertyName, bValue);
	}
	else if (PropertyName == TEXT("bAutomaticallyCheckoutOnAssetModificationValkyrieOverride"))
	{
		const FString ConfigKey = FString(TEXT("bAutomaticallyCheckoutOnAssetModification"));
		GConfig->SetBool(LoreSourceControlSettingsSection, *ConfigKey, bValue, GEditorPerProjectIni);
	}
	else
	{
		const FString ConfigKey = PropertyName.ToString();
		GConfig->SetBool(LoreSourceControlSettingsSection, *ConfigKey, bValue, GEditorPerProjectIni);
	}
}

void FLoreSourceControlModule::RequestConflictResolutionPanelFocus()
{
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		LevelEditorModule->GetLevelEditorTabManager()->TryInvokeTab(FTabId(LoreSourceControlConflictResolutionTabName));
	}
}

void FLoreSourceControlModule::RequestBranchHistoryPanelFocus()
{
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		LevelEditorModule->GetLevelEditorTabManager()->TryInvokeTab(FTabId(LoreSourceControlBranchHistoryTabName));
	}
}

void FLoreSourceControlModule::RequestBranchExplorerDrawerPanelFocus()
{
	LoreDrawerManager->ToggleBranchExplorerDrawer();
}

void FLoreSourceControlModule::RequestBranchExplorerDockedPanelFocus()
{
	// Dock into whichever tab manager hosts the drawer being docked, matching the content browser, rather than
	// pulling the tab back to the level editor from wherever the user invoked it.
	if (const TSharedPtr<FTabManager> TabManager = LoreDrawerManager->GetTabManagerForOpenDrawer())
	{
		TabManager->TryInvokeTab(FTabId(LoreSourceControlBranchExplorerTabName));
	}
}

FLoreConfigurationSettingChangedEvent& FLoreSourceControlModule::OnConfigurationSettingChanged()
{
	return ConfigurationSettingChangedDelegate;
}

FLoreVersionCompatible& FLoreSourceControlModule::OnVersionCompatible()
{
	return VersionCompatibleDelegate;
}

FLoreMergeFile& FLoreSourceControlModule::OnMergeFile()
{
	return MergeFileDelegate;
}

FLoreNewSnapshotEvent& FLoreSourceControlModule::OnNewSnapshot()
{
	return NewSnapshotDelegate;
}

TSharedRef<SDockTab> FLoreSourceControlModule::SpawnConflictResolution(const FSpawnTabArgs& TabSpawnArgs)
{
	return SAssignNew(LoreConflictResolutionTab, SDockTab)
		[
			ILoreSourceControlSlateModule::Get().MakeConflictResolutionWidget(
				LoreSourceControlConflictResolution::Get()
			).ToSharedRef()
		];
}

TSharedRef<SDockTab> FLoreSourceControlModule::SpawnBranchHistory(const FSpawnTabArgs& TabSpawnArgs)
{
	return SAssignNew(LoreBranchHistoryTab, SDockTab)
		[
			ILoreSourceControlSlateModule::Get().MakeBranchHistoryWidget(
				LoreSourceControlBranchHistoryController::Get()
			).ToSharedRef()
		];
}

TSharedRef<SDockTab> FLoreSourceControlModule::SpawnBranchExplorer(const FSpawnTabArgs& TabSpawnArgs)
{
	return SAssignNew(LoreBranchExplorerTab, SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			ILoreSourceControlSlateModule::Get().MakeBranchExplorerWidget(
				LoreSourceControlBranchExplorerController::Get()
			).ToSharedRef()
		];
}

bool FLoreSourceControlModule::IsConflictResolutionActive() const
{
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		if (TSharedPtr<SDockTab> Tab = LevelEditorModule->GetLevelEditorTabManager()->FindExistingLiveTab(FTabId(LoreSourceControlConflictResolutionTabName)))
		{
			return Tab->IsActive();
		}
	}

	return false;
}

bool FLoreSourceControlModule::IsBranchHistoryActive() const
{
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		if (TSharedPtr<SDockTab> Tab = LevelEditorModule->GetLevelEditorTabManager()->FindExistingLiveTab(FTabId(LoreSourceControlBranchHistoryTabName)))
		{
			return Tab->IsActive();
		}
	}

	return false;
}

bool FLoreSourceControlModule::IsBranchExplorerActive() const
{
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		if (TSharedPtr<SDockTab> Tab = LevelEditorModule->GetLevelEditorTabManager()->FindExistingLiveTab(FTabId(LoreSourceControlBranchExplorerTabName)))
		{
			return Tab->IsActive();
		}
	}

	return false;
}

void FLoreSourceControlModule::Exec(const TCHAR* Cmd)
{
	check(IsInGameThread());

	if (FParse::Command(&Cmd, TEXT("CheckIn")))
	{
		BringEditorToFront();

		FSourceControlWindows::ChoosePackagesToCheckIn();
	}
}

void FLoreSourceControlModule::OnMapChanged(UWorld* InWorld, EMapChangeType MapChangedType)
{
	// Terminate / start long poll process.
	if (InWorld)
	{
		if (MapChangedType == EMapChangeType::NewMap || MapChangedType == EMapChangeType::LoadMap)
		{
			if (UPackage* Package = InWorld->GetPackage())
			{
				const FString PackageFileName = SourceControlHelpers::PackageFilename(Package);
				if (PackageFileName.IsEmpty())
				{
					return;
				}

				const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(PackageFileName);
				if (RepositoryRoot.IsEmpty())
				{
					return;
				}

				LoreSourceControlCheckoutStatusCache->Ensure(RepositoryRoot);
			}
		}
	}
}

FString FLoreSourceControlModule::GetLocalProjectId(const FString& InPath /* = TEXT("") */) const
{
	// FSourceControlProjectInfo carries no project identifier in this engine version, so there is nothing to look up.
	return FString();
}

FString FLoreSourceControlModule::GetEosUserId() const
{
	FScopeLock Lock(&CachedLock);

	const FString EnvironmentToken = FPlatformMisc::GetEnvironmentVariable(TEXT("LORE_EOS_USER_ID"));
	if (!EnvironmentToken.IsEmpty())
	{
		return EnvironmentToken;
	}

	return EosUserId;
}

FString FLoreSourceControlModule::GetEosUserName() const
{
	FScopeLock Lock(&CachedLock);

	const FString EnvironmentToken = FPlatformMisc::GetEnvironmentVariable(TEXT("LORE_EOS_USER_NAME"));
	if (!EnvironmentToken.IsEmpty())
	{
		return EnvironmentToken;
	}

	return EosUserName;
}

FString FLoreSourceControlModule::GetEosUserAccessToken() const
{
	FScopeLock Lock(&CachedLock);

	const FString EnvironmentToken = FPlatformMisc::GetEnvironmentVariable(TEXT("LORE_EOS_USER_ACCESSTOKEN"));
	if (!EnvironmentToken.IsEmpty())
	{
		return EnvironmentToken;
	}

	return EosUserAccessToken;
}

FString FLoreSourceControlModule::GetBackendEnvironment() const
{
	FScopeLock Lock(&CachedLock);

	const FString EnvBackendEnvironment = FPlatformMisc::GetEnvironmentVariable(TEXT("LORE_UE_BACKEND"));
	if (!EnvBackendEnvironment.IsEmpty())
	{
		return EnvBackendEnvironment;
	}

	return BackendEnvironment;
}

FString FLoreSourceControlModule::GetBackendServer() const
{
	FScopeLock Lock(&CachedLock);

	return BackendServer;
}

FString FLoreSourceControlModule::GetBackendServerOverride() const
{
	const FString EnvBackendServer = FPlatformMisc::GetEnvironmentVariable(TEXT("LORE_UE_SERVER"));
	if (!EnvBackendServer.IsEmpty())
	{
		return EnvBackendServer;
	}

	return FString();
}

FString FLoreSourceControlModule::GetCompatibilityVersion() const
{
	FScopeLock Lock(&CachedLock);

	return CompatibilityVersion;
}

IMPLEMENT_MODULE(FLoreSourceControlModule, LoreSourceControl);

#undef LOCTEXT_NAMESPACE
