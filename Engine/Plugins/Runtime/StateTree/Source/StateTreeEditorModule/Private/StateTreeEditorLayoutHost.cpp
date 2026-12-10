// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeEditorWorkspaceTabHost.h"

#include "StateCentricView/StateCentricViewSettings.h"
#include "Toolkits/AssetEditorModeUILayer.h"

#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "WorkspaceTabHost"

class SDockTab;

namespace UE::StateTreeEditor
{
const FLazyName FWorkspaceTabHost::BindingTabId = "StateTreeEditor_Binding";
const FLazyName FWorkspaceTabHost::DebuggerTabId = "StateTreeEditor_Debugger";
const FLazyName FWorkspaceTabHost::OutlinerTabId = "StateTreeEditor_StateTreeOutliner";
const FLazyName FWorkspaceTabHost::SearchTabId = "StateTreeEditor_StateTreeSearch";
const FLazyName FWorkspaceTabHost::StatisticsTabId = "StateTreeEditor_StateTreeStatistics";
const FLazyName FWorkspaceTabHost::StateCentricViewTabId = "StateTreeEditor_StateCentricView";
const FLazyName FWorkspaceTabHost::GraphViewTabID = "StateTreeEditor_StateGraphView";
const FLazyName FWorkspaceTabHost::EventsTabId = "StateTreeEditor_Events";

FWorkspaceTabHost::FWorkspaceTabHost()
{
	TabConfigs.Emplace(BindingTabId.Resolve(), LOCTEXT("StateTreeBindingTab", "Bindings"), FText(), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Link"), UAssetEditorUISubsystem::BottomRightTabID);
	TabConfigs.Emplace(OutlinerTabId.Resolve(), LOCTEXT("StateTreeOutlinerTab", "Outliner"), FText(), FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Outliner"), UAssetEditorUISubsystem::TopLeftTabID);
	TabConfigs.Emplace(GraphViewTabID.Resolve(), LOCTEXT("StateTreeHierarchyTab", "Graph View"), FText(), FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x"), UAssetEditorUISubsystem::TopLeftTabID);
	TabConfigs.Emplace(EventsTabId.Resolve(), LOCTEXT("StateTreeEventsTab", "Events"), FText(), FSlateIcon("StateTreeEditorStyle", "Node.Event"), UAssetEditorUISubsystem::BottomRightTabID);
	TabConfigs.Emplace(SearchTabId.Resolve(), LOCTEXT("StateTreeSearchTab", "Search"), FText(), FSlateIcon(FAppStyle::GetAppStyleSetName(), "BlueprintEditor.FindInBlueprints.MenuIcon"), UAssetEditorUISubsystem::BottomLeftTabID);
	TabConfigs.Emplace(StatisticsTabId.Resolve(), LOCTEXT("StatisticsTitle", "Statistics"), FText(), FSlateIcon(FAppStyle::GetAppStyleSetName(), "AssetEditor.ToggleStats"), UAssetEditorUISubsystem::BottomRightTabID);
#if WITH_STATETREE_TRACE_DEBUGGER
	TabConfigs.Emplace(DebuggerTabId.Resolve(), LOCTEXT("DebuggerTab", "Debugger"), FText(), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Debug"), UAssetEditorUISubsystem::BottomRightTabID);
#endif
	if (UStateCentricViewSettings::IsStateCentricViewEnabled())
	{
		// Note: We are not using a default UAssetEditorUISubsystem tab for our UI Tab ID. That means we will need to do extra work to manage our tab that the toolkit normally provides
		TabConfigs.Emplace(StateCentricViewTabId.Resolve(), LOCTEXT("StateCentricViewTab", "State Centric View"), FText(), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Debug"), StateCentricViewTabId.Resolve());
	}
}

TConstArrayView<FMinorWorkspaceTabConfig> FWorkspaceTabHost::GetTabConfigs() const
{
	return TabConfigs;
}

void FWorkspaceTabHost::RemoveTabConfig(FName TabID)
{
	TabConfigs.RemoveAll([TabID](const FMinorWorkspaceTabConfig& TabConfig)
	{ 
		return TabConfig.ID == TabID;
	});
}

FOnSpawnTab FWorkspaceTabHost::CreateSpawnDelegate(FName TabID)
{
	return ::FOnSpawnTab::CreateSP(this, &FWorkspaceTabHost::HandleSpawnDelegate, TabID);
}

TSharedRef<SDockTab> FWorkspaceTabHost::HandleSpawnDelegate(const FSpawnTabArgs& Args, FName TabID)
{
	return Spawn(TabID);
}

TSharedRef<SDockTab> FWorkspaceTabHost::Spawn(FName TabID)
{
	const FMinorWorkspaceTabConfig* Found = GetTabConfigs().FindByPredicate([TabID](const FMinorWorkspaceTabConfig& Config)
		{
			return Config.ID == TabID;
		});

	if (Found)
	{
		TSharedRef<SDockTab> Result = SNew(SDockTab)
			.Label(Found->Label);
		Result->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateSP(this, &FWorkspaceTabHost::HandleTabClosed));

		FSpawnedWorkspaceTab* SpawnedTab = SpawnedTabs.FindByPredicate([TabID](const FSpawnedWorkspaceTab& SpawnedTab)
			{
				return SpawnedTab.TabID == TabID;
			});
		if (SpawnedTab)
		{
			ensureMsgf(false, TEXT("The tab is already spawned."));
			SpawnedTab->DockTab = Result;
		}
		else
		{
			SpawnedTabs.Emplace(TabID, TWeakPtr<SDockTab>(Result));
		}

		OnTabSpawned.Broadcast(FSpawnedWorkspaceTab{ TabID, Result });
		return Result;
	}
	else
	{
		return SNew(SDockTab)
			.Label(LOCTEXT("StateTreeErrorNotFoundDockTab", "<NOT FOUND>"));
	}
}

void FWorkspaceTabHost::HandleTabClosed(TSharedRef<SDockTab> Tab)
{
	// Broadcast before removing
	for (const FSpawnedWorkspaceTab& SpawnedTab : SpawnedTabs)
	{
		if (SpawnedTab.DockTab == Tab)
		{
			OnTabClosed.Broadcast(SpawnedTab);
		}
	}

	SpawnedTabs.RemoveAllSwap([Tab](const FSpawnedWorkspaceTab& SpawnedTab)
		{
			return SpawnedTab.DockTab == Tab;
		});
}

} // namespace UE::StateTreeEditor

#undef LOCTEXT_NAMESPACE
