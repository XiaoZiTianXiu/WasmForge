// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/SRigMapperPreviewViewport.h"

#include "CrossRig/RigMapperPreviewScene.h"
#include "CrossRig/RigMapperPreviewViewModel.h"
#include "Editor/UnrealEdTypes.h"
#include "EditorViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Viewports.h"

void SRigMapperPreviewViewport::Construct(
	const FArguments& InArgs,
	const TSharedRef<FRigMapperPreviewScene>& InPreviewScene,
	const TSharedRef<FRigMapperPreviewViewModel>& InViewModel)
{
	PreviewScene = InPreviewScene;
	ViewModelPtr = InViewModel;

	SEditorViewport::Construct(
		SEditorViewport::FArguments()
		.IsEnabled(FSlateApplication::Get().GetNormalExecutionAttribute()));

	PlacementChangedHandle = InViewModel->OnPlacementChanged.AddSP(this, &SRigMapperPreviewViewport::FocusOnPreviewBounds);

	// Frame once here too, in case the tab is reopened with both rigs already set and no change to react to.
	FocusOnPreviewBounds();
}

SRigMapperPreviewViewport::~SRigMapperPreviewViewport()
{
	if (const TSharedPtr<FRigMapperPreviewViewModel> ViewModel = ViewModelPtr.Pin())
	{
		ViewModel->OnPlacementChanged.Remove(PlacementChangedHandle);
	}
}

void SRigMapperPreviewViewport::FocusOnPreviewBounds()
{
	const TSharedPtr<FRigMapperPreviewViewModel> ViewModel = ViewModelPtr.Pin();
	if (!ViewModel.IsValid() || !ViewportClient.IsValid())
	{
		return;
	}

	const FBox Bounds = ViewModel->GetPreviewBounds();
	if (!Bounds.IsValid)
	{
		// Neither rig is set yet. Leave the camera where it is rather than framing on a degenerate box.
		return;
	}

	// bInstant: this fires in response to picking a mesh, where an animated camera interpolation would
	// just look like lag.
	ViewportClient->FocusViewportOnBox(Bounds, /*bInstant=*/true);
}

TSharedRef<FEditorViewportClient> SRigMapperPreviewViewport::MakeEditorViewportClient()
{
	ViewportClient = MakeShared<FEditorViewportClient>(
		/*InModeTools=*/nullptr,
		PreviewScene.Get(),
		StaticCastSharedRef<SEditorViewport>(SharedThis(this)));

	ViewportClient->ViewportType = LVT_Perspective;
	ViewportClient->bSetListenerPosition = false;

	// Location is a starting point only; FocusOnPreviewBounds replaces it once a mesh is set. Rotation
	// (yaw -90, looking along -Y) must match FRigMapperPreviewViewModel's X-axis separation of the rigs.
	ViewportClient->SetViewLocation(EditorViewportDefs::DefaultPerspectiveViewLocation);
	ViewportClient->SetViewRotation(EditorViewportDefs::DefaultPerspectiveViewRotation);

	// Realtime, so the preview keeps advancing without requiring mouse movement to repaint.
	ViewportClient->SetRealtime(true);
	ViewportClient->SetViewMode(VMI_Lit);

	// Orbit rather than fly: the subject is two rigs standing next to each other, which is exactly the
	// case orbiting is for. FocusViewportOnBox sets the orbit pivot along with the location.
	ViewportClient->ToggleOrbitCamera(true);

	return ViewportClient.ToSharedRef();
}
