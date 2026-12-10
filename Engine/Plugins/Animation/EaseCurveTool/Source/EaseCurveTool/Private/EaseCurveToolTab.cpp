// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveToolTab.h"
#include "CoreGlobals.h"
#include "EaseCurveStyle.h"
#include "EaseCurveTool.h"
#include "Framework/Docking/TabManager.h"
#include "ISequencer.h"
#include "MovieSceneSequence.h"
#include "Toolkits/IToolkitHost.h"
#include "Widgets/Layout/SBox.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

DEFINE_LOG_CATEGORY_STATIC(LogEaseCurveToolTab, Log, All);

#define LOCTEXT_NAMESPACE "EaseCurveToolTab"

namespace UE::EaseCurveTool
{

FEaseCurveToolTab::FEaseCurveToolTab(FEaseCurveTool& InOwnerTool)
	: OwnerTool(InOwnerTool)
{
}

void FEaseCurveToolTab::Init(const bool bInToolTabVisible)
{
	// The extender drops the tool's entry when the tool is torn down, so the id is taken from the tool
	// once here and kept for the tab id.
	ToolId = OwnerTool.GetToolId();

	// Taken from the tool once here, because from now on what the tool wants is tracked rather than read
	// back out of the record the tool itself writes.
	bWantsToolTab = bInToolTabVisible;

	RegisterToolTab();
}

void FEaseCurveToolTab::SavePendingToolTabClose()
{
	if (!bToolTabClosePendingSave)
	{
		return;
	}

	bToolTabClosePendingSave = false;

	const TSharedPtr<ISequencer> Sequencer = OwnerTool.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	// The host is held weakly by the Sequencer and strongly by nothing but the widget tree, so a tab
	// the host closed on its way out has no host left to save for by this frame. A tab the user closed
	// leaves the host in place.
	const TSharedPtr<IToolkitHost> ToolkitHost = Sequencer->GetToolkitHost();
	if (!ToolkitHost.IsValid())
	{
		return;
	}

	OwnerTool.SaveToolInstanceSettings(/*bInSaveToolTabVisible=*/true);
}

void FEaseCurveToolTab::Shutdown()
{
	// Dropped rather than flushed, because a close still waiting to be saved when the tool is torn down
	// is one the host drove rather than one the user asked for.
	bToolTabClosePendingSave = false;

	// The tab is let go of before it is closed, so OnToolTabClosed() does not read this teardown as the
	// user hiding the tool.
	const TSharedPtr<SDockTab> LiveTab = WeakToolTab.Pin();
	WeakToolTab.Reset();

	if (LiveTab.IsValid())
	{
		LiveTab->RequestCloseTab();
	}

	UnregisterToolTab();
}

bool FEaseCurveToolTab::ShouldShowToolTab() const
{
	return bWantsToolTab;
}

bool FEaseCurveToolTab::IsToolTabVisible() const
{
	// The tab the tool spawned is tracked, so this reports on that tab rather than asking the tab
	// manager whether any tab holds the id.
	return WeakToolTab.IsValid();
}

void FEaseCurveToolTab::ShowHideToolTab(const bool bInVisible)
{
	bWantsToolTab = bInVisible;

	if (!bInVisible)
	{
		CloseToolTab();
		return;
	}

	// The tab the tool is already showing in is brought forward directly, rather than invoking the
	// id and taking whatever tab the registered spawner hands back.
	const TSharedPtr<SDockTab> LiveTab = WeakToolTab.Pin();
	if (LiveTab.IsValid())
	{
		LiveTab->DrawAttention();
		return;
	}

	// Registering does nothing while this tool still owns its spawner, so this covers the tool whose
	// Init() ran before the Sequencer could reach a tab manager and so registered nothing.
	RegisterToolTab();

	// The registered spawner is what spawns the tab, so the tab is invoked on the tab manager that
	// spawner was registered with.
	const TSharedPtr<FTabManager> TabManager = WeakToolTabManager.Pin();
	if (TabManager.IsValid())
	{
		// Only a tab the invoke produced replaces the one SpawnToolTab() recorded, because the invoke
		// can come back empty after the spawner has already run.
		if (const TSharedPtr<SDockTab> InvokedTab = TabManager->TryInvokeTab(ToolTabId))
		{
			WeakToolTab = InvokedTab;
			return;
		}
	}

	// Saved only when no tab came up, because a spawned tab saves from SpawnToolTab(). The tool still
	// means to show a tab, so the record has to say so for the next session to try again.
	OwnerTool.SaveToolInstanceSettings(/*bInSaveToolTabVisible=*/true);
}

FName FEaseCurveToolTab::MakeToolTabId() const
{
	// Two live tabs under one id collide, because a saved layout keys on the id and the tab manager
	// refuses to spawn a second tab from the spawner the first one came from. The tool id is unique
	// across Sequencer types and across instances of a type, so it separates them.
	if (ToolId.IsNone())
	{
		return NAME_None;
	}

	return *FString::Printf(TEXT("EaseCurveTool.%s"), *ToolId.ToString());
}

FText FEaseCurveToolTab::GetToolTabDisplayName() const
{
	const FText DefaultDisplayName = LOCTEXT("EaseCurveToolTab", "Ease Curve Tool");

	const TSharedPtr<ISequencer> Sequencer = OwnerTool.GetSequencer();
	if (!Sequencer.IsValid())
	{
		return DefaultDisplayName;
	}

	const UMovieSceneSequence* const RootSequence = Sequencer->GetRootMovieSceneSequence();
	if (!RootSequence)
	{
		return DefaultDisplayName;
	}

	// The Cinematics category is shared by every tab manager, so it carries one entry per registered
	// spawner. Naming the sequence tells the entries apart.
	return FText::Format(LOCTEXT("EaseCurveToolTabForSequence", "Ease Curve Tool - {0}")
		, RootSequence->GetDisplayName());
}

bool FEaseCurveToolTab::OwnsToolTabSpawner() const
{
	const TSharedPtr<FWorkspaceItem> ToolTabSpawner = WeakToolTabSpawner.Pin();
	if (!ToolTabSpawner.IsValid())
	{
		return false;
	}

	const TSharedPtr<FTabManager> TabManager = WeakToolTabManager.Pin();
	if (!TabManager.IsValid())
	{
		return false;
	}

	return TabManager->FindTabSpawnerFor(ToolTabId).Get() == ToolTabSpawner.Get();
}

void FEaseCurveToolTab::RegisterToolTab()
{
	if (OwnsToolTabSpawner())
	{
		return;
	}

	// A tool the extender has no id for cannot be told from another tool, so it goes without a tab
	// rather than registering a spawner under an id another tool can hold. Nothing is let go of here,
	// because the tool id is set once before the first register and never cleared, so this is only
	// ever reached before a spawner is registered.
	const FName NewToolTabId = MakeToolTabId();
	if (NewToolTabId.IsNone())
	{
		UE_LOGF(LogEaseCurveToolTab, Verbose, "FEaseCurveToolTab::RegisterToolTab() - The extender has no id for this tool");
		return;
	}

	const TSharedPtr<ISequencer> Sequencer = OwnerTool.GetSequencer();
	if (!Sequencer.IsValid())
	{
		UE_LOGF(LogEaseCurveToolTab, Verbose, "FEaseCurveToolTab::RegisterToolTab() - The tool has no Sequencer: %ls"
			, *NewToolTabId.ToString());
		return;
	}

	const TSharedPtr<IToolkitHost> ToolkitHost = Sequencer->GetToolkitHost();
	if (!ToolkitHost.IsValid())
	{
		UE_LOGF(LogEaseCurveToolTab, Verbose, "FEaseCurveToolTab::RegisterToolTab() - The Sequencer has no toolkit host yet: %ls"
			, *NewToolTabId.ToString());
		return;
	}

	const TSharedPtr<FTabManager> TabManager = ToolkitHost->GetTabManager();
	if (!TabManager.IsValid())
	{
		UE_LOGF(LogEaseCurveToolTab, Verbose, "FEaseCurveToolTab::RegisterToolTab() - The toolkit host has no tab manager: %ls"
			, *NewToolTabId.ToString());
		return;
	}

	// A spawner this tool registered before is let go of here, so its menu entry does not sit in the
	// Cinematics category next to the new one. This runs first because it also lets go of the tab
	// manager, which is set again below.
	ReleaseToolTabSpawner();

	ToolTabId = NewToolTabId;
	WeakToolTabManager = TabManager;

	// RegisterTabSpawner() ensures against an id that is already registered, so any spawner left
	// under this id goes first. Unregistering an id with no spawner does nothing, which is what this
	// reaches whenever the id is new to the tab manager.
	TabManager->UnregisterTabSpawner(ToolTabId);

	FTabSpawnerEntry& ToolTabSpawner = TabManager->RegisterTabSpawner(ToolTabId
		, FOnSpawnTab::CreateSP(this, &FEaseCurveToolTab::SpawnToolTab));

	ToolTabSpawner.SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCinematicsCategory())
		.SetDisplayNameAttribute(TAttribute<FText>::CreateSP(this, &FEaseCurveToolTab::GetToolTabDisplayName))
		.SetIcon(FSlateIcon(FEaseCurveStyle::Get().GetStyleSetName(), TEXT("Icon.Tab")));

	WeakToolTabSpawner = ToolTabSpawner.AsShared();
}

void FEaseCurveToolTab::UnregisterToolTab()
{
	const TSharedPtr<FTabManager> TabManager = WeakToolTabManager.Pin();
	if (!TabManager.IsValid())
	{
		ReleaseToolTabSpawner();
		ToolTabId = NAME_None;
		return;
	}

	// Only the spawner this tool registered is unregistered, so a tool that never registered one and
	// a tool whose spawner was replaced both leave the registered spawner alone.
	if (OwnsToolTabSpawner())
	{
		TabManager->UnregisterTabSpawner(ToolTabId);
	}

	ReleaseToolTabSpawner();

	ToolTabId = NAME_None;
}

void FEaseCurveToolTab::ReleaseToolTabSpawner()
{
	const TSharedPtr<FWorkspaceItem> ToolTabSpawner = WeakToolTabSpawner.Pin();

	WeakToolTabSpawner.Reset();
	WeakToolTabManager.Reset();

	if (!ToolTabSpawner.IsValid())
	{
		return;
	}

	// Skipped once the engine is exiting, because reaching the menu structure loads its module, which
	// fatals once that module has been unloaded, and there is no menu left to keep tidy by then.
	if (IsEngineExitRequested())
	{
		return;
	}

	// Unregistering a spawner leaves behind the entry the workspace menu holds, so the Cinematics
	// category would keep one dead Ease Curve Tool entry for every spawner that is registered.
	WorkspaceMenu::GetMenuStructure().GetLevelEditorCinematicsCategory()->RemoveItem(ToolTabSpawner.ToSharedRef());
}

TSharedRef<SDockTab> FEaseCurveToolTab::SpawnToolTab(const FSpawnTabArgs& InArgs)
{
	// Bound through the shared pointer, because the tab can outlive the tool that spawned it. The
	// label is bound too, because the spawner only hands the tab a copy of the name it shows in the
	// Cinematics menu at the moment the tab is spawned.
	const TSharedRef<SDockTab> ToolTab = SNew(SDockTab)
		.Label(TAttribute<FText>::CreateSP(this, &FEaseCurveToolTab::GetToolTabDisplayName))
		.ShouldAutosize(false)
		.OnTabClosed(SDockTab::FOnTabClosedCallback::CreateSP(this, &FEaseCurveToolTab::OnToolTabClosed))
		[
			SNew(SBox)
			.MinDesiredWidth(100.f)
			.MinDesiredHeight(100.f)
			[
				OwnerTool.GenerateWidget(EEaseCurveToolHost::Tab)
			]
		];

	WeakToolTab = ToolTab;

	// Set here as well as in ShowHideToolTab(), because a tab opened from the Cinematics menu reaches
	// the spawner without going through the tool.
	bWantsToolTab = true;

	// Saved here rather than where the tool asks for its tab, so a tab the user opened from the
	// Cinematics menu is saved as shown too.
	OwnerTool.SaveToolInstanceSettings(/*bInSaveToolTabVisible=*/true);

	return ToolTab;
}

void FEaseCurveToolTab::OnToolTabClosed(const TSharedRef<SDockTab> InToolTab)
{
	// The tab is let go of here rather than when the last reference to it drops, so this tool stops
	// reporting a visible tab the moment its tab closes. Every tab this tool spawns binds this
	// handler, so the tab that closed is checked against the one this tool is showing in.
	if (WeakToolTab.HasSameObject(&InToolTab.Get()))
	{
		WeakToolTab.Reset();
		bWantsToolTab = false;

		// Marked rather than saved here, because a toolkit host closing its own floating window closes
		// the tab before it closes the Sequencer. Saving now would record a close the user never asked
		// for, so the save waits for a frame the tool is still alive on.
		bToolTabClosePendingSave = true;
	}
}

void FEaseCurveToolTab::CloseToolTab()
{
	// The tab the tool spawned is closed rather than a tab looked up by id, so a tab this tool never
	// filled is not closed on its behalf.
	const TSharedPtr<SDockTab> LiveTab = WeakToolTab.Pin();
	if (!LiveTab.IsValid())
	{
		return;
	}

	LiveTab->RequestCloseTab();
}

} // namespace UE::EaseCurveTool

#undef LOCTEXT_NAMESPACE
