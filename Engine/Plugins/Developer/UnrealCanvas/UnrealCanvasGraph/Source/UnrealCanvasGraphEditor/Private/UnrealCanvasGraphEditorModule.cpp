// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasGraphEditorModule.h"

#include "EdGraphUtilities.h"
#include "Framework/Docking/TabManager.h"
#include "UnrealCanvasGraphCommands.h"
#include "UnrealCanvasGraphNodeFactory.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "Styling/AppStyle.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SUnrealCanvasBoardBrowser.h"
#include "Widgets/SUnrealCanvasFaceDesigner.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

DEFINE_LOG_CATEGORY(LogUnrealCanvasGraphEditor);

#define LOCTEXT_NAMESPACE "FUnrealCanvasGraphEditorModule"

const FName FUnrealCanvasGraphEditorModule::CanvasTabId(TEXT("UnrealCanvasNativeCanvas"));
const FName FUnrealCanvasGraphEditorModule::FaceDesignerTabId(TEXT("UnrealCanvasFaceDesigner"));

void FUnrealCanvasGraphEditorModule::StartupModule()
{
	// Resolve the preview registry once at startup. This module never names a concrete viewer, so
	// the count is also the honest answer to "what can this editor display?" for diagnostics and
	// for the agent-driven test harness.
	const int32 NumFactories = FUnrealCanvasPreviewWidgetRegistry::Get().GetRegisteredFactoryNames().Num();
	UE_LOGF(LogUnrealCanvasGraphEditor, Log, "[UnrealCanvasGraphEditor] Started; %d preview factories registered.", NumFactories);

	// Commands are registered here rather than lazily in the widget: TCommands binds into the input
	// bindings editor, so registering once per module keeps the keys visible in Editor Preferences
	// and remappable, instead of being a hardcoded chord the user cannot find.
	if (FSlateApplication::IsInitialized())
	{
		FUnrealCanvasGraphCommands::Register();
	}

	// Without this, Unreal Canvas nodes draw as default Blueprint nodes: right size for a function call,
	// wrong for a canvas whose whole point is that a node shows what it produced.
	NodeFactory = MakeShared<FUnrealCanvasGraphNodeFactory>();
	FEdGraphUtilities::RegisterVisualNodeFactory(NodeFactory);

	RegisterTab();
}

void FUnrealCanvasGraphEditorModule::ShutdownModule()
{
	UnregisterTab();

	if (NodeFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualNodeFactory(NodeFactory);
		NodeFactory.Reset();
	}

	if (FSlateApplication::IsInitialized())
	{
		FUnrealCanvasGraphCommands::Unregister();
	}
}

void FUnrealCanvasGraphEditorModule::RegisterTab()
{
	// Slate is not available in a commandlet or a -nullrhi automation run, and registering a tab
	// spawner there would fail on the tab manager rather than doing nothing.
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		CanvasTabId,
		FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&) -> TSharedRef<SDockTab>
		{
			return SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				[
					SNew(SUnrealCanvasBoardBrowser)
				];
		}))
		// "(Native)" is deliberate: this tab and UnrealCanvasBridge's web tab coexist on purpose during
		// the transition, and a user needs to know which one they are looking at.
		.SetDisplayName(LOCTEXT("CanvasTabTitle", "Unreal Canvas (Native)"))
		.SetTooltipText(LOCTEXT("CanvasTabTooltip", "Native Slate canvas editor, backed by the Unreal Canvas server."))
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory());

	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		FaceDesignerTabId,
		FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&) -> TSharedRef<SDockTab>
		{
			return SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				[
					SNew(SUnrealCanvasFaceDesigner)
				];
		}))
		.SetDisplayName(LOCTEXT("FaceDesignerTabTitle", "Unreal Canvas Face Designer"))
		.SetTooltipText(LOCTEXT("FaceDesignerTabTooltip",
			"Arrange a workflow node's face. Reads real canvases; does not save yet."))
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Layout"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory());
}

void FUnrealCanvasGraphEditorModule::UnregisterTab()
{
	if (FSlateApplication::IsInitialized())
	{
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(CanvasTabId);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FaceDesignerTabId);
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUnrealCanvasGraphEditorModule, UnrealCanvasGraphEditor)
