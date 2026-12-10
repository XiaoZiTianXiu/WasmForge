// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FExtender;
class FTabManager;
class FUICommandList;
class IAssetEditorInstance;
class ISourceControlProvider;
class IToolkitHost;
struct FWidgetDrawerConfig;

class FLoreSourceControlDrawerManager
{
public:
	FLoreSourceControlDrawerManager();
	~FLoreSourceControlDrawerManager();

	void RegisterStatusBarDrawers();
	void UnRegisterStatusBarDrawers();

	void ToggleBranchExplorerDrawer();

	/**
	 * Tab manager to dock the branch explorer into, based on where its drawer is currently open: the level
	 * editor's when opened there, otherwise the global one so it lands in a window of its own.
	 */
	TSharedPtr<FTabManager> GetTabManagerForOpenDrawer() const;

private:
	void RegisterProviderChangedHandler();
	void UnregisterProviderChangedHandler();
	void OnSourceControlProviderChanged(ISourceControlProvider& OldProvider, ISourceControlProvider& NewProvider);

	void RegisterStatusBarRebuiltHandler();
	void UnregisterStatusBarRebuiltHandler();
	void OnStatusBarRebuilt();

	void RegisterAssetEditorHandlers();
	void UnregisterAssetEditorHandlers();
	void OnAssetOpenedInEditor(UObject* Asset, IAssetEditorInstance* EditorInstance);

	/**
	 * Maps the branch explorer chord onto a standalone asset editor's own command list.
	 *
	 * Hooked up as an asset editor extender because that delegate is the only place the engine hands out a
	 * toolkit's command list; the returned extender is intentionally empty. Asset editors bind nothing but
	 * FGlobalEditorCommonCommands, so without this the chord never reaches them.
	 */
	TSharedRef<FExtender> ExtendAssetEditorToolkit(const TSharedRef<FUICommandList> ToolkitCommands, const TArray<UObject*> EditedObjects);

	FWidgetDrawerConfig MakeBranchExplorerDrawerConfig();

	void OnBranchExplorerDrawerOpened(FName StatusBarName);

	void AddStatusBarDrawers();
	void RemoveStatusBarDrawers();
	void AddStatusBarDrawer(FName StatusBarName);

	/** Drops the status bars of asset editors that have since been closed. */
	void PruneClosedAssetEditors();

private:
	const FName LoreSourceControlBranchExplorerDrawerName = FName(TEXT("LoreSourceControlBranchExplorerDrawer"));
	const FName LoreSourceControlBranchExplorerParentStatusBarName = FName(TEXT("LevelEditor.StatusBar"));

	/**
	 * Status bars of the open standalone asset editors, each of which owns a uniquely named bar. Hosts are held
	 * weakly so a bar belonging to a closed editor is dropped rather than registered against again.
	 */
	TMap<FName, TWeakPtr<IToolkitHost>> AssetEditorStatusBars;

	/**
	 * Status bar the drawer was last opened on. Only read while a drawer is open - docking is reachable solely from
	 * the open drawer - so it is deliberately not cleared on dismissal, which does not report which bar closed.
	 */
	FName OpenDrawerStatusBarName;

	FDelegateHandle SourceControlProviderChangedHandle;
	FDelegateHandle StatusBarRebuiltHandle;
	FDelegateHandle AssetOpenedInEditorHandle;
	FDelegateHandle AssetEditorExtenderHandle;

	bool bIsOptimizedBranchExplorerDrawer = false;
};
