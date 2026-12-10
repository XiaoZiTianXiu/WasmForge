// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlDrawerManager.h"

#include "Delegates/Delegate.h"
#include "Editor.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxExtender.h"
#include "ILoreSourceControlSlateModule.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ISourceControlWindowsModule.h"
#include "LevelEditor.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "LoreSourceControlBranchExplorerController.h"
#include "SourceControlProviders.h"
#include "StatusBarSubsystem.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "SWidgetDrawer.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Toolkits/IToolkit.h"
#include "Toolkits/IToolkitHost.h"
#include "Toolkits/ToolkitManager.h"

namespace
{

static bool gOptimizeBranchExplorerDrawer = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeBranchExplorerDrawer(
	TEXT("Lore.Optimize.BranchExplorerDrawer"),
	gOptimizeBranchExplorerDrawer,
	TEXT("Enables optimization for the branch explorer drawer."));

/** Identifies FSourceControlCommands::ViewBranchExplorer, which is private to the StatusBar module. */
const FName SourceControlBindingContextName("SourceControl");
const FName ViewBranchExplorerCommandName("ViewBranchExplorer");

UStatusBarSubsystem* GetStatusBarSubsystem()
{
	return GEditor ? GEditor->GetEditorSubsystem<UStatusBarSubsystem>() : nullptr;
}

UAssetEditorSubsystem* GetAssetEditorSubsystem()
{
	return GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
}

}

FLoreSourceControlDrawerManager::FLoreSourceControlDrawerManager()
{
}

FLoreSourceControlDrawerManager::~FLoreSourceControlDrawerManager()
{
	UnregisterProviderChangedHandler();
	UnregisterStatusBarRebuiltHandler();
	UnregisterAssetEditorHandlers();
}

void FLoreSourceControlDrawerManager::RegisterStatusBarDrawers()
{
	// Editor reloads like loading a layout will re-create the StatusBar, in such case
	// we need to re-register our drawer
	RegisterStatusBarRebuiltHandler();
	RegisterProviderChangedHandler();
	RegisterAssetEditorHandlers();
	AddStatusBarDrawers();
}

void FLoreSourceControlDrawerManager::UnRegisterStatusBarDrawers()
{
	UnregisterProviderChangedHandler();
	UnregisterAssetEditorHandlers();
}

void FLoreSourceControlDrawerManager::ToggleBranchExplorerDrawer()
{
	if (UStatusBarSubsystem* StatusBar = GetStatusBarSubsystem())
	{
		StatusBar->TryToggleDrawer(LoreSourceControlBranchExplorerDrawerName);
	}
}

void FLoreSourceControlDrawerManager::RegisterAssetEditorHandlers()
{
	if (UAssetEditorSubsystem* AssetEditorSubsystem = GetAssetEditorSubsystem())
	{
		AssetOpenedInEditorHandle = AssetEditorSubsystem->OnAssetOpenedInEditor().AddRaw(
			this, &FLoreSourceControlDrawerManager::OnAssetOpenedInEditor
		);
	}

	TArray<FAssetEditorExtender>& ExtenderDelegates = FAssetEditorToolkit::GetSharedMenuExtensibilityManager()->GetExtenderDelegates();
	AssetEditorExtenderHandle = ExtenderDelegates.Add_GetRef(
		FAssetEditorExtender::CreateRaw(this, &FLoreSourceControlDrawerManager::ExtendAssetEditorToolkit)
	).GetHandle();
}

void FLoreSourceControlDrawerManager::UnregisterAssetEditorHandlers()
{
	if (AssetOpenedInEditorHandle.IsValid())
	{
		if (UAssetEditorSubsystem* AssetEditorSubsystem = GetAssetEditorSubsystem())
		{
			AssetEditorSubsystem->OnAssetOpenedInEditor().Remove(AssetOpenedInEditorHandle);
		}
		AssetOpenedInEditorHandle.Reset();
	}

	if (AssetEditorExtenderHandle.IsValid())
	{
		TArray<FAssetEditorExtender>& ExtenderDelegates = FAssetEditorToolkit::GetSharedMenuExtensibilityManager()->GetExtenderDelegates();
		ExtenderDelegates.RemoveAll(
			[this](const FAssetEditorExtender& Delegate) { return Delegate.GetHandle() == AssetEditorExtenderHandle; }
		);
		AssetEditorExtenderHandle.Reset();
	}
}

void FLoreSourceControlDrawerManager::OnAssetOpenedInEditor(UObject* Asset, IAssetEditorInstance* /* EditorInstance */)
{
	const TSharedPtr<IToolkit> Toolkit = FToolkitManager::Get().FindEditorForAsset(Asset);
	if (!Toolkit.IsValid() || !Toolkit->IsHosted())
	{
		return;
	}

	const TSharedRef<IToolkitHost> ToolkitHost = Toolkit->GetToolkitHost();
	const FName StatusBarName = ToolkitHost->GetStatusBarName();

	// World-centric toolkits report the level editor's bar, which is registered against separately.
	if (StatusBarName.IsNone() || StatusBarName == LoreSourceControlBranchExplorerParentStatusBarName)
	{
		return;
	}

	PruneClosedAssetEditors();
	AssetEditorStatusBars.Add(StatusBarName, ToolkitHost);

	if (ISourceControlModule::Get().GetProvider().GetName() == SourceControlProviders::GetLoreProviderName())
	{
		AddStatusBarDrawer(StatusBarName);
	}
}

TSharedRef<FExtender> FLoreSourceControlDrawerManager::ExtendAssetEditorToolkit(const TSharedRef<FUICommandList> ToolkitCommands, const TArray<UObject*> /* EditedObjects */)
{
	const TSharedPtr<const FUICommandInfo> ViewBranchExplorer =
		FInputBindingManager::Get().FindCommandInContext(SourceControlBindingContextName, ViewBranchExplorerCommandName);

	if (ViewBranchExplorer.IsValid() && !ToolkitCommands->IsActionMapped(ViewBranchExplorer))
	{
		// Routed through the same entry point as the status bar menu entry so both invocations behave alike.
		ToolkitCommands->MapAction(
			ViewBranchExplorer,
			FExecuteAction::CreateLambda([]() { ISourceControlWindowsModule::Get().ShowBranchExplorerTab(); }),
			FCanExecuteAction::CreateLambda([]() { return ISourceControlWindowsModule::Get().CanShowBranchExplorerTab(); })
		);
	}

	return MakeShared<FExtender>();
}

void FLoreSourceControlDrawerManager::PruneClosedAssetEditors()
{
	for (auto It = AssetEditorStatusBars.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void FLoreSourceControlDrawerManager::RegisterProviderChangedHandler()
{
	SourceControlProviderChangedHandle = ISourceControlModule::Get().RegisterProviderChanged(
		FSourceControlProviderChanged::FDelegate::CreateRaw(this, &FLoreSourceControlDrawerManager::OnSourceControlProviderChanged)
	);
}

void FLoreSourceControlDrawerManager::UnregisterProviderChangedHandler()
{
	ISourceControlModule::Get().UnregisterProviderChanged(SourceControlProviderChangedHandle);
	SourceControlProviderChangedHandle.Reset();
}

void FLoreSourceControlDrawerManager::OnSourceControlProviderChanged(ISourceControlProvider& OldProvider, ISourceControlProvider& NewProvider)
{
	const TCHAR* LoreProviderName = SourceControlProviders::GetLoreProviderName();
	const bool bRegisterMenuExtensions = NewProvider.GetName() == LoreProviderName && OldProvider.GetName() != LoreProviderName;
	const bool bUnregisterMenuExtensions = NewProvider.GetName() != LoreProviderName && OldProvider.GetName() == LoreProviderName;
	
	if (bRegisterMenuExtensions)
	{
		// Switched to Lore Source Control Provider: Register Lore-specific extensions
		AddStatusBarDrawers();
	}
	else if (bUnregisterMenuExtensions)
	{
		// Switched to a different Source Control Provider: Unregister Lore-specific extensions
		RemoveStatusBarDrawers();
	}
}

void FLoreSourceControlDrawerManager::RegisterStatusBarRebuiltHandler()
{
	FLevelEditorModule& LevelEditor = FModuleManager::Get().LoadModuleChecked<FLevelEditorModule>("LevelEditor");
	StatusBarRebuiltHandle = LevelEditor.OnLevelEditorCreated().AddLambda([this](TSharedPtr<ILevelEditor>)
		{
			OnStatusBarRebuilt();
		});
}

void FLoreSourceControlDrawerManager::UnregisterStatusBarRebuiltHandler()
{
	FLevelEditorModule& LevelEditor = FModuleManager::Get().LoadModuleChecked<FLevelEditorModule>("LevelEditor");
	LevelEditor.OnLevelEditorCreated().Remove(StatusBarRebuiltHandle);
	StatusBarRebuiltHandle.Reset();
}

void FLoreSourceControlDrawerManager::OnStatusBarRebuilt()
{
	AddStatusBarDrawers();
}

FWidgetDrawerConfig FLoreSourceControlDrawerManager::MakeBranchExplorerDrawerConfig()
{
	FWidgetDrawerConfig DrawerConfig(LoreSourceControlBranchExplorerDrawerName);
	DrawerConfig.ButtonText = FText::FromString(TEXT("Branch Explorer"));
	DrawerConfig.Icon = FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorerTab");
	DrawerConfig.GetDrawerButtonVisibilityDelegate.BindLambda([](FName) {
			return EVisibility::Collapsed;
		});
	DrawerConfig.OnDrawerOpenedDelegate.BindRaw(this, &FLoreSourceControlDrawerManager::OnBranchExplorerDrawerOpened);
	DrawerConfig.GetDrawerContentDelegate.BindLambda([this]()
		{
			ILoreSourceControlSlateModule& LoreSlateModule = ILoreSourceControlSlateModule::Get();

			if (!bIsOptimizedBranchExplorerDrawer)
			{
				if (CVarLoreRevisionControlOptimizeBranchExplorerDrawer.GetValueOnGameThread())
				{
					// On open, create the re-usable branch explorer drawer to avoid repeated data fetches.
					LoreSlateModule.CreateBranchExplorerDrawer(LoreSourceControlBranchExplorerController::Get());
					bIsOptimizedBranchExplorerDrawer = true;
				}
			}

			return LoreSlateModule.MakeBranchExplorerWidget(LoreSourceControlBranchExplorerController::Get(), /*bIsDrawer*/true).ToSharedRef();
		});

	return DrawerConfig;
}

void FLoreSourceControlDrawerManager::OnBranchExplorerDrawerOpened(FName StatusBarName)
{
	OpenDrawerStatusBarName = StatusBarName;
}

TSharedPtr<FTabManager> FLoreSourceControlDrawerManager::GetTabManagerForOpenDrawer() const
{
	if (OpenDrawerStatusBarName == LoreSourceControlBranchExplorerParentStatusBarName)
	{
		if (FLevelEditorModule* LevelEditorModule = FModuleManager::LoadModulePtr<FLevelEditorModule>("LevelEditor"))
		{
			return LevelEditorModule->GetLevelEditorTabManager();
		}
	}

	// Anywhere else, dock through the global tab manager so the explorer opens in a window of its own, as the
	// content browser does. Handing it an asset editor's tab manager instead would only be redirected here for a
	// nomad tab, after a tab permission check against that editor - which restrictive mode denies per editor type.
	return FGlobalTabmanager::Get();
}

void FLoreSourceControlDrawerManager::AddStatusBarDrawer(FName StatusBarName)
{
	if (UStatusBarSubsystem* StatusBar = GetStatusBarSubsystem())
	{
		StatusBar->RegisterDrawer(StatusBarName, MakeBranchExplorerDrawerConfig());
	}
}

void FLoreSourceControlDrawerManager::AddStatusBarDrawers()
{
	// A drawer is registered per status bar name, and every standalone asset editor owns a uniquely named
	// bar, so registering against the level editor alone leaves the drawer unreachable from those windows.
	AddStatusBarDrawer(LoreSourceControlBranchExplorerParentStatusBarName);

	PruneClosedAssetEditors();
	for (const TPair<FName, TWeakPtr<IToolkitHost>>& AssetEditorStatusBar : AssetEditorStatusBars)
	{
		AddStatusBarDrawer(AssetEditorStatusBar.Key);
	}
}

void FLoreSourceControlDrawerManager::RemoveStatusBarDrawers()
{
	if (UStatusBarSubsystem* StatusBar = GetStatusBarSubsystem())
	{
		StatusBar->UnregisterDrawer(LoreSourceControlBranchExplorerParentStatusBarName, LoreSourceControlBranchExplorerDrawerName);

		for (const TPair<FName, TWeakPtr<IToolkitHost>>& AssetEditorStatusBar : AssetEditorStatusBars)
		{
			StatusBar->UnregisterDrawer(AssetEditorStatusBar.Key, LoreSourceControlBranchExplorerDrawerName);
		}
	}

	if (bIsOptimizedBranchExplorerDrawer)
	{
		if (ILoreSourceControlSlateModule* LoreSlateModule = ILoreSourceControlSlateModule::TryGet())
		{
			LoreSlateModule->DestroyBranchExplorerDrawer();
		}
		bIsOptimizedBranchExplorerDrawer = false;
	}
}
