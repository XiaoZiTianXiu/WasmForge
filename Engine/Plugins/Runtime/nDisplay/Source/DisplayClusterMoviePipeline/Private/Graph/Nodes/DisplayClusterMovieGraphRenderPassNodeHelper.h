// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/DisplayClusterMovieGraphRenderCameraSource.h"
#include "DisplayClusterMoviePipelineEnums.h"
#include "DisplayClusterMoviePipelineSettings.h"

#include "MoviePipelineTelemetry.h"

class UMovieGraphEvaluatedConfig;
class UMovieGraphPipeline;

/**
 * Shared implementation of the nDisplay render pass nodes (deferred and path tracer).
 *
 * The nodes derive from different MRG base classes, so they cannot share a UCLASS base. MRG pairs each overridable
 * property with its bOverride_ toggle by name on the node class, so the nDisplay properties cannot move into a shared
 * struct either. Both nodes therefore declare the same members, and this helper implements their logic once against
 * those members. Both nodes declare it a friend so it can reach their private state.
 */
struct FDisplayClusterMovieGraphRenderPassNodeHelper
{
	/** Implements UObject::PostLoad(); called after Super. Migrates the deprecated properties. */
	template<typename TRenderPassNode>
	static void PostLoad(TRenderPassNode& InNode)
	{
#if WITH_EDITORONLY_DATA
		// Migrate the deprecated WarpBlendMode to bApplyWarpBlend. Only values that differ from the defaults are
		// serialized, so the deprecated members hold non-default values only when loaded from an older asset.
		if (InNode.bOverride_WarpBlendMode_DEPRECATED)
		{
			InNode.bOverride_bApplyWarpBlend = true;
			InNode.bOverride_WarpBlendMode_DEPRECATED = false;
		}

		if (InNode.WarpBlendMode_DEPRECATED == EDisplayClusterMoviePipelineWarpBlendMode::None)
		{
			InNode.bApplyWarpBlend = false;
			InNode.WarpBlendMode_DEPRECATED = EDisplayClusterMoviePipelineWarpBlendMode::WarpBlend;
		}
#endif

		SyncRootActorClass(InNode);
	}

	/**
	 * Sets RootActorClassRef to the class of RootActorRef when that actor is loaded and the stored class differs.
	 * Called on load, on save, on edit and before rendering, so a node configured without change notifications (e.g. from
	 * a script) still renders the right stage in another map. Returns true if the class changed.
	 */
	template<typename TRenderPassNode>
	static bool SyncRootActorClass(TRenderPassNode& InNode)
	{
		return UDisplayClusterMoviePipelineSettings::SyncRootActorClass(InNode.RootActorRef, InNode.RootActorClassRef);
	}

	/** Implements UMovieGraphRenderPassNode::CreateRenderCameraSourceImpl(). */
	template<typename TRenderPassNode>
	static TSharedPtr<FMovieGraphRenderCameraSource> CreateRenderCameraSource(
		TRenderPassNode& InNode,
		const UMovieGraphPipeline* InMovieGraphPipeline,
		const UMovieGraphEvaluatedConfig* InEvaluatedConfig)
	{
		// Camera source is per-instance: the CDO has no shot context to initialize against.
		if (InNode.IsTemplate(RF_ClassDefaultObject))
		{
			return nullptr;
		}

		// Lazy-initialize once per shot. bRenderCameraSourceInitialized guards against
		// re-initialization if Initialize() fails (RenderCameraSource stays null in that case,
		// and the renderer falls back to default sequence cameras).
		if (!InNode.bRenderCameraSourceInitialized && InMovieGraphPipeline)
		{
			InNode.bRenderCameraSourceInitialized = true;

			SyncRootActorClass(InNode);

			TSharedPtr<FDisplayClusterMovieGraphRenderCameraSource> NewRenderCameraSource =
				MakeShared<FDisplayClusterMovieGraphRenderCameraSource>();
			if (NewRenderCameraSource->Initialize(InNode, InMovieGraphPipeline, InEvaluatedConfig, InNode.GetTileCount()))
			{
				InNode.RenderCameraSource = NewRenderCameraSource;
			}
		}

		return InNode.RenderCameraSource;
	}

	/** Implements UMovieGraphImagePassBaseNode::GetAllowOCIO(); the caller combines the result with Super. */
	template<typename TRenderPassNode>
	static bool GetAllowOCIO(const TRenderPassNode& InNode)
	{
		// OCIO is already applied inside nDisplay: skip the MRG output OCIO to avoid applying it twice.
		return !InNode.bIncludeOCIO;
	}

	/** Implements UMovieGraphRenderPassNode::GetFormatResolveArgs(); called after Super. */
	static void GetFormatResolveArgs(const UObject& InNode, FMovieGraphResolveArgs& OutMergedFormatArgs, const FMovieGraphRenderDataIdentifier& InRenderDataIdentifier)
	{
		if (InNode.HasAnyFlags(RF_ClassDefaultObject))
		{
			// this is the CDO
			FDisplayClusterMovieGraphRenderCameraSource::GetFormatResolveArgs(InRenderDataIdentifier, OutMergedFormatArgs);
		}
	}

	/** Implements UMovieGraphRenderPassNode::UpdateTelemetry(); called after Super. */
	static void UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry)
	{
		if (InTelemetry)
		{
			InTelemetry->bUsesNDisplay = true;
		}
	}

#if WITH_EDITOR
	/** Implements UObject::PostEditChangeProperty(); called before Super. Keeps RootActorClassRef in sync with RootActorRef. */
	template<typename TRenderPassNode>
	static void PostEditChangeProperty(TRenderPassNode& InNode, const FPropertyChangedEvent& InPropertyChangedEvent)
	{
		static const FName PropMemberName_RootActor = GET_MEMBER_NAME_CHECKED(TRenderPassNode, RootActorRef);

		if (InPropertyChangedEvent.Property
			&& InPropertyChangedEvent.Property->GetFName() == PropMemberName_RootActor)
		{
			if (InNode.RootActorRef.IsNull())
			{
				// Path was cleared: drop the cached class.
				InNode.RootActorClassRef = nullptr;
			}
			else if (InNode.RootActorRef.IsValid())
			{
				// Path is set and the asset is loaded: capture the class now.
				InNode.RootActorClassRef = InNode.RootActorRef->GetClass();
			}
			// else: path is set but asset is not yet loaded; keep the existing RootActorClassRef.
		}
		else
		{
			// Any other change (e.g. the override toggle, or a change without a property): follow a loaded actor.
			SyncRootActorClass(InNode);
		}
	}
#endif
};
