// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosVDSceneQueryBrowserTab.h"

#include "ChaosVDStyle.h"
#include "EditorModeManager.h"
#include "Widgets/SChaosVDMainTab.h"
#include "Widgets/SChaosVDSceneQueryBrowser.h"

#define LOCTEXT_NAMESPACE "ChaosVisualDebugger"

FChaosVDSceneQueryBrowserTab::~FChaosVDSceneQueryBrowserTab()
{
}

TSharedRef<SDockTab> FChaosVDSceneQueryBrowserTab::HandleTabSpawnRequest(const FSpawnTabArgs& Args)
{
	TSharedRef<SDockTab> SceneQueryBrowserTab =
	SNew(SDockTab)
	.TabRole(ETabRole::PanelTab)
	.Label(LOCTEXT("SceneQueryBrowserTab", "Scene Query Browser"))
	.ToolTipText(LOCTEXT("SceneQueryBrowserTabTabTip", "Shows all recorded scene queries for the current frame, and allows you to select them or play then in order"));

	if (const TSharedPtr<SChaosVDMainTab> MainTabPtr = OwningTabWidget.Pin())
	{
		SceneQueryBrowserTab->SetContent
		(
			SAssignNew(SceneQueryBrowser, SChaosVDSceneQueryBrowser, GetChaosVDScene(), MainTabPtr->GetEditorModeManager().AsWeak())
		);
	}
	else
	{
		SceneQueryBrowserTab->SetContent(GenerateErrorWidget());
	}

	SceneQueryBrowserTab->SetTabIcon(FChaosVDStyle::Get().GetBrush("SceneQueriesInspectorIcon"));

	HandleTabSpawned(SceneQueryBrowserTab);

	return SceneQueryBrowserTab;
}

void FChaosVDSceneQueryBrowserTab::HandleTabClosed(TSharedRef<SDockTab> InTabClosed)
{
	FChaosVDTabSpawnerBase::HandleTabClosed(InTabClosed);
}

#undef LOCTEXT_NAMESPACE
