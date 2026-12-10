// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/AssetPreview/IUAFAssetViewportPreview.h"

#include "AssetEditorViewportLayout.h"
#include "Engine/AssetManager.h"
#include "SceneInterface.h"
#include "Slate/SceneViewport.h"
#include "Viewports.h"

#define LOCTEXT_NAMESPACE "IUAFAssetViewportPreview"

namespace UE::UAF::Editor
{


//////////////////////////////////////////////////////////////////////////
// IUAFAssetViewportPreview

IUAFAssetViewportPreview::~IUAFAssetViewportPreview()
{
	FTSTicker::GetCoreTicker().RemoveTicker(WorldTickHandle);
}

TSharedRef<SWidget> IUAFAssetViewportPreview::OnConstructAssetPreviewWidget()
{
	using namespace UE::Workspace;

	ensure(CachedCurrentAssetData.IsAssetLoaded());
	if (ViewportWidget)
	{
		return ViewportWidget.ToSharedRef();
	}

	PreviewScene = MakeUnique<FAdvancedPreviewScene>(FPreviewScene::ConstructionValues());

	TSharedPtr<FEditorViewportClient> EditorViewportClient = MakeShared<FEditorViewportClient>(nullptr, PreviewScene.Get());
	EditorViewportClient->ViewportType = LVT_Perspective;
	EditorViewportClient->bSetListenerPosition = false;
	EditorViewportClient->SetViewLocation(FVector(0.0f, 400.0f, 200.0f));
	EditorViewportClient->SetViewRotation(EditorViewportDefs::DefaultPerspectiveViewRotation);
	EditorViewportClient->SetRealtime(true);
	EditorViewportClient->SetViewMode(VMI_Lit);
	EditorViewportClient->ToggleOrbitCamera(true);

	SAssignNew(ViewportWidget, SWorkspaceViewport)
		.AssetEditorToolkit(AssetEditorToolkitPtr.Pin())
		.ViewportClient(MoveTemp(EditorViewportClient))
		.SceneDescription(nullptr);

	OnCustomizePreviewScene(*PreviewScene.Get(), *ViewportWidget->GetViewportClient().Get());

	// Resolve the asset
	bool bAssetValidForPreview = OnSameTypeAssetSelected(CachedCurrentAssetData);
	if (bAssetValidForPreview)
	{
		// We use an engine ticker since slate tickers can pause in user interaction
		WorldTickHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateSP(this, &IUAFAssetViewportPreview::TickPreviewWorld),
			0.0f);
	}

	return ViewportWidget.ToSharedRef();
}

bool IUAFAssetViewportPreview::TickPreviewWorld(float InDeltaTime)
{
	if (PreviewScene.IsValid()
		&& ViewportWidget.IsValid()
		&& ViewportWidget->IsParentValid()
		&& ViewportWidget->IsVisible()
		&& ViewportWidget->GetVisibility() == EVisibility::Visible)
	{
		// Tick the world to update preview viewport for tooltips
		PreviewScene->GetWorld()->Tick(LEVELTICK_All, InDeltaTime);

		// Let child classes know the world has ticked
		OnPostWorldTick(InDeltaTime);

		// Realtime isn't enough to ensure our viewport updates past slate invalidation guards.
		// Manually invalidate on Tick (Similar to Persona).
		if (TSharedPtr<FEditorViewportClient> ViewportClient = ViewportWidget->GetViewportClient())
		{
			ViewportClient->Invalidate();
		}
	}

	// We never stop this timer as long as the widget exists. It will no-op if we are not visible
	// @TODO: Possibly add / remove timer as visibility changes? Consider work after a profile phase.
	return true;
}


//////////////////////////////////////////////////////////////////////////

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
