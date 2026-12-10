// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "ISourceControlModule.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "SourceControlSubmitOverride.h"

/**
 * SourceControlWindows module interface
 */

class ISourceControlWindowsModule : public IModuleInterface
{
public:
	/**
	 * Get reference to the SourceControlWindows module instance
	 */
	static inline ISourceControlWindowsModule& Get()
	{
		return FModuleManager::LoadModuleChecked<ISourceControlWindowsModule>("SourceControlWindows");
	}

	static inline ISourceControlWindowsModule* TryGet()
	{
		return FModuleManager::GetModulePtr<ISourceControlWindowsModule>("SourceControlWindows");
	}

	virtual void ShowChangelistsTab() = 0;
	virtual bool CanShowChangelistsTab() const = 0;

	virtual void ShowSnapshotHistoryTab() = 0;
	virtual bool CanShowSnapshotHistoryTab() const = 0;

	virtual void ShowConflictResolutionTab() = 0;
	virtual bool CanShowConflictResolutionTab() const = 0;

	virtual void ShowBranchExplorerTab() = 0;
	virtual bool CanShowBranchExplorerTab() const = 0;
	virtual bool IsVisibleBranchExplorerTab() const = 0;

	virtual void SelectFiles(const TArray<FString>& Filenames) = 0;

	DECLARE_EVENT_OneParam(ISourceControlWindowsModule, FChangelistFileDoubleClickedEvent, const FString&);
	virtual FChangelistFileDoubleClickedEvent& OnChangelistFileDoubleClicked() = 0;

	// Special members are declared here so the compiler does not warn about the deprecated members when it generates them.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	ISourceControlWindowsModule() = default;
	virtual ~ISourceControlWindowsModule() = default;
	ISourceControlWindowsModule(const ISourceControlWindowsModule&) = delete;
	ISourceControlWindowsModule& operator=(const ISourceControlWindowsModule&) = delete;

	UE_DEPRECATED(6.0, "Use ISourceControlModule::GetSubmitOverrides().CanSubmitOverrideDelegate.")
	FCanSubmitOverrideDelegate& CanSubmitOverrideDelegate = ISourceControlModule::GetSubmitOverrides().CanSubmitOverrideDelegate;

	UE_DEPRECATED(6.0, "Use ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate.")
	FSubmitOverrideDelegate& SubmitOverrideDelegate = ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate;

	UE_DEPRECATED(6.0, "Use ISourceControlModule::GetSubmitOverrides().SubmitTitleOverrideDelegate.")
	FSubmitTitleOverrideDelegate& SubmitTitleOverrideDelegate = ISourceControlModule::GetSubmitOverrides().SubmitTitleOverrideDelegate;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
};
