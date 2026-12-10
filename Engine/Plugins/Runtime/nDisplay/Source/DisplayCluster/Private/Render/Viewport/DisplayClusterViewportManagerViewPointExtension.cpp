// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterViewportManagerViewPointExtension.h"

#include "Render/Viewport/DisplayClusterViewportManager.h"
#include "Render/Viewport/DisplayClusterViewport.h"

///////////////////////////////////////////////////////////////////////////////////////
// FDisplayClusterViewportManagerViewPointExtension
///////////////////////////////////////////////////////////////////////////////////////
FDisplayClusterViewportManagerViewPointExtension::FDisplayClusterViewportManagerViewPointExtension(const FAutoRegister& AutoRegister, const TSharedRef<FDisplayClusterViewportConfiguration, ESPMode::ThreadSafe>& InConfiguration)
	: FSceneViewExtensionBase(AutoRegister)
	, Configuration(InConfiguration)
{ }

bool FDisplayClusterViewportManagerViewPointExtension::IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const
{
	// This VE can be used in the editor to preview in the scene
	return IsActive();
}

bool FDisplayClusterViewportManagerViewPointExtension::IsActive() const
{
	return Configuration->GetViewportManager() != nullptr && CurrentStereoViewIndex != INDEX_NONE;
}

void FDisplayClusterViewportManagerViewPointExtension::SetupViewPoint(APlayerController* Player, FMinimalViewInfo& InOutViewInfo)
{
	uint32 ContextNum = 0;
	if (IDisplayClusterViewport* DCViewport = IsActive() ? Configuration->GetViewportManager()->FindViewport(CurrentStereoViewIndex, &ContextNum) : nullptr)
	{
		DCViewport->SetupViewPoint(ContextNum, InOutViewInfo);
	}
}

void FDisplayClusterViewportManagerViewPointExtension::SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView)
{
	// A scene capture rendered while a viewport's view is set up, such as the seamless bloom map, is not that viewport's
	// view. The viewport's setup would change how it renders: its OpenColorIO, for one, switches it to final color.
	if (InView.bIsSceneCapture)
	{
		return;
	}

	uint32 ContextNum = 0;
	if (IDisplayClusterViewport* DCViewport = IsActive() ? Configuration->GetViewportManager()->FindViewport(CurrentStereoViewIndex, &ContextNum) : nullptr)
	{
		UWorld* CurrentWorld = InViewFamily.Scene ? InViewFamily.Scene->GetWorld() : nullptr;
		if (!CurrentWorld)
		{
			CurrentWorld = Configuration->GetCurrentWorld();
		}
		if (CurrentWorld)
		{
			// Apply viewport context settings to view (crossGPU, visibility, etc)
			DCViewport->SetupSceneView(ContextNum, CurrentWorld, InViewFamily, InView);
		}
	}
}
