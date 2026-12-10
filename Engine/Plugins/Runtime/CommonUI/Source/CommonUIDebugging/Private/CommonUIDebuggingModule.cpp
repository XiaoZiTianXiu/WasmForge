// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUIDebuggingModule.h"
#include "CommonUIEventLogger.h"
#include "CommonUITreeVisualizer.h"
#include "CoreGlobals.h" // IsEngineStartupModuleLoadingComplete
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "SCommonUIEventLogWindow.h"
#include "SCommonUITreeGraphWindow.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

DEFINE_LOG_CATEGORY(LogCommonUIDebugging);

static const FName CommonUIEventLogTabId(TEXT("CommonUIEventLog"));
static const FName CommonUITreeGraphTabId(TEXT("CommonUITreeGraph"));

namespace CommonUIDebuggingPrivate
{
	void HandleToggleTreeVisualizationCommand(const TArray<FString>& Args, UWorld* World)
	{
		const bool bIncludeInactive = Args.Num() > 0 && Args[0].ToBool();
		const bool bShowLabels = Args.Num() > 1 ? Args[1].ToBool() : true;
		const bool bLeafmostOnly = Args.Num() > 2 && Args[2].ToBool();
		const bool bShowLegend = Args.Num() > 3 ? Args[3].ToBool() : true;

		// A console belongs to one PIE client, so the command toggles the window it was typed in and
		// leaves the other clients as they are. The editor console names no client, and then the whole
		// session toggles at once.
		UWorld* TargetWorld = (World && World->IsPlayInEditor()) ? World : nullptr;

		FCommonUITreeVisualizer& Visualizer = FCommonUITreeVisualizer::Get();
		if (Visualizer.IsEnabled(TargetWorld))
		{
			Visualizer.Disable(TargetWorld);
			UE_LOGF(LogCommonUIDebugging, Display, "CommonUI tree visualization disabled.");
			return;
		}

		FCommonUIVisualizerConfig Config;
		Config.bIncludeInactive = bIncludeInactive;
		Config.bShowLabels = bShowLabels;
		Config.bLeafmostOnly = bLeafmostOnly;
		Config.bShowLegend = bShowLegend;

		FString Error;
		if (Visualizer.Enable(TargetWorld, Config, Error))
		{
			UE_LOGF(LogCommonUIDebugging, Display, "CommonUI tree visualization enabled (inactive=%ls, labels=%ls, leafmostonly=%ls, legend=%ls).",
				bIncludeInactive ? TEXT("on") : TEXT("off"),
				bShowLabels ? TEXT("on") : TEXT("off"),
				bLeafmostOnly ? TEXT("on") : TEXT("off"),
				bShowLegend ? TEXT("on") : TEXT("off"));
		}
		else
		{
			UE_LOGF(LogCommonUIDebugging, Warning, "%ls", *Error);
		}
	}

	static FAutoConsoleCommandWithWorldAndArgs ToggleTreeVisualizationCommand(
		TEXT("CommonUI.Debug.ToggleTreeVisualization"),
		TEXT("Toggle the in-viewport CommonUI activation/focus overlay on the PIE instance it is run from. ")
		TEXT("Optional args: <bIncludeInactive> <bShowLabels> <bLeafmostOnly> <bShowLegend>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&HandleToggleTreeVisualizationCommand));
}

FCommonUIDebuggingModule::FCommonUIDebuggingModule()
	: OpenTreeGraphCommand(
		TEXT("CommonUI.Debug.TreeGraph.Open"),
		TEXT("Open (or draw attention to) the CommonUI Tree Graph tab."),
		FConsoleCommandDelegate::CreateRaw(this, &FCommonUIDebuggingModule::HandleOpenTreeGraphCommand))
	, CloseTreeGraphCommand(
		TEXT("CommonUI.Debug.TreeGraph.Close"),
		TEXT("Close the CommonUI Tree Graph tab if it is open."),
		FConsoleCommandDelegate::CreateRaw(this, &FCommonUIDebuggingModule::HandleCloseTreeGraphCommand))
{
}

void FCommonUIDebuggingModule::StartupModule()
{
	if (IsEngineStartupModuleLoadingComplete())
	{
		RegisterTabs();
	}
	else
	{
		FCoreDelegates::OnAllModuleLoadingPhasesComplete.AddRaw(
			this, &FCommonUIDebuggingModule::OnAllModuleLoadingPhasesComplete);
	}
	FCoreDelegates::OnPreExit.AddRaw(this, &FCommonUIDebuggingModule::OnPreExit);
}

void FCommonUIDebuggingModule::ShutdownModule()
{
	UnregisterTabs();
	FCommonUIEventLogger::Get().Stop();
	FCommonUITreeVisualizer::Get().Disable();
	FCoreDelegates::OnAllModuleLoadingPhasesComplete.RemoveAll(this);
	FCoreDelegates::OnPreExit.RemoveAll(this);
}

void FCommonUIDebuggingModule::OnAllModuleLoadingPhasesComplete()
{
	RegisterTabs();
}

void FCommonUIDebuggingModule::OnPreExit()
{
	FCommonUIEventLogger::Get().Stop();
	FCommonUITreeVisualizer::Get().Disable();
	UnregisterTabs();
}

void FCommonUIDebuggingModule::RegisterTabs()
{
	// Slate is absent in commandlets, where a nomad tab has nothing to dock into.
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		CommonUIEventLogTabId,
		FOnSpawnTab::CreateRaw(this, &FCommonUIDebuggingModule::SpawnEventLogTab))
		.SetDisplayName(NSLOCTEXT("CommonUIDebugging", "EventLogTabTitle", "CommonUI Event Log"))
		.SetTooltipText(NSLOCTEXT("CommonUIDebugging", "EventLogTabTooltip", "Live CommonUI activation & input-routing event log"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsDebugCategory());

	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		CommonUITreeGraphTabId,
		FOnSpawnTab::CreateRaw(this, &FCommonUIDebuggingModule::SpawnTreeGraphTab))
		.SetDisplayName(NSLOCTEXT("CommonUIDebugging", "TreeGraphTabTitle", "CommonUI Tree Graph"))
		.SetTooltipText(NSLOCTEXT("CommonUIDebugging", "TreeGraphTabTooltip", "Live graph of the CommonUI activatable widget tree with activation, focus and active-root state"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsDebugCategory());
}

void FCommonUIDebuggingModule::UnregisterTabs()
{
	if (FSlateApplication::IsInitialized())
	{
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(CommonUIEventLogTabId);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(CommonUITreeGraphTabId);
	}
}

TSharedRef<SDockTab> FCommonUIDebuggingModule::SpawnEventLogTab(const FSpawnTabArgs& /*Args*/)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SCommonUIEventLogWindow)
		];
}

TSharedRef<SDockTab> FCommonUIDebuggingModule::SpawnTreeGraphTab(const FSpawnTabArgs& /*Args*/)
{
	TSharedRef<SCommonUITreeGraphWindow> Window = SNew(SCommonUITreeGraphWindow);
	TreeGraphWindow = Window;

	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			Window
		];
}

void FCommonUIDebuggingModule::HandleOpenTreeGraphCommand()
{
	if (FSlateApplication::IsInitialized())
	{
		FGlobalTabmanager::Get()->TryInvokeTab(FTabId(CommonUITreeGraphTabId));
	}
}

void FCommonUIDebuggingModule::HandleCloseTreeGraphCommand()
{
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(CommonUITreeGraphTabId));
	if (Tab.IsValid())
	{
		Tab->RequestCloseTab();
	}
}

IMPLEMENT_MODULE(FCommonUIDebuggingModule, CommonUIDebugging)
