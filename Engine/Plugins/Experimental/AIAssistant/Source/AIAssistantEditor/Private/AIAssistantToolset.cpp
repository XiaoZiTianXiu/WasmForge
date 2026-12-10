// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantToolset.h"

#include "Containers/Array.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "IPythonScriptPlugin.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/ObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"
#include "Widgets/SWidget.h"

#include "AIAssistant.h"
#include "AIAssistantSubsystem.h"
#include "AIAssistantSlateQuerierUtilsTypeSearch.h"
#include "AIAssistantWebBrowser.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AIAssistantToolset)


namespace
{
	TArray<TSharedRef<SDockTab>> FindForegroundTabs(const TSharedRef<SWindow>& Window)
	{
		TArray<TSharedRef<SWidget>> TabWidgets;
		UE::AIAssistant::SlateQuerier::Utility::FindChildWidgetsOfType(TabWidgets, Window, "SDockTab");

		TArray<TSharedRef<SDockTab>> ForegroundTabs;
		ForegroundTabs.Reserve(TabWidgets.Num());
		for (const TSharedRef<SWidget>& TabWidget : TabWidgets)
		{
			TSharedRef<SDockTab> Tab = StaticCastSharedRef<SDockTab>(TabWidget);
			if (Tab->IsForeground())
			{
				ForegroundTabs.Add(Tab);
			}
		}
		return ForegroundTabs;
	}

	TSharedPtr<SDockTab> FindHostTab(
		const TSharedPtr<FTabManager>& TabManager,
		const TArray<TSharedRef<SDockTab>>& ForegroundTabs)
	{
		if (TabManager)
		{
			if (TSharedPtr<SDockTab> OwnerTab = TabManager->GetOwnerTab())
			{
				return OwnerTab;
			}
		}

		// Torn-off nomad tabs are presented as major tabs without an asset editor's tab manager.
		for (const TSharedRef<SDockTab>& Tab : ForegroundTabs)
		{
			if (Tab->GetVisualTabRole() == ETabRole::MajorTab)
			{
				return Tab;
			}
		}
		return nullptr;
	}

	void SetTabContext(
		FAIAssistantDockContext& OutContext,
		const TSharedRef<SWindow>& Window,
		const TSharedPtr<FTabManager>& TabManager)
	{
		const TArray<TSharedRef<SDockTab>> ForegroundTabs = FindForegroundTabs(Window);
		OutContext.ForegroundTabNames.Reserve(ForegroundTabs.Num());
		for (const TSharedRef<SDockTab>& Tab : ForegroundTabs)
		{
			OutContext.ForegroundTabNames.Add(Tab->GetTabLabel().ToString());
		}
		if (TSharedPtr<SDockTab> HostTab = FindHostTab(TabManager, ForegroundTabs))
		{
			OutContext.HostTabName = HostTab->GetTabLabel().ToString();
		}
	}
}


FAIAssistantContext UAIAssistantToolset::GetProjectContext()
{
	FAIAssistantContext CombinedContext;

	TArray<FString> EngineTips({
		TEXT("Folder paths always need to end in /"),
		TEXT("100 units is 1 meter"),
		TEXT("Screen space coordinates are normalized coordinates where 0, 0 is the upper left corner "
			 "and 1, 1 is the lower right corner."),
		TEXT("Colors with a max of 1 are LDR. No max means HDR."),
		TEXT("If you aren't sure what the user is referring to, try to see what they have selected."),
		TEXT("Class refPath is the full soft class path e.g. /Script/Engine.Actor."),
	});

	if (const UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
	{
		EngineTips.Append(Registry->GatherInstructions());
	}

	CombinedContext.UnrealContext = FString::Join(EngineTips, TEXT("\n"));

	const UAIAssistantContextProject* ProjectSettings = GetDefault<UAIAssistantContextProject>();
	if (ProjectSettings)
	{
		CombinedContext.ProjectContext = ProjectSettings->Prompt;		
	}
	const UAIAssistantContextUser* UserSettings = GetDefault<UAIAssistantContextUser>();
	if (UserSettings)
	{
		CombinedContext.UserContext = UserSettings->Prompt;		
	}
	return CombinedContext;
}

FAIAssistantDockContext UAIAssistantToolset::GetDockedContext()
{
	TSharedPtr<SAIAssistantWebBrowser> BrowserWidget =
		UAIAssistantSubsystem::GetAIAssistantModule().GetAIAssistantWebBrowserWidget();
	if (!BrowserWidget || !GEditor)
	{
		return FAIAssistantDockContext();
	}

	// The assistant lives in a panel drawer that each docking area builds and owns. FindWidgetWindow
	// returns null when the drawer is closed (the browser is detached), i.e. the assistant isn't docked.
	TSharedPtr<SWindow> HostWindow = FSlateApplication::Get().FindWidgetWindow(BrowserWidget.ToSharedRef());
	if (!HostWindow)
	{
		return FAIAssistantDockContext();
	}

	return GetDockedContextForWindow(HostWindow.ToSharedRef());
}

FAIAssistantDockContext UAIAssistantToolset::GetDockedContextForWindow(const TSharedRef<SWindow>& HostWindow)
{
	if (!GEditor)
	{
		return FAIAssistantDockContext();
	}

	// Asset editors own a sub-tab-manager that we can find via the host window.
	const TSharedPtr<FTabManager> HostTabManager = FGlobalTabmanager::Get()->GetSubTabManagerForWindow(HostWindow);
	FAIAssistantDockContext DockContext;
	SetTabContext(DockContext, HostWindow, HostTabManager);
	if (UAssetEditorSubsystem* AssetEditorSubsystem =
			HostTabManager.IsValid() ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
	{
		for (UObject* ThisEditedAsset : AssetEditorSubsystem->GetAllEditedAssets())
		{
			IAssetEditorInstance* ThisEditor = AssetEditorSubsystem->FindEditorForAsset(ThisEditedAsset, false);
			if (ThisEditor && ThisEditor->GetAssociatedTabManager() == HostTabManager)
			{
				DockContext.Asset = ThisEditedAsset;
				DockContext.ToolkitName = ThisEditor->GetEditorName().ToString();
				return DockContext;
			}
		}
	}

	// The level editor is a special case: its tab is not an asset editor, so match its window directly.
	if (FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor"))
	{
		if (TSharedPtr<SDockTab> LevelEditorTab = LevelEditorModule->GetLevelEditorInstanceTab().Pin())
		{
			if (FSlateApplication::Get().FindWidgetWindow(LevelEditorTab.ToSharedRef()) == HostWindow)
			{
				if (UObject* World = GEditor->GetEditorWorldContext().World())
				{
					DockContext.Asset = World;
					DockContext.ToolkitName = TEXT("Level Editor");
					return DockContext;
				}
			}
		}
	}

	return DockContext;
}
