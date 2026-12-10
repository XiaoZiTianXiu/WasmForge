// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DisplayClusterMoviePipelineRenderSettings.h"
#include "DisplayClusterRootActor.h"
#include "Render/Viewport/IDisplayClusterViewportManager.h"

/**
 * Manages the viewport manager and render frame for a single cluster node during Movie Pipeline rendering.
 * Each cluster node gets its own instance so nodes render independently of each other
 * and of the DCRA's own viewport manager.
 */
struct FDisplayClusterMoviePipelineViewportManager
{
public:
	/**
	 * Creates a viewport manager for the given cluster node and binds it to InRootActor.
	 * 
	 * @param InClusterNodeId   The cluster node this instance is responsible for rendering.
	 * @param InRenderSettings  Render setting ref.
	 * @param InRootActor       The DCRA that owns the cluster configuration.
	 */
	FDisplayClusterMoviePipelineViewportManager(
		const FString& InClusterNodeId,
		const TSharedRef<UE::DisplayClusterMoviePipeline::FRenderSettings>& InRenderSettings,
		ADisplayClusterRootActor* InRootActor);

	/** Releases the viewport manager. */
	~FDisplayClusterMoviePipelineViewportManager();

	/**
	 * Updates viewport configuration and builds the render frame for this cluster node.
	 * 
	 * @param InRenderFrameSettings  Settings for current render frame.
	 * @param InWorld                World to use for rendering. If null, uses the world from the root actor.	 
	 * @return True if the render frame was built successfully; false if the root actor or world is unavailable.
	 */
	bool BeginNewFrame(
		const UE::DisplayClusterMoviePipeline::FRenderFrameSettings& InRenderFrameSettings,
		UWorld* InWorld = nullptr);

	/**
	 * Resolves the ADisplayClusterRootActor to render, respecting the provided override references.
	 *
	 * Search order:
	 *   1. Sequence bindings — preferred because the sequence explicitly owns the actor.
	 *   2. World actor list — fallback when the actor is in the world but not bound in the sequence.
	 *
	 * Within each source, the match priority is:
	 *   a. Exact name + class match
	 *   b. Class match only
	 *   c. Any DCRA
	 *
	 * @param InSequencePlayer      Sequence player used to access the sequence bindings and the world.
	 * @param InRootActor           Soft reference to a specific actor to prefer; use a null soft pointer to skip.
	 * @param InRootActorClass      Soft reference to a subclass to prefer when no exact actor match is found; use a null soft pointer to skip.
	 * @return                      The best-matching DCRA, or nullptr if none could be found.
	 */
	static ADisplayClusterRootActor* ResolveRootActor(
		class UMovieSceneSequencePlayer* InSequencePlayer,
		const TSoftObjectPtr<ADisplayClusterRootActor> InRootActor,
		const TSoftClassPtr<ADisplayClusterRootActor> InRootActorClass);

public:
	/**
	 * Render thread: sets the MRG render target as the viewport's resource for one view context,
	 * so nDisplay processes what MRG rendered instead of its own RTT.
	 *
	 * Overrides set earlier for the other contexts are kept. Contexts without an override yet get this
	 * render target as a placeholder, which is replaced when MRG renders that context.
	 *
	 * @param RHICmdList              Render thread command list.
	 * @param InViewportProxy         Viewport proxy whose resource is overridden.
	 * @param InContextNum            View context to override (0 = mono/left, 1 = right).
	 * @param InViewportResourceType  Viewport resource type to override.
	 * @param InRenderTarget          Render target MRG rendered this view context into.
	 * @return                        True if the override was set; false if the proxy, context or render target is invalid.
	 */
	static bool OverrideViewportResource_RenderThread(
		FRHICommandListImmediate& RHICmdList,
		IDisplayClusterViewportProxy* InViewportProxy,
		const int32 InContextNum,
		EDisplayClusterViewportResourceType InViewportResourceType,
		FRenderTarget* InRenderTarget);

	/**
	 * Render thread: copies the viewport's resource for one view context back into the MRG render target.
	 *
	 * Only the context's content rect is copied. Afterwards the render target is left in ERHIAccess::SRVGraphics,
	 * the state OnRenderTargetReady_RenderThread() expects.
	 *
	 * @param RHICmdList              Render thread command list.
	 * @param InViewportProxy         Viewport proxy to copy from.
	 * @param InContextNum            View context to copy (0 = mono/left, 1 = right).
	 * @param InViewportResourceType  Viewport resource type to copy from.
	 * @param InRenderTarget          MRG render target to copy into.
	 * @return                        True if the copy was issued; false if the context, resource or render target is invalid.
	 */
	static bool CopyResourceToRenderTarget_RenderThread(
		FRHICommandListImmediate& RHICmdList,
		IDisplayClusterViewportProxy* InViewportProxy,
		const int32 InContextNum,
		EDisplayClusterViewportResourceType InViewportResourceType,
		FRenderTarget* InRenderTarget);

public:
	/** The cluster node ID this context is responsible for. */
	const FString ClusterNodeId;

	/** Render settings. */
	const TSharedRef<const UE::DisplayClusterMoviePipeline::FRenderSettings> RenderSettings;

	/** Viewport manager for this cluster node. Created in the constructor, released in the destructor. */
	const TSharedRef<IDisplayClusterViewportManager, ESPMode::ThreadSafe> ViewportManagerRef;

private:
	/** Current render frame data. */
	FDisplayClusterRenderFrame RenderFrame;
};
