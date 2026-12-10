// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "AIAssistantToolset.h"
#include "AIAssistantTestFlags.h"

#include "Editor.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS

// GetDockedContextForWindow constructs real windows, so it needs a non-null RHI like the
// SlateQuerier specs.
BEGIN_DEFINE_SPEC(FAssistantDockContextSpec, "AIAssistant.Toolsets.DockContext",
	AIAssistantTest::Flags | EAutomationTestFlags::NonNullRHI)
END_DEFINE_SPEC(FAssistantDockContextSpec)

void FAssistantDockContextSpec::Define()
{
	// A window without UE tabs or an editor produces no context.
	It("Returns empty for an unrelated window.", [this]()
	{
		TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(TEXT("DockContext Test Window")))
			.ClientSize(FVector2D(400, 200));
		FSlateApplication::Get().AddWindow(Window);
		Window->SetContent(SNew(STextBlock).Text(FText::FromString(TEXT("not an editor"))));

		const FAIAssistantDockContext Context = UAIAssistantToolset::GetDockedContextForWindow(Window);

		TestNull(TEXT("Asset"), Context.Asset.Get());
		TestTrue(TEXT("No toolkit name"), Context.ToolkitName.IsEmpty());
		TestTrue(TEXT("No host tab"), Context.HostTabName.IsEmpty());
		TestTrue(TEXT("No foreground tabs"), Context.ForegroundTabNames.IsEmpty());

		FSlateApplication::Get().RequestDestroyWindow(Window);
	});

	It("Reports host and panel tabs in a nomad window with no asset editor.", [this]()
	{
		TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(TEXT("DockContext Nomad Window")))
			.ClientSize(FVector2D(400, 200));
		FSlateApplication::Get().AddWindow(Window);
		Window->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			[
				SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				.Label(FText::FromString(TEXT("Test Tool")))
			]
			+ SVerticalBox::Slot()
			[
				SNew(SDockTab)
				.TabRole(ETabRole::PanelTab)
				.Label(FText::FromString(TEXT("Tool Panel")))
			]);

		const FAIAssistantDockContext Context = UAIAssistantToolset::GetDockedContextForWindow(Window);

		TestNull(TEXT("No edited asset"), Context.Asset.Get());
		TestTrue(TEXT("No toolkit"), Context.ToolkitName.IsEmpty());
		TestEqual(TEXT("Host tab"), Context.HostTabName, FString(TEXT("Test Tool")));
		TestEqual(TEXT("Foreground tab count"), Context.ForegroundTabNames.Num(), 2);
		TestTrue(TEXT("Nomad tab is reported"), Context.ForegroundTabNames.Contains(TEXT("Test Tool")));
		TestTrue(TEXT("Panel tab is reported"), Context.ForegroundTabNames.Contains(TEXT("Tool Panel")));

		FSlateApplication::Get().RequestDestroyWindow(Window);
	});

	It("Excludes background tabs and follows the foreground tab in each stack.", [this]()
	{
		TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(FText::FromString(TEXT("DockContext Tab Stack Window")))
			.ClientSize(FVector2D(400, 200));
		FSlateApplication::Get().AddWindow(Window);
		const TSharedPtr<SDockTab> PreviousActiveTab = FGlobalTabmanager::Get()->GetActiveTab();
		TSharedRef<SDockTab> FirstTab = SNew(SDockTab)
			.TabRole(ETabRole::PanelTab)
			.Label(FText::FromString(TEXT("First Panel")));
		TSharedRef<SDockTab> SecondTab = SNew(SDockTab)
			.TabRole(ETabRole::PanelTab)
			.Label(FText::FromString(TEXT("Second Panel")));
		TSharedRef<SDockTab> OwnerTab = SNew(SDockTab).TabRole(ETabRole::NomadTab);
		TSharedRef<FTabManager> TabManager = FGlobalTabmanager::Get()->NewTabManager(OwnerTab);
		TabManager->RegisterTabSpawner("DockContextFirstPanel", FOnSpawnTab::CreateLambda(
			[FirstTab](const FSpawnTabArgs&)
			{
				return FirstTab;
			}));
		TabManager->RegisterTabSpawner("DockContextSecondPanel", FOnSpawnTab::CreateLambda(
			[SecondTab](const FSpawnTabArgs&)
			{
				return SecondTab;
			}));
		TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("DockContextTestLayout")
			->AddArea(FTabManager::NewPrimaryArea()
				->Split(FTabManager::NewStack()
					->AddTab("DockContextFirstPanel", ETabState::OpenedTab)
					->AddTab("DockContextSecondPanel", ETabState::OpenedTab)
					->SetForegroundTab(FTabId("DockContextFirstPanel"))));
		TSharedPtr<SWidget> RestoredLayout = TabManager->RestoreFrom(Layout, Window);
		if (!TestTrue(TEXT("Tab layout restored"), RestoredLayout.IsValid()))
		{
			FSlateApplication::Get().RequestDestroyWindow(Window);
			return;
		}
		Window->SetContent(RestoredLayout.ToSharedRef());

		FAIAssistantDockContext Context = UAIAssistantToolset::GetDockedContextForWindow(Window);
		TestEqual(TEXT("One foreground tab"), Context.ForegroundTabNames.Num(), 1);
		TestTrue(TEXT("First panel is foreground"), Context.ForegroundTabNames.Contains(TEXT("First Panel")));
		TestFalse(TEXT("Second panel is background"), Context.ForegroundTabNames.Contains(TEXT("Second Panel")));

		SecondTab->ActivateInParent(ETabActivationCause::SetDirectly);
		Context = UAIAssistantToolset::GetDockedContextForWindow(Window);
		TestEqual(TEXT("One foreground tab after switching"), Context.ForegroundTabNames.Num(), 1);
		TestTrue(TEXT("Second panel is now foreground"), Context.ForegroundTabNames.Contains(TEXT("Second Panel")));
		TestFalse(TEXT("First panel is now background"), Context.ForegroundTabNames.Contains(TEXT("First Panel")));
		FGlobalTabmanager::Get()->SetActiveTab(PreviousActiveTab);

		FSlateApplication::Get().RequestDestroyWindow(Window);
	});

	// Docked in the level editor's window: the edited world is reported as the asset. This exercises
	// the level-editor branch, which is not reachable through the asset-editor (GetAllEditedAssets) path.
	It("Reports the editor world when docked in the level editor window.", [this]()
	{
		FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
		if (!TestNotNull(TEXT("LevelEditor module"), LevelEditorModule))
		{
			return;
		}

		TSharedPtr<SDockTab> LevelEditorTab = LevelEditorModule->GetLevelEditorInstanceTab().Pin();
		if (!TestTrue(TEXT("Level editor tab is open"), LevelEditorTab.IsValid()))
		{
			return;
		}

		TSharedPtr<SWindow> LevelEditorWindow = FSlateApplication::Get().FindWidgetWindow(LevelEditorTab.ToSharedRef());
		if (!TestTrue(TEXT("Level editor has a window"), LevelEditorWindow.IsValid()))
		{
			return;
		}

		const FAIAssistantDockContext Context = UAIAssistantToolset::GetDockedContextForWindow(LevelEditorWindow.ToSharedRef());

		UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
		TestEqual(TEXT("Asset is the editor world"), Context.Asset.Get(), static_cast<UObject*>(EditorWorld));
		TestEqual(TEXT("Toolkit name is the level editor"), Context.ToolkitName, FString(TEXT("Level Editor")));
		if (LevelEditorTab->IsForeground())
		{
			TestEqual(TEXT("Level editor host tab"), Context.HostTabName, LevelEditorTab->GetTabLabel().ToString());
			TestFalse(TEXT("Level editor foreground tabs"), Context.ForegroundTabNames.IsEmpty());
		}
	});

	// Integration: open a real asset editor, resolve its window, and confirm the edited asset is the
	// one reported. Uses an always-available engine asset so the test is self-contained.
	It("Reports the edited asset when docked in an asset editor window.", [this]()
	{
		UObject* Asset = LoadObject<UObject>(nullptr, TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"));
		if (!TestNotNull(TEXT("Loaded test asset"), Asset))
		{
			return;
		}

		UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		if (!TestNotNull(TEXT("AssetEditorSubsystem"), Subsystem))
		{
			return;
		}

		Subsystem->OpenEditorForAsset(Asset);
		// bFocusIfOpen brings the editor to the foreground so its window resolves to its sub-tab-manager.
		IAssetEditorInstance* Editor = Subsystem->FindEditorForAsset(Asset, /*bFocusIfOpen=*/true);
		if (!TestNotNull(TEXT("Asset editor opened"), Editor))
		{
			return;
		}

		bool bResolvedWindow = false;
		if (TSharedPtr<FTabManager> TabManager = Editor->GetAssociatedTabManager())
		{
			if (TSharedPtr<SDockTab> OwnerTab = TabManager->GetOwnerTab())
			{
				if (TSharedPtr<SWindow> AssetWindow = FSlateApplication::Get().FindWidgetWindow(OwnerTab.ToSharedRef()))
				{
					const FAIAssistantDockContext Context = UAIAssistantToolset::GetDockedContextForWindow(AssetWindow.ToSharedRef());
					TestEqual(TEXT("Asset matches the opened editor"), Context.Asset.Get(), Asset);
					TestFalse(TEXT("Toolkit name is set"), Context.ToolkitName.IsEmpty());
					TestEqual(TEXT("Asset editor host tab"), Context.HostTabName, OwnerTab->GetTabLabel().ToString());
					TestFalse(TEXT("Asset editor foreground tabs"), Context.ForegroundTabNames.IsEmpty());
					bResolvedWindow = true;
				}
			}
		}
		TestTrue(TEXT("Resolved the asset editor window"), bResolvedWindow);

		Subsystem->CloseAllEditorsForAsset(Asset);
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
