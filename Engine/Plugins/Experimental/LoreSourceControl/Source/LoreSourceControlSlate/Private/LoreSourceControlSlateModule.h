// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ILoreSourceControlSlateModule.h"

class SBox;

class FLoreSourceControlSlateModule : public ILoreSourceControlSlateModule
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** ILoreSourceControlSlateModule implementation */
	virtual void RegisterTabSpawner(const TSharedPtr<FWorkspaceItem>& WorkspaceGroup) override;
	virtual void UnregisterTabSpawner() override;

	virtual TSharedPtr<SWidget> MakeConflictResolutionWidget(const TSharedPtr<ILoreSourceControlConflictResolutionController>& Controller) override;
	virtual TSharedPtr<SWidget> MakeBranchHistoryWidget(const TSharedPtr<ILoreSourceControlBranchHistoryController>& Controller) override;
	virtual TSharedPtr<SWidget> MakeBranchExplorerWidget(const TSharedPtr<ILoreSourceControlBranchExplorerController>& Controller, bool bIsDrawer = false) override;

	virtual void CreateBranchExplorerDrawer(const TSharedPtr<ILoreSourceControlBranchExplorerController>& Controller) override;
	virtual void DestroyBranchExplorerDrawer() override;

public:
	/** Returns a reference to the ILoreSourceControlSlateModule instance. */
	static inline FLoreSourceControlSlateModule& Get()
	{
		static FName LoreSourceControlSlateModule("LoreSourceControlSlate");
		return FModuleManager::LoadModuleChecked<FLoreSourceControlSlateModule>(LoreSourceControlSlateModule);
	}

	/** Returns a pointer to the LoreSourceControlModule instance - or null if it's not loaded. */
	static inline FLoreSourceControlSlateModule* TryGet()
	{
		static FName LoreSourceControlSlateModule("LoreSourceControlSlate");
		return FModuleManager::GetModulePtr<FLoreSourceControlSlateModule>(LoreSourceControlSlateModule);
	}

private:
	/** Moves the re-usable drawer into a fresh host, detaching it from the one it was last handed to. */
	TSharedRef<SWidget> MakeBranchExplorerDrawerHost();

private:
	/** Re-usable branch explorer drawer */
	TSharedPtr<SWidget> BranchExplorerDrawer;

	/** The host the re-usable drawer is currently parented under */
	TSharedPtr<SBox> BranchExplorerDrawerHost;

	/** Whether the tab spawners are registered */
	bool bHasRegisteredTabSpawners = false;
};


