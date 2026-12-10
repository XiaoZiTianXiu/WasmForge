// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/UnrealString.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Delegates/Delegate.h"

/** A container holding Filename, LockedByOther, NotCurrent information */
struct FLoreCheckoutStatus
{
	FLoreCheckoutStatus(const FString& InFilename, bool bInLockedByOther, bool bInNotCurrent)
		: Filename(InFilename)
		, bLockedByOther(bInLockedByOther)
		, bNotCurrent(bInNotCurrent)
	{}

	FString Filename;

	bool bLockedByOther;
	bool bNotCurrent;
};

/** Event broadcast when the CheckoutStatus of a file changes */
DECLARE_EVENT_OneParam(ILoreSourceControlModule, FLoreCheckoutStatusChangedEvent, const TArray<FLoreCheckoutStatus>& /*Changes*/);

/** Event broadcast when a Lore setting changes */
DECLARE_EVENT_TwoParams(ILoreSourceControlModule, FLoreConfigurationSettingChangedEvent, FName /*PropertyName*/, bool /*bValue*/);

/** Event broadcast when a new snapshot is available */
DECLARE_EVENT_OneParam(ILoreSourceControlModule, FLoreNewSnapshotEvent, bool /*bYours*/);

/** Event broadcast when branch list has changed */
DECLARE_EVENT(ILoreSourceControlModule, FLoreBranchListChangedEvent);

/** Delegate used to check if a version to sync is compatible */
DECLARE_DELEGATE_RetVal_OneParam(bool, FLoreVersionCompatible, const FString& /*CompatibilityVersion*/);

/** Delegate used to present a three-way merge of a conflicted file to the user */
DECLARE_DELEGATE_RetVal_FourParams(bool, FLoreMergeFile, const FString& /*File*/, const FString& /*BasePath*/, const FString& /*MinePath*/, const FString& /*TheirsPath*/);

class ILoreSourceControlModule : public IModuleInterface
{
public:
	/** Sets whether to auto create a Lore project on FConnect (defaults to false) */
	UE_DEPRECATED(5.9, "This function is no longer used.")
	virtual void SetUseAutoCreateProject(bool bUse) final {};

	/** Sets whether to automatically undo operations on assets that cannot be checked out */
	virtual void SetAutoUndoOnFailedCheckout(bool bUse) = 0;

	/** Sets whether to automatically backup pending work on save */
	virtual void SetAutoBackupOnSave(bool bUse) = 0;

	/** Sets whether to automatically backup pending work when a file is edited outside the editor */
	virtual void SetAutoBackupOnExternalSave(bool bUse) = 0;

	/** Sets active EOS credentials */
	virtual void SetEosCredentials(const FString& InUserId, const FString& InUserName, const FString& InUserAccessToken) = 0;

	/** Sets the appropriate Lore Environment (Prod, NonProd) */
	virtual void SetBackendEnvironment(const FString& InBackendEnvironment) = 0;

	/** Sets the Lore server for repositories without a remote_url; repositories on it authenticate with the EOS credentials */
	virtual void SetBackendServer(const FString& InBackendServer) = 0;

	/** Sets the appropriate Lore AppName */
	UE_DEPRECATED(6.0, "This function is no longer used.")
	virtual void SetBackendAppName(const FString& InBackendAppName) final {};

	/** Sets the compatibility version (26.00, 37.10, etc...) */
	virtual void SetCompatibilityVersion(const FString& InCompatibilityVersion) = 0;

	/** Sets the preferred project to use on FConnect (if any) */
	UE_DEPRECATED(5.9, "This function is no longer used.")
	virtual void SetPreferredProjectId(const FString& InPreferredProjectId) final {};

	/** Called by ValkyrieEditor to provide the active per-project config file path.
	 *  Pass empty string on project close. */
	UE_DEPRECATED(5.9, "This function is no longer used.")
	virtual void SetEditorProjectConfigFilePath(const FString& InConfigFilePath) final {};

	/** Gets the preferred project to use on FConnect */
	UE_DEPRECATED(5.9, "This function is no longer used.")
	virtual FString GetPreferredProjectId() const { return FString(); };

	/** Gets the local project snapshot id for the project to which InPath belongs */
	UE_DEPRECATED(5.9, "This function is no longer used.")
	virtual FString GetLocalSnapshotId(const FString& InPath = TEXT("")) const final { return FString(); };

	/** Requests the conflict resolution panel to be brought into focus */
	virtual void RequestConflictResolutionPanelFocus() = 0;

	/** Requests the branch history panel to be brought into focus */
	virtual void RequestBranchHistoryPanelFocus() = 0;

	/** Requests the branch explorer drawer panel to be brought into focus */
	virtual void RequestBranchExplorerDrawerPanelFocus() = 0;

	/** Requests the branch explorer docked panel to be brought into focus */
	virtual void RequestBranchExplorerDockedPanelFocus() = 0;

	/** Listen to configuration setting changes */
	virtual FLoreConfigurationSettingChangedEvent& OnConfigurationSettingChanged() = 0;

	/** Checks if a version is compatible */
	virtual FLoreVersionCompatible& OnVersionCompatible() = 0;

	/** Merges a conflicted file; merging is unavailable when unbound */
	virtual FLoreMergeFile& OnMergeFile() = 0;

	/** Listen to new snapshot events */
	virtual FLoreNewSnapshotEvent& OnNewSnapshot() = 0;

	/** Returns a reference to the LoreSourceControlModule instance. */
	static inline ILoreSourceControlModule& Get()
	{
		static FName LoreSourceControlModule("LoreSourceControl");
		return FModuleManager::LoadModuleChecked<ILoreSourceControlModule>(LoreSourceControlModule);
	}

	/** Returns a pointer to the LoreSourceControlModule instance - or null if it's not loaded. */
	static inline ILoreSourceControlModule* TryGet()
	{
		static FName LoreSourceControlModule("LoreSourceControl");
		return FModuleManager::GetModulePtr<ILoreSourceControlModule>(LoreSourceControlModule);
	}
};


