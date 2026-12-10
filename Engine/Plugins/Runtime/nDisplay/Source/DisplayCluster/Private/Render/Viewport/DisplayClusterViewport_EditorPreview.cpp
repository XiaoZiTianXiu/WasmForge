// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Render/Viewport/DisplayClusterViewport.h"
#include "Render/Viewport/DisplayClusterViewportProxy.h"
#include "Render/Projection/IDisplayClusterProjectionPolicy.h"

#include "Misc/DisplayClusterLog.h"

#include "DisplayClusterRootActor.h"
#include "Components/DisplayClusterScreenComponent.h"
#include "Render/DisplayDevice/Components/DisplayClusterDisplayDeviceBaseComponent.h"

#include "SceneManagement.h"

///////////////////////////////////////////////////////////////////////////////////////
//          FDisplayClusterViewport
///////////////////////////////////////////////////////////////////////////////////////
UDisplayClusterDisplayDeviceBaseComponent* FDisplayClusterViewport::GetDisplayDeviceComponent(const EDisplayClusterRootActorType InRootActorType) const
{
	if (!ProjectionPolicy.IsValid())
	{
		// ignore viewports with uninitialized prj policy
		return nullptr;
	}

	if (!Configuration->IsSceneOpened())
	{
		return nullptr;
	}

	if (ADisplayClusterRootActor* RootActor = Configuration->GetRootActor(InRootActorType))
	{
		// Get display device ID assigned to the viewport
		const FString& DisplayDeviceId = GetRenderSettings().DisplayDeviceId;

		// Default Display Device
		if (DisplayDeviceId.IsEmpty())
		{
			return RootActor->GetDefaultDisplayDevice();
		}

		// Manual Display Device
		return RootActor->GetComponentByName<UDisplayClusterDisplayDeviceBaseComponent>(DisplayDeviceId);
	}

	return nullptr;
}

void FDisplayClusterViewport::CleanupViewState()
{
	for (TSharedPtr<FSceneViewStateReference, ESPMode::ThreadSafe>& ViewState : ViewStates)
	{
		if (ViewState.IsValid())
		{
			if (FSceneViewStateInterface* Ref = ViewState->GetReference())
			{
				Ref->ClearMIDPool();
			}
		}
	}
}

void FDisplayClusterViewport::ReleaseViewStates()
{
	check(IsInGameThread());

	// FSceneViewStateReference must be released on the game thread: it unlinks itself from a global list,
	// and FSceneViewState::Destroy() enqueues the actual deletion to the rendering thread, after any frames already in flight.
	// Call Destroy() explicitly instead of relying on the destructor, because whoever drops the last
	// shared reference would otherwise decide which thread the release happens on.
	for (TSharedPtr<FSceneViewStateReference, ESPMode::ThreadSafe>& ViewState : ViewStates)
	{
		if (ViewState.IsValid())
		{
			// The viewport is expected to be the only owner. Any other holder is left with an empty reference after Destroy().
			ensureMsgf(ViewState.IsUnique(), TEXT("ViewState of viewport '%s' is still referenced elsewhere. It must not be passed to the rendering thread."), *GetId());

			ViewState->Destroy();
		}
	}

	ViewStates.Empty();
}

TSharedPtr<FSceneViewStateReference, ESPMode::ThreadSafe> FDisplayClusterViewport::GetOrCreateViewState(uint32 ViewIndex)
{
	if(!ShouldUseViewStates())
	{
		// Release ViewState resources if they are not used for rendering.
		ReleaseViewStates();

		return nullptr;
	}

	// Do not create or access ViewState for ViewIndex outside the configured range.
	const uint32 MaxViewIndex = FMath::Max(0, Configuration->GetRenderFrameSettings().GetViewPerViewportAmount());
	if (ViewIndex >= MaxViewIndex)
	{
		return nullptr;
	}

	int32 RequiredAmount = (int32)ViewIndex - ViewStates.Num() + 1;
	if (RequiredAmount > 0)
	{
		ViewStates.AddDefaulted(RequiredAmount);
	}

	if (!ViewStates[ViewIndex].IsValid())
	{
		ViewStates[ViewIndex] = MakeShared<FSceneViewStateReference>();
	}

	if (ViewStates[ViewIndex]->GetReference() == NULL)
	{
		const UWorld* CurrentWorld = Configuration->GetCurrentWorld();
		const ERHIFeatureLevel::Type FeatureLevel = CurrentWorld ? CurrentWorld->GetFeatureLevel() : GMaxRHIFeatureLevel;

		ViewStates[ViewIndex]->Allocate(FeatureLevel);
	}

	return ViewStates[ViewIndex];
}