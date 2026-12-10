// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for the UAF Verse type editor glue (UAFVerseTypeEditor plugin).

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "AnimNextTest.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Toolkits/IToolkit.h"
#include "UAFTestsUtilities.h"
#include "UObject/StrongObjectPtr.h"

#include "UAFCoverageCommon.h"

TEST_CLASS(FUAFVerseTests, "Animation.UAF.Coverage.Verse")
{
	AFTER_EACH()
	{
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// UAFVerseTypeEditor is a restricted plugin that UAFTestSuites lists as optional, so builds without it skip these tests
	bool IsVerseTypeEditorAvailable()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UAFVerseTypeEditor"));
		if (!Plugin.IsValid() || !Plugin->IsEnabled())
		{
			TestRunner->AddInfo(TEXT("Skipped: the UAFVerseTypeEditor plugin is not available or not enabled in this build"));
			return false;
		}
		return true;
	}

	// CovID: G4-182 - UAFVerseTypeEditor is enabled and registers its panel cvar and digest command. The cvar defaults to
	// false in code (UAFVerseTypeGlueModule.cpp) and is read once in StartupModule, so toggling it only takes effect after
	// a restart; AnimSandbox turns it on through DefaultEditor.ini.
	TEST_METHOD(VerseTypeGlueEnabledWithPanelCVarAndDigestCommand)
	{
		if (!IsVerseTypeEditorAvailable())
		{
			return;
		}
		ASSERT_THAT(IsTrue(FModuleManager::Get().IsModuleLoaded(TEXT("UAFVerseTypeGlue")), TEXT("UAFVerseTypeGlue (UAFVerseTypeEditor plugin) is loaded")));
		IConsoleVariable* EnablePanels = IConsoleManager::Get().FindConsoleVariable(TEXT("UAF.VerseTypeGlue.EnablePanels"));
		ASSERT_THAT(IsNotNull(EnablePanels, TEXT("UAF.VerseTypeGlue.EnablePanels exists")));
		ASSERT_THAT(IsNotNull(IConsoleManager::Get().FindConsoleObject(TEXT("UAF.VerseTypeGlue.RebuildDigest")), TEXT("UAF.VerseTypeGlue.RebuildDigest exists")));
	}

#if UAF_COVERAGE_KNOWN_BUGS
	// KNOWN BUG (G4-182): opening any UAF System in its editor with UAF.VerseTypeGlue.EnablePanels=1 fires
	//   Ensure condition failed: ViewedType != nullptr  [VerseTypeEditor/Private/VerseClassTypeAdapterDetails.cpp:40]
	//   "Type adapter must supply a generated type or parent type."
	// from SUAFVerseAssetPanel::RebuildContent (SUAFVerseAssetPanel.cpp:77) -> FVariablesTabFactory::CreateTabBody ->
	// FVerseTypeEditorModule::CreateVariableEditor, when the System has no generated Verse type (any /Game System in a project
	// whose /Game content is not digested, e.g. AnimSandbox; reproduced for both a transient System and one saved under /Game
	// followed by UAF.VerseTypeGlue.RebuildDigest). Repro: AnimSandbox, create a UAF System, open it.
	// The panel should handle a missing generated type instead of ensuring.
	// CovID: G4-182 - UAFVerseTypeEditor embeds 'Class Settings' and 'Verse Variables' tabs in the UAF System (workspace)
	// editor when UAF.VerseTypeGlue.EnablePanels is on. Note (source, UAFVerseTypeGlueModule.cpp): the cvar defaults to
	// false in code and is read once in StartupModule, so "EnablePanels 0 hides them" only takes effect after a restart;
	// AnimSandbox enables it through config. The test asserts the tab spawners agree with the cvar value at startup.
	TEST_METHOD(VersePanelsRegisteredInSystemEditorPerCVar)
	{
		if (!IsVerseTypeEditorAvailable())
		{
			return;
		}
		ASSERT_THAT(IsTrue(FModuleManager::Get().IsModuleLoaded(TEXT("UAFVerseTypeGlue")), TEXT("UAFVerseTypeGlue (UAFVerseTypeEditor plugin) is loaded")));

		IConsoleVariable* EnablePanels = IConsoleManager::Get().FindConsoleVariable(TEXT("UAF.VerseTypeGlue.EnablePanels"));
		ASSERT_THAT(IsNotNull(EnablePanels, TEXT("UAF.VerseTypeGlue.EnablePanels exists")));
		ASSERT_THAT(IsNotNull(IConsoleManager::Get().FindConsoleObject(TEXT("UAF.VerseTypeGlue.RebuildDigest")), TEXT("UAF.VerseTypeGlue.RebuildDigest exists")));
		const bool bPanelsEnabled = EnablePanels->GetBool();

		UUAFSystem* System = Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		ASSERT_THAT(IsNotNull(System, TEXT("UAF System created")));
		TStrongObjectPtr<UUAFSystem> KeepSystem(System);

		UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		ASSERT_THAT(IsTrue(AssetEditors->OpenEditorForAsset(System), TEXT("The UAF System opens in its editor")));
		ON_SCOPE_EXIT { AssetEditors->CloseAllEditorsForAsset(System); };

		IAssetEditorInstance* Editor = AssetEditors->FindEditorForAsset(System, /*bFocusIfOpen*/ false);
		ASSERT_THAT(IsNotNull(Editor, TEXT("The open editor is found")));
		const TSharedPtr<FTabManager> TabManager = Editor->GetAssociatedTabManager();
		ASSERT_THAT(IsTrue(TabManager.IsValid(), TEXT("The editor has a tab manager")));

		const bool bHasClassSettings = TabManager->HasTabSpawner(TEXT("VerseTypeAssetInterop_ClassSettingsTab"));
		const bool bHasVariables = TabManager->HasTabSpawner(TEXT("VerseTypeAssetInterop_VariablesTab"));
		ASSERT_THAT(AreEqual(bPanelsEnabled, bHasClassSettings, FString::Printf(TEXT("'Class Settings' tab present == EnablePanels (%d)"), bPanelsEnabled ? 1 : 0)));
		ASSERT_THAT(AreEqual(bPanelsEnabled, bHasVariables, FString::Printf(TEXT("'Verse Variables' tab present == EnablePanels (%d)"), bPanelsEnabled ? 1 : 0)));
	}

#endif // UAF_COVERAGE_KNOWN_BUGS
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
