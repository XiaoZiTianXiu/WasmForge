// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMoviePipelineViewportManager.h"

#include "DisplayClusterRootActor.h"

#include "Render/Projection/IDisplayClusterProjectionPolicy.h"
#include "Render/Viewport/IDisplayClusterViewportManager.h"
#include "Render/Viewport/IDisplayClusterViewportManagerPreview.h"
#include "Render/Viewport/IDisplayClusterViewportProxy.h"

#include "MoviePipelineUtils.h"
#include "MovieRenderPipelineCoreModule.h"

#include "EngineUtils.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSequenceID.h"
#include "MovieSceneSequencePlayer.h"

//////////////////////////////////////////////////////////////////////////
// FDisplayClusterMoviePipelineViewportManager

bool FDisplayClusterMoviePipelineViewportManager::OverrideViewportResource_RenderThread( // static function
	FRHICommandListImmediate& RHICmdList,
	IDisplayClusterViewportProxy* ViewportProxy,
	const int32 InContextNum,
	EDisplayClusterViewportResourceType InViewportResourceType,
	FRenderTarget* InRenderTarget)
{
	check(IsInRenderingThread());

	if (!ViewportProxy || !ViewportProxy->GetContexts_RenderThread().IsValidIndex(InContextNum))
	{
		return false;
	}

	FRHITexture* RenderTargetTexture = InRenderTarget ? InRenderTarget->GetRenderTargetTexture().GetReference() : nullptr;
	if (!RenderTargetTexture)
	{
		return false;
	}

	const int32 NumContexts = ViewportProxy->GetContexts_RenderThread().Num();
	const FDisplayClusterViewport_Context& ViewportContext = ViewportProxy->GetContexts_RenderThread()[InContextNum];

	// One entry per context; only this context's slot is replaced.
	// Starts from the override published earlier this frame for the other contexts, if any.
	TArray<FRHITexture*> Resources;
	TArray<FIntRect>     Rects;
	ViewportProxy->GetResourcesWithRects_RenderThread(InViewportResourceType, Resources, Rects);

	Resources.SetNum(NumContexts);
	Rects.SetNum(NumContexts);

	// Override RTT texture & rect
	Resources[InContextNum] = RenderTargetTexture;
	Rects[InContextNum] = ViewportContext.GetViewportContentRect();

	// SetResourcesOverride_RenderThread() requires a texture for every context, but MRG publishes one context at a time
	// and ICVFX viewports have no RTT of their own in MRG. Fill the contexts not published yet with this texture.
	// Only InContextNum is resolved below, and each placeholder is replaced when its own context is published.
	for (int32 ContextIt = 0; ContextIt < NumContexts; ContextIt++)
	{
		if (!Resources[ContextIt])
		{
			Resources[ContextIt] = RenderTargetTexture;
			Rects[ContextIt] = Rects[InContextNum];
		}
	}

	if (ViewportProxy->SetResourcesOverride_RenderThread(EDisplayClusterViewportResourceType::InternalRenderTargetResource, Resources, &Rects))
	{
		return true;
	}

	return false;
}

/**
 * Render thread: Copy viewport resource to render target.
 */
bool FDisplayClusterMoviePipelineViewportManager::CopyResourceToRenderTarget_RenderThread(  // static function
	FRHICommandListImmediate& RHICmdList,
	IDisplayClusterViewportProxy* InViewportProxy,
	const int32 InContextNum,
	EDisplayClusterViewportResourceType InViewportResourceType,
	FRenderTarget* InRenderTarget)
{
	check(IsInRenderingThread());

	if (!InViewportProxy->GetContexts_RenderThread().IsValidIndex(InContextNum))
	{
		return false;
	}
	const FIntRect& ViewportContentRect = InViewportProxy->GetContexts_RenderThread()[InContextNum].GetViewportContentRect();

	FRHITexture* InOutRTT = InRenderTarget ? InRenderTarget->GetRenderTargetTexture().GetReference() : nullptr;
	if (!InOutRTT)
	{
		return false;
	}

	// Get viewport resource with rects.
	TArray<FRHITexture*>  Resources;
	TArray<FIntRect> ResourceRects;
	if (!InViewportProxy->GetResourcesWithRects_RenderThread(InViewportResourceType, Resources, ResourceRects)
		|| !Resources.IsValidIndex(InContextNum) || !ResourceRects.IsValidIndex(InContextNum))
	{
		return false;
	}

	// Resources > copy back > RTT + Add transition for MRP
	{
		FRHICopyTextureInfo CopyInfo;
		CopyInfo.Size = FIntVector(ViewportContentRect.Size().X, ViewportContentRect.Size().Y, 1);
		CopyInfo.SourcePosition.X = ResourceRects[InContextNum].Min.X;
		CopyInfo.SourcePosition.Y = ResourceRects[InContextNum].Min.Y;
		CopyInfo.DestPosition.X = ViewportContentRect.Min.X;
		CopyInfo.DestPosition.Y = ViewportContentRect.Min.Y;

		TransitionAndCopyTexture(RHICmdList, Resources[InContextNum], InOutRTT, CopyInfo);

		// After the final copy-back, the RTT must be in the state OnRenderTargetReady_RenderThread expects
		RHICmdList.Transition(FRHITransitionInfo(InOutRTT, ERHIAccess::CopyDest, ERHIAccess::SRVGraphics));
	}

	return true;
}

FDisplayClusterMoviePipelineViewportManager::FDisplayClusterMoviePipelineViewportManager(
	const FString& InClusterNodeId,
	const TSharedRef<UE::DisplayClusterMoviePipeline::FRenderSettings>& InRenderSettings,
	ADisplayClusterRootActor* InRootActor)
	: ClusterNodeId(InClusterNodeId)
	, RenderSettings(InRenderSettings)
	, ViewportManagerRef(IDisplayClusterViewportManager::CreateViewportManager())
{
	check(InRootActor);

	// Set the owner's DCRA to the newly created viewport manager.
	ViewportManagerRef->GetConfiguration().SetRootActor(EDisplayClusterRootActorType::Any, InRootActor);

	// Exclusively lock the DCRA for MoviePipeline rendering: disabling preview and PIE rendering.
	ViewportManagerRef->GetConfiguration().SetExclusiveLockOnRootActors(true);

	// Import preview settings from RootActor
	{
		// Get preview settings from RootActor properties
		FDisplayClusterViewport_PreviewSettings NewPreviewSettings = InRootActor->GetPreviewSettings(true);
		NewPreviewSettings.bPreviewEnable = false;

		// Dont use preview setting on primary RootActor
		ViewportManagerRef->GetConfiguration().SetPreviewSettings(NewPreviewSettings);
	}

	// Setup render features
	ViewportManagerRef->GetConfiguration().SetRenderFeatures(RenderSettings->GetRenderFeatures());

	// Set the resolution scale before building the frame so all viewports are sized correctly.
	ViewportManagerRef->GetConfiguration().SetRenderResolutionScale(RenderSettings->RenderResolutionScale);
}

FDisplayClusterMoviePipelineViewportManager::~FDisplayClusterMoviePipelineViewportManager()
{
	// Release the exclusive lock so preview and PIE rendering can resume.
	ViewportManagerRef->GetConfiguration().SetExclusiveLockOnRootActors(false);

	// This function must be called before destructor.
	ViewportManagerRef->Release();
}

ADisplayClusterRootActor* FDisplayClusterMoviePipelineViewportManager::ResolveRootActor(UMovieSceneSequencePlayer* InSequencePlayer, const TSoftObjectPtr<ADisplayClusterRootActor> InRootActor, const TSoftClassPtr<ADisplayClusterRootActor> InRootActorClass)
{
	// Resolve the target class and name from the configuration override.
	UClass* TargetClass = nullptr;
	FName   TargetActorName;
	if (!InRootActor.IsNull())
	{
		if (InRootActor.IsValid())
		{
			// RootActorRef points to a live actor — use its class and name for an exact match.
			TargetClass = InRootActor->GetClass();
			TargetActorName = InRootActor->GetFName();
		}
		else if (!InRootActorClass.IsNull())
		{
			// RootActorRef is stale (actor deleted or not loaded); fall back to class-only match.
			TargetClass = InRootActorClass.LoadSynchronous();
		}
	}

	// Lambda shared by both search passes (sequence and world).
	// Iterates BoundActors, tracks the best candidates, and returns the first exact match.
	// Out params receive the best class-only and any-class candidates for use as fallbacks.
	auto FindBestMatch = [&](ADisplayClusterRootActor* RootActor,
		ADisplayClusterRootActor*& InOutAnyClass,
		ADisplayClusterRootActor*& InOutTargetClass) -> ADisplayClusterRootActor*
		{
			if (!TargetClass)
			{
				// No override active — any DCRA is acceptable.
				return RootActor;
			}

			InOutAnyClass = InOutAnyClass ? InOutAnyClass : RootActor;

			if (RootActor->IsA(TargetClass))
			{
				InOutTargetClass = InOutTargetClass ? InOutTargetClass : RootActor;

				// Exact match: class matches and either name is unspecified or also matches.
				if (TargetActorName.IsNone() || TargetActorName == RootActor->GetFName())
				{
					return RootActor;
				}

				// No actor name, looking only for class
				if (TargetActorName.IsNone() && InOutTargetClass)
				{
					return InOutTargetClass;
				}
			}

			return nullptr;
		};

	// Pass 1: search sequence bindings.
	ADisplayClusterRootActor* Sequence_AnyRootActor = nullptr;
	ADisplayClusterRootActor* Sequence_TargetClassRootActor = nullptr;
	if (InSequencePlayer)
	{
		// GetSequence()/GetMovieScene() may return null if the sequence asset is not loaded yet.
		const UMovieSceneSequence* Sequence = InSequencePlayer->GetSequence();
		if (const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr)
		{
			// Track the best sequence-scoped match separately so it doesn't compete with the world-search candidate.
			for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
			{
				// Resolve runtime objects bound to this GUID at the root sequence level.
				for (const TWeakObjectPtr<UObject>& BoundObjectIt :
					InSequencePlayer->FindBoundObjects(Binding.GetObjectGuid(), MovieSceneSequenceID::Root))
				{
					if (ADisplayClusterRootActor* RootActor = Cast<ADisplayClusterRootActor>(BoundObjectIt.Get()))
					{
						// Returns the best candidate found so far, or nullptr to keep searching.
						if (ADisplayClusterRootActor* Result = FindBestMatch(RootActor, Sequence_AnyRootActor, Sequence_TargetClassRootActor))
						{
							return Result;
						}
					}
				}
			}
			// No DCRA found in the sequence — fall through to world search.
		}
	}

	// Pass 2: search the world actor list.
	ADisplayClusterRootActor* AnyRootActor = nullptr;
	ADisplayClusterRootActor* TargetClassRootActor = nullptr;
	if (const UWorld* CurrentWorld = InSequencePlayer ? InSequencePlayer->GetWorld() : nullptr)
	{
		for (const TWeakObjectPtr<ADisplayClusterRootActor> RootActorIt : TActorRange<ADisplayClusterRootActor>(CurrentWorld))
		{
			if (ADisplayClusterRootActor* RootActor = RootActorIt.Get())
			{
				if (ADisplayClusterRootActor* Result = FindBestMatch(RootActor, AnyRootActor, TargetClassRootActor))
				{
					return Result;
				}
			}
		}
	}

	// No exact name+class match found in either pass; settle for class-only match, sequence before world.
	if (Sequence_TargetClassRootActor)
	{
		return Sequence_TargetClassRootActor;
	}
	else if (TargetClassRootActor)
	{
		return TargetClassRootActor;
	}

	// Last resort: any DCRA from sequence > any DCRA from world
	if (Sequence_AnyRootActor)
	{
		return Sequence_AnyRootActor;
	}

	return AnyRootActor;
}

bool FDisplayClusterMoviePipelineViewportManager::BeginNewFrame(
	const UE::DisplayClusterMoviePipeline::FRenderFrameSettings& InRenderFrameSettings,
	UWorld* InWorld)
{
	RenderFrame = FDisplayClusterRenderFrame();

	ADisplayClusterRootActor* RootActor = ViewportManagerRef->GetConfiguration().GetRootActor(EDisplayClusterRootActorType::Scene);
	if (!RootActor)
	{
		return false;
	}

	UWorld* CurrentWorld = InWorld ? InWorld : RootActor->GetWorld();
	if (!CurrentWorld)
	{
		return false;
	}	

	// ADisplayClusterRootActor::Tick() only handles follow-camera in cluster mode, so manually apply it here.
	// When bFollowLocalPlayerCamera is set, move the DCRA to match the current player camera's transform.
	if (RootActor->CurrentConfigData && RootActor->CurrentConfigData->bFollowLocalPlayerCamera)
	{
		if (APlayerController* const CurPlayerController = CurrentWorld->GetFirstPlayerController())
		{
			APlayerCameraManager* const CurPlayerCameraManager = CurPlayerController->PlayerCameraManager;
			if (CurPlayerCameraManager)
			{
				RootActor->SetActorLocationAndRotation(CurPlayerCameraManager->GetCameraLocation(), CurPlayerCameraManager->GetCameraRotation());
			}
		}
	}

	// Apply the external overscan mode and value determined above.
	ViewportManagerRef->GetConfiguration().SetExternalOverscan(
		InRenderFrameSettings.ExternalOverscan.bActive,
		InRenderFrameSettings.ExternalOverscan.Fraction.IsSet() ? &InRenderFrameSettings.ExternalOverscan.Fraction.GetValue() : nullptr);

	// Update local node viewports (update\create\delete) and build new render frame
	if (ViewportManagerRef->GetConfiguration().UpdateConfigurationForClusterNode(
		RenderSettings->RenderMode, CurrentWorld, ClusterNodeId,
		InRenderFrameSettings.FrameNumber.GetPtrOrNull()))
	{
		// Override render settings for MRP
		for (TSharedPtr<IDisplayClusterViewport, ESPMode::ThreadSafe>& ViewportIt : ViewportManagerRef->GetCurrentRenderFrameViewports())
		{
			if (!ViewportIt.IsValid())
			{
				continue;
			}

			FDisplayClusterViewport_RenderSettings InOutSettings = ViewportIt->GetRenderSettings();

			// Preserve Alpha channel in WarpBlend; BeginUpdateSettings() resets this flag each frame.
			InOutSettings.bWarpBlendRenderAlphaChannel = true;

			// Save changes
			ViewportIt->SetRenderSettings(InOutSettings);
		}

		if (ViewportManagerRef->BeginNewFrame(nullptr, RenderFrame))
		{
			ViewportManagerRef->InitializeNewFrame();
			ViewportManagerRef->FinalizeNewFrame();

			return true;
		}
	}

	return false;
}
