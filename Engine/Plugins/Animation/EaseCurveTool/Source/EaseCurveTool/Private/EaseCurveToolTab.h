// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Widgets/Docking/SDockTab.h"

class FTabManager;
class FText;
class FWorkspaceItem;

namespace UE::EaseCurveTool
{

class FEaseCurveTool;

class FEaseCurveToolTab : public TSharedFromThis<FEaseCurveToolTab>
{
public:
	FEaseCurveToolTab(FEaseCurveTool& InOwnerTool);

	void Init(const bool bInToolTabVisible);
	void Shutdown();

	/** Saves a tab close from the frame after it happened, and only while the host that showed the tab
	 * is still there. A close the host drove has taken one or the other away by then. */
	void SavePendingToolTabClose();

	/** @return True if the tool is meant to be showing a tab */
	bool ShouldShowToolTab() const;

	/** @return True if the tool tab is visible */
	bool IsToolTabVisible() const;

	/** Shows or hides the tool tab */
	void ShowHideToolTab(const bool bInVisible);

protected:
	/** @return The tool tab id, which no other live tool uses, or NAME_None if the extender has no
	 * id for this tool */
	FName MakeToolTabId() const;

	/** @return The workspace menu name for this tool's tab, naming the sequence it edits */
	FText GetToolTabDisplayName() const;

	/** @return True if the spawner registered for the tool tab id is the one this tool registered */
	bool OwnsToolTabSpawner() const;

	void RegisterToolTab();
	void UnregisterToolTab();

	/** Removes the workspace menu entry made with this tool's spawner and lets go of the spawner and
	 * the tab manager it was registered with */
	void ReleaseToolTabSpawner();

	TSharedRef<SDockTab> SpawnToolTab(const FSpawnTabArgs& InArgs);
	void OnToolTabClosed(const TSharedRef<SDockTab> InToolTab);
	void CloseToolTab();

	FEaseCurveTool& OwnerTool;

	FName ToolTabId;

	/** The extender's id for the owning tool, which the tab id is built from. Cached because the
	 * extender drops the tool's entry when the tool is torn down. */
	FName ToolId;

	/** The tab manager the spawner was registered with, which the Sequencer can no longer reach once it is destroyed */
	TWeakPtr<FTabManager> WeakToolTabManager;

	/** Workspace menu entry made with the tab spawner, which the menu keeps until it is removed */
	TWeakPtr<FWorkspaceItem> WeakToolTabSpawner;

	/** The tab this tool is showing in, which the tool tab id alone cannot identify */
	TWeakPtr<SDockTab> WeakToolTab;

	/** Whether the tool is meant to be showing a tab, which is what the saved record holds. A tool
	 * that asked for one and could not reach a tab manager still wants it. */
	bool bWantsToolTab = false;

	/** Set when the tab closes, so the close is saved on the following frame rather than as it happens */
	bool bToolTabClosePendingSave = false;
};

} // namespace UE::EaseCurveTool
