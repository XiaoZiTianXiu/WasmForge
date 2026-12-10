// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SlateDebuggerModule.h"
#include "Misc/CoreDelegates.h"
#include "SlateDebuggerSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "SNavigationLoggerWindow.h"

DEFINE_LOG_CATEGORY(LogSlateNav);

static const FName NavLoggerTabId(TEXT("NavigationLogger"));

void FSlateDebuggerModule::RegisterTab()
{
	if (!FSlateApplication::IsInitialized()) { return; }
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		NavLoggerTabId,
		FOnSpawnTab::CreateRaw(this, &FSlateDebuggerModule::SpawnNavLoggerTab))
		.SetDisplayName(NSLOCTEXT("NavLogger", "TabTitle", "Navigation Logger"))
		.SetTooltipText(NSLOCTEXT("NavLogger", "TabTooltip", "Live Slate/CommonUI focus & navigation logger"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsDebugCategory());
}

void FSlateDebuggerModule::UnregisterTab()
{
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	// An open tab outlives its spawner, and its window code lives in this module.
	if (TSharedPtr<SDockTab> LiveTab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(NavLoggerTabId)))
	{
		LiveTab->RequestCloseTab();
	}
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(NavLoggerTabId);
}

TSharedRef<SDockTab> FSlateDebuggerModule::SpawnNavLoggerTab(const FSpawnTabArgs& /*Args*/)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SNavigationLoggerWindow)
		];
}

void FSlateDebuggerModule::StartupModule()
{
	FCoreDelegates::OnAllModuleLoadingPhasesComplete.AddRaw(
		this, &FSlateDebuggerModule::OnAllModuleLoadingPhasesComplete);
	FCoreDelegates::OnPreExit.AddRaw(this, &FSlateDebuggerModule::OnPreExit);
	ToolsetRegistration.Emplace(USlateDebuggerSubsystem::StaticClass());
}

void FSlateDebuggerModule::ShutdownModule()
{
	UnregisterTab();
	ToolsetRegistration.Reset();
	FCoreDelegates::OnAllModuleLoadingPhasesComplete.RemoveAll(this);
	FCoreDelegates::OnPreExit.RemoveAll(this);
}

void FSlateDebuggerModule::OnAllModuleLoadingPhasesComplete()
{
	RegisterTab();
}

void FSlateDebuggerModule::OnPreExit()
{
#if WITH_SLATE_DEBUGGING
	// Stop recording (idempotent) so no FSlateDebugging subscription survives into engine teardown.
	if (USlateDebuggerSubsystem* Subsystem = USlateDebuggerSubsystem::Get())
	{
		Subsystem->GetNavigationRecorder().Stop();
	}
#endif
	UnregisterTab();
}

IMPLEMENT_MODULE(FSlateDebuggerModule, SlateDebugger)
