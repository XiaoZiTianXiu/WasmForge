// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RenderResourceViewerModule.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Modules/ModuleManager.h"
#include "RHIResourceSnapshot.h"
#include "Widgets/Docking/SDockTab.h"
#include "SRenderResourceViewer.h"

#define LOCTEXT_NAMESPACE "RenderResourceViewerModule"

IMPLEMENT_MODULE(FRenderResourceViewerModule, RenderResourceViewer);

FName RenderResourceViewerTabId("RenderResourceViewer");

void FRenderResourceViewerModule::StartupModule()
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(RenderResourceViewerTabId, FOnSpawnTab::CreateRaw(this, &FRenderResourceViewerModule::CreateTab))
		.SetDisplayName(NSLOCTEXT("RenderResourceViewer", "TabTitle", "Render Resource Viewer"))
		.SetTooltipText(NSLOCTEXT("RenderResourceViewer", "TooltipText", "Open the render resource viewer."))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.UserDefinedStruct"));
}

void FRenderResourceViewerModule::ShutdownModule()
{
	if (FSlateApplication::IsInitialized())
	{
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(RenderResourceViewerTabId);
	}
}

bool FRenderResourceViewerModule::OpenSnapshotFile(const FString& Filename, FString* OutError)
{
	// Load and validate the file before opening the tab, so a failed load never causes the viewer to appear
	UE::RHIResourceSnapshot::FSnapshot Snapshot;
	if (!UE::RHIResourceSnapshot::LoadFromFile(Filename, Snapshot, OutError))
	{
		return false;
	}

	FGlobalTabmanager::Get()->TryInvokeTab(RenderResourceViewerTabId);

	const TSharedPtr<SRenderResourceViewerWidget> Window = RenderResourceViewerWindow.Pin();
	if (!Window.IsValid())
	{
		if (OutError)
		{
			*OutError = TEXT("Failed to open Render Resource Viewer window.");
		}
		return false;
	}

	Window->ApplySnapshot(MoveTemp(Snapshot));
	return true;
}

TSharedRef<SDockTab> FRenderResourceViewerModule::CreateTab(const FSpawnTabArgs& Args)
{
	const TSharedRef<SDockTab> DockTab = SNew(SDockTab).TabRole(ETabRole::NomadTab);
	TSharedRef<SRenderResourceViewerWidget> WindowRef = SNew(SRenderResourceViewerWidget, DockTab, Args.GetOwnerWindow());
	DockTab->SetContent(WindowRef);
	AssignWindow(WindowRef);
	return DockTab;
}

#undef LOCTEXT_NAMESPACE
