// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlSlateModule.h"
#include "LoreSourceControlBranchHistory.h"
#include "LoreSourceControlStyle.h"
#include "SLoreSourceControlSlateGallery.h"
#include "SLoreSourceControlConflictResolution.h"
#include "SLoreSourceControlBranchHistory.h"
#include "SLoreSourceControlBranchExplorer.h"
#include "LoreSourceControlWeb.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "LoreSourceControlSlate"



void FLoreSourceControlSlateModule::StartupModule()
{
	// The file system custom scheme is registered just prior to SWebBrowser instantiation.
	
	// The style sets are created on first usage.
}

void FLoreSourceControlSlateModule::ShutdownModule()
{
	LoreSourceControlWeb::UnregisterUrcFileSystemCustomScheme();

	FLoreSourceControlBranchHistoryExpanderStyle::Shutdown();
	FLoreSourceControlBranchHistoryStyle::Shutdown();
}

void FLoreSourceControlSlateModule::RegisterTabSpawner(const TSharedPtr<FWorkspaceItem>& WorkspaceGroup)
{
#if !UE_BUILD_SHIPPING
	if (bHasRegisteredTabSpawners)
	{
		UnregisterTabSpawner();
	}

	bHasRegisteredTabSpawners = true;

	auto SpawnTab =
		[] (const FSpawnTabArgs&) -> TSharedRef<SDockTab>
		{
			return SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				[
					MakeLoreSourceControlSlateGallery()
				];
		};

	FTabSpawnerEntry& SpawnerEntry = FGlobalTabmanager::Get()->RegisterNomadTabSpawner("LoreSourceControlSlate", FOnSpawnTab::CreateLambda(SpawnTab))
		.SetDisplayName(LOCTEXT("LoreSourceControlSlateTitle", "Lore"))
		.SetTooltipText(LOCTEXT("LoreSourceControlSlateTooltipText", "Open the Lore tab."));

	if (WorkspaceGroup.IsValid())
	{
		SpawnerEntry.SetGroup(WorkspaceGroup.ToSharedRef());
	}
#endif // #if !UE_BUILD_SHIPPING
}

void FLoreSourceControlSlateModule::UnregisterTabSpawner()
{
#if !UE_BUILD_SHIPPING
	bHasRegisteredTabSpawners = false;

	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner("LoreSourceControlSlate");
#endif // #if !UE_BUILD_SHIPPING
}

TSharedPtr<SWidget> FLoreSourceControlSlateModule::MakeConflictResolutionWidget(const TSharedPtr<ILoreSourceControlConflictResolutionController>& Controller)
{
	return MakeLoreSourceControlConflictResolution(Controller);
}

TSharedPtr<SWidget> FLoreSourceControlSlateModule::MakeBranchHistoryWidget(const TSharedPtr<ILoreSourceControlBranchHistoryController>& Controller)
{
	return MakeLoreSourceControlBranchHistory(Controller);
}

TSharedPtr<SWidget> FLoreSourceControlSlateModule::MakeBranchExplorerWidget(const TSharedPtr<ILoreSourceControlBranchExplorerController>& Controller, bool bIsDrawer)
{
	if (bIsDrawer)
	{
		if (BranchExplorerDrawer.IsValid())
		{
			return MakeBranchExplorerDrawerHost();
		}
	}

	return MakeLoreSourceControlBranchExplorer(Controller, bIsDrawer);
}

TSharedRef<SWidget> FLoreSourceControlSlateModule::MakeBranchExplorerDrawerHost()
{
	// The drawer is registered on every status bar, so a second bar can ask for the explorer while the
	// first is still animating out, and a widget can only be parented once. Rebuilding it would restart
	// CEF and re-traverse the branch graph against lorelib, so the live widget is moved instead.
	// SWebBrowserView re-detects its paint window every frame, so the browser follows on its own.
	if (BranchExplorerDrawerHost.IsValid())
	{
		BranchExplorerDrawerHost->SetContent(SNullWidget::NullWidget);
	}

	BranchExplorerDrawerHost = SNew(SBox)
		[
			BranchExplorerDrawer.ToSharedRef()
		];

	return BranchExplorerDrawerHost.ToSharedRef();
}

void FLoreSourceControlSlateModule::CreateBranchExplorerDrawer(const TSharedPtr<ILoreSourceControlBranchExplorerController>& Controller)
{
	BranchExplorerDrawer = MakeLoreSourceControlBranchExplorer(Controller, /*bIsDrawer*/true);
}

void FLoreSourceControlSlateModule::DestroyBranchExplorerDrawer()
{
	if (BranchExplorerDrawerHost.IsValid())
	{
		BranchExplorerDrawerHost->SetContent(SNullWidget::NullWidget);
		BranchExplorerDrawerHost.Reset();
	}

	BranchExplorerDrawer.Reset();
}

IMPLEMENT_MODULE(FLoreSourceControlSlateModule, LoreSourceControlSlate);

#undef LOCTEXT_NAMESPACE
