// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ILoreSourceControlModule.h"
#include "LoreSourceControlFocus.h"
#include "LoreSourceControlProvider.h"
#include "LoreSourceControlClientInfo.h"
#include "LoreSourceControlCheckoutStatusCache.h"
#include "LoreSourceControlNotification.h"
#include "LoreAssetsTracker.h"
#include "LoreSourceControlMenuExtensions.h"
#include "LoreSourceControlDrawerManager.h"
#include "LoreSourceControlGuidCache.h"
#include "UnrealEdMisc.h"

class FSpawnTabArgs;

class SDockTab;
class SWidget;

class FLoreSourceControlModule : public ILoreSourceControlModule
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	virtual void PreUnloadCallback() override;

	/** ILoreSourceControlModule implementation */
	virtual void SetAutoUndoOnFailedCheckout(bool bUse) override;
	virtual void SetAutoBackupOnSave(bool bUse) override;
	virtual void SetAutoBackupOnExternalSave(bool bUse) override;
	virtual void SetEosCredentials(const FString& InUserId, const FString& InUserName, const FString& InUserAccessToken) override;
	virtual void SetBackendEnvironment(const FString& InBackendEnvironment) override;
	virtual void SetBackendServer(const FString& InBackendServer) override;
	virtual void SetCompatibilityVersion(const FString& InCompatibilityVersion) override;
	virtual void RequestConflictResolutionPanelFocus() override;
	virtual void RequestBranchHistoryPanelFocus() override;
	virtual void RequestBranchExplorerDrawerPanelFocus() override;
	virtual void RequestBranchExplorerDockedPanelFocus() override;
	virtual FLoreConfigurationSettingChangedEvent& OnConfigurationSettingChanged() override;
	virtual FLoreVersionCompatible& OnVersionCompatible() override;
	virtual FLoreMergeFile& OnMergeFile() override;
	virtual FLoreNewSnapshotEvent& OnNewSnapshot() override;

	/** Tabs */
	TSharedRef<SDockTab> SpawnConflictResolution(const FSpawnTabArgs& TabSpawnArgs);
	TSharedRef<SDockTab> SpawnBranchHistory(const FSpawnTabArgs& TabSpawnArgs);
	TSharedRef<SDockTab> SpawnBranchExplorer(const FSpawnTabArgs& TabSpawnArgs);

	bool IsConflictResolutionActive() const;
	bool IsBranchHistoryActive() const;
	bool IsBranchExplorerActive() const;

	/** Triggers */
	void Exec(const TCHAR* Cmd);

	/** Access the local project id for the project to which InPath belongs */
	FString GetLocalProjectId(const FString& InPath = TEXT("")) const;

	/** Access the user information */
	FString GetEosUserId() const;
	FString GetEosUserName() const;
	FString GetEosUserAccessToken() const;

	/** Access the Lore Backend Environment (Prod, NonProd) */
	FString GetBackendEnvironment() const;

	/** Access the Lore Backend Server */
	FString GetBackendServer() const;

	/** Access the Lore Backend Server override (LORE_UE_SERVER) */
	FString GetBackendServerOverride() const;

	/** Access the compatibility version */
	FString GetCompatibilityVersion() const;

	/** Access the auto checkout setting */
	bool GetAutoCheckout();

	/** Access the auto undo on failed checkout setting */
	bool GetAutoUndoOnFailedCheckout();

	/** Access the auto backup on save setting */
	bool GetAutoBackupOnSave();

	/** Access the auto backup on external edit setting. Secondary to the auto backup on save setting, which gates it */
	bool GetAutoBackupOnExternalSave();

	/** Saves per project user settings (uproject) or broadcasts the change */
	void SaveSetting(FName PropertyName, bool bValue);

	/** Access the Lore source control provider */
	FLoreSourceControlProvider& GetProvider()
	{
		return *LoreSourceControlProvider;
	}

	/** Access the Lore source control client info */
	FLoreSourceControlClientInfo& GetClientInfo()
	{
		return *LoreSourceControlClientInfo;
	}

	/** Access the Lore source control client info */
	const FLoreSourceControlClientInfo& GetClientInfo() const
	{
		return *LoreSourceControlClientInfo;
	}

	/** Access the Lore assets tracker */
	FLoreAssetsTracker& GetAssetsTracker()
	{
		return *LoreAssetsTracker;
	}

	/** Access the Lore source control checkout status cache */
	FLoreSourceControlCheckoutStatusCache& GetCheckoutStatusCache()
	{
		return *LoreSourceControlCheckoutStatusCache;
	}

	/** Access the Lore source control notification event delegates */
	FLoreSourceControlNotification& GetNotification()
	{
		return *LoreSourceControlNotification;
	}

	/** Access the Lore source control menu extensions */
	FLoreSourceControlMenuExtensions& GetMenuExtensions()
	{
		return *LoreMenuExtensions;
	}

	/** Access the Lore source control focus helper */
	FLoreSourceControlFocus& GetFocus()
	{
		return *LoreSourceControlFocus;
	}

	/** Access the Lore source control guid cache */
	FLoreSourceControlGuidCache& GetGuidCache()
	{
		return *LoreSourceControlGuidCache;
	}

	/** Access the FLoreSourceControlModule */
	static inline FLoreSourceControlModule& Get()
	{
		static FName LoreSourceControlModule("LoreSourceControl");
		return FModuleManager::LoadModuleChecked<FLoreSourceControlModule>(LoreSourceControlModule);
	}
	static inline FLoreSourceControlModule* TryGet()
	{
		static FName LoreSourceControlModule("LoreSourceControl");
		return FModuleManager::GetModulePtr<FLoreSourceControlModule>(LoreSourceControlModule);
	}

private:
	/** Called by the LevelEditor when there's changes to the active map. */
	void OnMapChanged(UWorld* InWorld, EMapChangeType MapChangedType);

	/** Loads per project user settings (uproject) */
	void LoadSettings();

private:
	/** The Lore source control provider */
	TUniquePtr<FLoreSourceControlProvider> LoreSourceControlProvider;
	
	/** The Lore source control client info */
	TUniquePtr<FLoreSourceControlClientInfo> LoreSourceControlClientInfo;

	/** The Lore source control checkout status cache */
	TUniquePtr<FLoreSourceControlCheckoutStatusCache> LoreSourceControlCheckoutStatusCache;

	/** The Lore source control notification event delegates */
	TUniquePtr<FLoreSourceControlNotification> LoreSourceControlNotification;

	/** The Lore assets tracker */
	TSharedPtr<FLoreAssetsTracker> LoreAssetsTracker;

	/** The Lore source control menu extensions */
	TUniquePtr<FLoreSourceControlMenuExtensions> LoreMenuExtensions;

	/** The Lore branch explorer drawer manager */
	TUniquePtr<FLoreSourceControlDrawerManager> LoreDrawerManager;

	/** The Lore source control focus helper */
	TSharedPtr<FLoreSourceControlFocus> LoreSourceControlFocus;

	/** The Lore source control guid cache */
	TSharedPtr<FLoreSourceControlGuidCache> LoreSourceControlGuidCache;

	/** The Lore conflict resolution tab */
	TWeakPtr<SDockTab> LoreConflictResolutionTab;

	/** The Lore branch history tab */
	TWeakPtr<SDockTab> LoreBranchHistoryTab;

	/** The Lore branch explorer tab */
	TWeakPtr<SDockTab> LoreBranchExplorerTab;

	/** The critical section */
	mutable FCriticalSection CachedLock;

	/** Whether auto backup pending work on save is enabled */
	bool bUseAutoBackupOnSave = false;

	/** Whether auto backup pending work on external edits is enabled */
	bool bUseAutoBackupOnExternalSave = false;

	/** The active EOS credentials */
	FString EosUserId;
	FString EosUserName;
	FString EosUserAccessToken;

	/** The selected Lore Backend Environment (Prod, NonProd) */
	FString BackendEnvironment;

	/** The selected Lore Backend Server */
	FString BackendServer;

	/** The compatibility version */
	FString CompatibilityVersion;

	/** The event delegates */
	FLoreConfigurationSettingChangedEvent ConfigurationSettingChangedDelegate;
	FLoreVersionCompatible VersionCompatibleDelegate;
	FLoreMergeFile MergeFileDelegate;
	FLoreNewSnapshotEvent NewSnapshotDelegate;

	/** The tab manager handle */
	FDelegateHandle LevelEditorTabManagerChangedHandle;

};
