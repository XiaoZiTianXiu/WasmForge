// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestRunnerUIModule.h"

#include "Framework/Docking/TabManager.h"
#include "ModularTestRunnerStyle.h"
#include "SModularTestRunnerWindow.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "ModularTestRunnerWindow"

const FName FModularTestRunnerUIModule::TabName("ModularTestRunnerWindow");

namespace
{
#if WITH_MODULAR_TEST_RUNNER
	TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs& Args)
	{
		// The runner's own tab manager needs this tab as its owner, so the content cannot be built inline.
		const TSharedRef<SDockTab> RunnerTab = SNew(SDockTab).TabRole(NomadTab);

		RunnerTab->SetContent(SNew(SModularTestRunnerWindow).OwnerTab(RunnerTab));

		return RunnerTab;
	}
#endif // WITH_MODULAR_TEST_RUNNER
}

void FModularTestRunnerUIModule::StartupModule()
{
	FModularTestRunnerStyle::Initialize();
	
	if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
	{
#if WITH_MODULAR_TEST_RUNNER
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
			TabName,
			FOnSpawnTab::CreateStatic(SpawnTab))
			.SetDisplayName(LOCTEXT("TabTitle", "Modular Tests Runner"))
			.SetTooltipText(LOCTEXT("TabTooltip", "Browse and run ModularTestFramework tests."))
			.SetIcon(FSlateIcon(FModularTestRunnerStyle::Get().GetStyleSetName(), "ModularTestRunner.TabIcon"))
			.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory());
#endif // WITH_MODULAR_TEST_RUNNER
	}
}

void FModularTestRunnerUIModule::ShutdownModule()
{
	if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
	{
#if WITH_MODULAR_TEST_RUNNER
		// An open runner tab holds widget callbacks into this module, so it closes before the module goes away
		if (const TSharedPtr<SDockTab> OpenTab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TabName)))
		{
			OpenTab->RequestCloseTab();
		}
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
#endif // WITH_MODULAR_TEST_RUNNER
	}

	FModularTestRunnerStyle::Shutdown();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FModularTestRunnerUIModule, ModularTestRunnerUI)