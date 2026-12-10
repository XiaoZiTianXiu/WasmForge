// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/DisplayClusterMovieGraphRenderCameraSource.h"

#include "Graph/Nodes/DisplayClusterMovieGraphDeferredPassNode.h"
#include "Graph/Nodes/DisplayClusterMovieGraphPathTracerPassNode.h"
#include "Render/Viewport/IDisplayClusterViewport.h"

#include "Algo/StableSort.h"
#include "Graph/MovieGraphFilenameResolveParams.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieGraphSequenceDataSource.h"
#include "Graph/Nodes/MovieGraphPathTracerPassNode.h"
#include "MovieGraphImageSequenceOutputNode.h"
#include "MovieRenderPipelineCoreModule.h"

namespace UE::DisplayClusterMovieGraph
{
	/** Whether a render pass node keeps every lighting component, as nDisplay's bloom map does. Only path tracer nodes can leave one out. */
	static bool IncludesAllLightingComponents(const UMovieGraphNode& InRenderPassNode)
	{
		const UMovieGraphPathTracerRenderPassNode* PathTracerNode = Cast<UMovieGraphPathTracerRenderPassNode>(&InRenderPassNode);
		if (!PathTracerNode)
		{
			return true;
		}

		const auto Includes = [](const bool bOverride, const bool bInclude) { return !bOverride || bInclude; };
		return Includes(PathTracerNode->bOverride_bLightingComponents_IncludeEmissive, PathTracerNode->bLightingComponents_IncludeEmissive)
			&& Includes(PathTracerNode->bOverride_bLightingComponents_IncludeDiffuse, PathTracerNode->bLightingComponents_IncludeDiffuse)
			&& Includes(PathTracerNode->bOverride_bLightingComponents_IncludeIndirectDiffuse, PathTracerNode->bLightingComponents_IncludeIndirectDiffuse)
			&& Includes(PathTracerNode->bOverride_bLightingComponents_IncludeSpecular, PathTracerNode->bLightingComponents_IncludeSpecular)
			&& Includes(PathTracerNode->bOverride_bLightingComponents_IncludeIndirectSpecular, PathTracerNode->bLightingComponents_IncludeIndirectSpecular)
			&& Includes(PathTracerNode->bOverride_bLightingComponents_IncludeVolume, PathTracerNode->bLightingComponents_IncludeVolume)
			&& Includes(PathTracerNode->bOverride_bLightingComponents_IncludeIndirectVolume, PathTracerNode->bLightingComponents_IncludeIndirectVolume);
	}

	/** Returns the IDs of all cluster nodes defined in the root actor's configuration. */
	static TArray<FString> GetClusterNodeIds(ADisplayClusterRootActor& InRootActor)
	{
		TArray<FString> OutClusterNodeNames;
		if (const UDisplayClusterConfigurationData* InConfigurationData = InRootActor.GetConfigData())
		{
			if (const UDisplayClusterConfigurationCluster* InClusterCfg = InConfigurationData->Cluster)
			{
				for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodeIt : InClusterCfg->Nodes)
				{
					if (const UDisplayClusterConfigurationClusterNode* InConfigurationClusterNode = NodeIt.Value)
					{
						OutClusterNodeNames.Add(NodeIt.Key);
					}
				}
			}
		}

		return OutClusterNodeNames;
	}

	/**
	* Returns true if the given viewport should be rendered.
	* @param InViewport  The viewport to check.
	*/
	template<typename TDisplayClusterRenderPassNode>
	static bool CanUseViewport(
		const TDisplayClusterRenderPassNode& InConfiguration,
		const UE::DisplayClusterMoviePipeline::FRenderSettings& InRenderSettings,
		const class IDisplayClusterViewport* InViewport)
	{
		if (!InViewport)
		{
			return false;
		}

		// Exclude ghost viewports that created as other nodes copies (IDisplayClusterWarpBlend)
		if (InViewport->GetClusterNodeId() != InViewport->GetConfiguration().GetClusterNodeId())
		{
			return false;
		}

		// Filter cluster nodes:
		if (InConfiguration.bOverride_AllowedNodeNamesList && !InConfiguration.AllowedNodeNamesList.IsEmpty())
		{
			if (!InConfiguration.AllowedNodeNamesList.Contains(InViewport->GetClusterNodeId()))
			{
				// Exclude all viewports from this node.
				return false;
			}
		}

		// Filter ICVFX viewports:
		const EDisplayClusterViewportFlags ViewportFlags = InViewport->GetViewportFlags();
		{
			const FDisplayClusterViewport_RenderFeatures RenderFeatures = InRenderSettings.GetRenderFeatures();

			// Exclude all ICVFX viewports if they disabled.
			// Otherwise they are rendered, and composited by nDisplay when a rendered outer viewport is an ICVFX target (see IsExcludedFromOutput()).
			if (!RenderFeatures.IsICVFXEnabled() && EnumHasAnyFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_AnyRole))
			{
				return false;
			}

			// Exclude UV LightCard viewports
			if (!RenderFeatures.bEnableICVFXUVLightCards && EnumHasAnyFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_UVLightCard))
			{
				return false;
			}

			// Exclude LightCard viewports
			if (!RenderFeatures.bEnableICVFXLightCards && EnumHasAnyFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_LightCard))
			{
				return false;
			}

			// Exclude InnerFrustum  viewports
			if (!RenderFeatures.bEnableICVFXInnerFrustum && EnumHasAnyFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_InnerFrustum))
			{
				return false;
			}

			// Exclude Chromakey viewports
			if (!RenderFeatures.bEnableICVFXChromakey && EnumHasAnyFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_ChromaKey))
			{
				return false;
			}
		}

		// Filter viewports by name
		if (InConfiguration.bOverride_AllowedViewportNamesList && !InConfiguration.AllowedViewportNamesList.IsEmpty())
		{
			// Filter by name when the allowlist override is active.
			const bool bFullNameAllowed = InConfiguration.AllowedViewportNamesList.Contains(InViewport->GetId()); // support long viewport names
			const bool bBaseNameAllowed = InConfiguration.AllowedViewportNamesList.Contains(InViewport->GetBaseId()); // include ICVFX viewports
			if (!bFullNameAllowed && !bBaseNameAllowed)
			{
				// Only viewports on the list is supported
				return false;
			}
		}		

		return true;
	}

} // namespace UE::DisplayClusterMovieGraph

//////////////////////////////////////////////////////////////////////////
// FDisplayClusterMovieGraphRenderCameraSource::Initialize

template<typename TDisplayClusterRenderPassNode>
bool FDisplayClusterMovieGraphRenderCameraSource::Initialize(
	const TDisplayClusterRenderPassNode& InRenderPassNode,
	const UMovieGraphPipeline* MoviePipeline,
	const UMovieGraphEvaluatedConfig* EvaluatedConfig,
	const FIntPoint& InTileCount)
{
	using namespace UE::DisplayClusterMovieGraph;

	CameraViewports.Empty();
	ClusterNodes.Empty();

	// RenderMode controls how many eye contexts the viewport manager allocates per viewport:
	// MRG_Stereo = two contexts (left + right), MRG_Mono = one context (center).
	const bool bRenderStereo = InRenderPassNode.StereoMode != EDisplayClusterMoviePipelineStereoMode::None;
	const EDisplayClusterRenderFrameMode RenderMode = bRenderStereo ?
		EDisplayClusterRenderFrameMode::MRG_Stereo : EDisplayClusterRenderFrameMode::MRG_Mono;

	// When rendering a single eye, SingleEyeContextIndex pins the loop below to one context
	// (0 = left/mono, 1 = right). INDEX_NONE means render all contexts (Mono or full Stereo).
	int32 SingleEyeContextIndex = INDEX_NONE;
	switch (InRenderPassNode.StereoMode)
	{
	case EDisplayClusterMoviePipelineStereoMode::LeftEye:  SingleEyeContextIndex = 0; break;
	case EDisplayClusterMoviePipelineStereoMode::RightEye: SingleEyeContextIndex = 1; break;
	default: break;
	}

	// Get sequence player
	const UMovieGraphSequenceDataSource* DataSource = Cast<UMovieGraphSequenceDataSource>(
		MoviePipeline ? MoviePipeline->GetDataSourceInstance() : nullptr);
	UMovieSceneSequencePlayer* SequencePlayer = DataSource ? DataSource->GetSequencePlayer() : nullptr;

	// Resolves the ADisplayClusterRootActor to render.
	ADisplayClusterRootActor* RootActor = InRenderPassNode.bOverride_RootActorRef
		? FDisplayClusterMoviePipelineViewportManager::ResolveRootActor(SequencePlayer, InRenderPassNode.RootActorRef, InRenderPassNode.RootActorClassRef)
		: FDisplayClusterMoviePipelineViewportManager::ResolveRootActor(SequencePlayer, nullptr, nullptr);
	if (!RootActor)
	{
		return false;
	}

	// The cluster nodes, their windows and the canvas layout all come from the configuration data,
	// so without it there is nothing to render.
	const UDisplayClusterConfigurationData* CfgData = RootActor->GetConfigData();
	if (!CfgData)
	{
		return false;
	}

	{
		RenderSettings->RenderMode = RenderMode;

		RenderSettings->OverscanMode = InRenderPassNode.OverscanMode;
		RenderSettings->RenderResolutionScale = InRenderPassNode.ResolutionScale;
		RenderSettings->OutputResolutionOverride = InRenderPassNode.OutputResolution;
		RenderSettings->TileCount = InTileCount;

		RenderSettings->bApplyWarpBlend = InRenderPassNode.bApplyWarpBlend;
		RenderSettings->bIncludeICVFXCameras = InRenderPassNode.bIncludeICVFXCameras;
		RenderSettings->bIncludeLightCardsAndChromakey = InRenderPassNode.bIncludeLightCardsAndChromakey;
		RenderSettings->bIncludeOCIO = InRenderPassNode.bIncludeOCIO;

		// The path tracer node sets its lighting components on the views after nDisplay hands their bloom over.
		RenderSettings->bAllowSeamlessBloom = UE::DisplayClusterMovieGraph::IncludesAllLightingComponents(InRenderPassNode);
	}

	// Honor the DCRA's own warp-blend setting. nDisplay requires it for warp-blend and ICVFX compositing
	// (see FDisplayClusterRenderFrameSettings::IsWarpBlendEnabled()), so MRG must agree with it. Otherwise MRG
	// drops the ICVFX layers from output, expecting them to be composited, while nDisplay never composites them.
	if (RenderSettings->bApplyWarpBlend && !RootActor->GetRenderFrameSettings().bAllowWarpBlend)
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "DCRA '%ls': WarpBlend is disabled by the DCRA 'Allow Warp Blend' setting and will not be applied.", *RootActor->GetActorLabel());
		RenderSettings->bApplyWarpBlend = false;
	}

	// Skip Warp Blend when tiling: warp-blend, and the ICVFX compositing built on it, needs the full viewport frame.
	if (RenderSettings->IsTilingEnabled() && RenderSettings->bApplyWarpBlend)
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "DCRA '%ls': WarpBlend is not supported when using tiled rendering and has been disabled.", *RootActor->GetActorLabel());
		RenderSettings->bApplyWarpBlend = false;
	}

	// Populate cluster info. Rebuilt on every Initialize() because it describes the configuration
	// data above; the camera entries created below all share this instance.
	{
		ClusterInfo = MakeShared<UE::DisplayClusterMoviePipeline::FClusterInfo>(*CfgData);

		ClusterInfo->RootActorName = RootActor->GetActorLabel();
		RootActor->GetClass()->GetName(ClusterInfo->RootActorClassName);		
	}

	// Cache settings from the render pass node; used throughout the render session.
	{
		// Support multi-layer EXR output
		if (EvaluatedConfig)
		{
			RenderSettings->bIsMultiLayerEXROutput =
				!EvaluatedConfig->GetSettingsForBranch(
					UMovieGraphImageSequenceOutputNode_MultiLayerEXR::StaticClass(),
					UMovieGraphNode::GlobalsPinName,
					/*bIncludeCDOs*/false,
					/*bExactMatch*/true).IsEmpty();
		}
	}

	/** One renderable view: an nDisplay viewport paired with a stereo context index (one eye of one viewport). */
	struct FViewToRender 
	{
		/** nDisplay viewport. */
		TSharedRef<IDisplayClusterViewport, ESPMode::ThreadSafe> ViewportRef;

		/** Stereo context index (0 = mono or left eye, 1 = right eye). */
		int32 ContextNum = 0;
	};

	// All views to render across every cluster node — one entry per viewport per stereo eye.
	TArray<FViewToRender> PendingViews;

	// Create cluster nodes and collect viewports
	for (const FString& ClusterNodeId : GetClusterNodeIds(*RootActor))
	{
		// Create instance of ViewportManager for this node
		const TSharedRef<FDisplayClusterMoviePipelineViewportManager, ESPMode::ThreadSafe> RenderDeviceContext =
			MakeShared<FDisplayClusterMoviePipelineViewportManager, ESPMode::ThreadSafe>(ClusterNodeId, RenderSettings, RootActor);
		RenderDeviceContext->ViewportManagerRef->SetBloom(Bloom);
		if (!RenderDeviceContext->BeginNewFrame(UE::DisplayClusterMoviePipeline::FRenderFrameSettings()))
		{
			continue;
		}

		// Collect viewports from this node
		int32 NumRenderableViewports = 0;
		for (const TSharedPtr<IDisplayClusterViewport, ESPMode::ThreadSafe>& ViewportIt :
			RenderDeviceContext->ViewportManagerRef->GetCurrentRenderFrameViewports())
		{
			if (!ViewportIt.IsValid() || !ViewportIt->IsValidForCurrentFrame())
			{
				continue;
			}

			// Register information from all viewport in cluster
			ClusterInfo->RegisterViewport(*ViewportIt.Get());

			// If viewport filtered by MRP, nDisplay must known about this and modify ICVFX data correspondly.
			if(!CanUseViewport(InRenderPassNode, *RenderSettings, ViewportIt.Get()))
			{
				// Mark this viewport as excluded from rendering and ICVFX relations.
				FDisplayClusterViewport_RenderSettings ViewportRenderSettings = ViewportIt->GetRenderSettings();
				ViewportRenderSettings.bExcludeFromRenderingAndICVFX = true;
				ViewportIt->SetRenderSettings(ViewportRenderSettings);

				continue;
			}

			// Inner frustum and chromakey viewports are duplicated across cluster nodes.
			// Render each unique camera viewport only once (identified by its flags and base ID).
			// Other nodes can reuse the rendered result.
			const EDisplayClusterViewportFlags ViewportFlags = ViewportIt->GetViewportFlags();
			if (EnumHasAnyFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_InnerFrustum | EDisplayClusterViewportFlags::ICVFX_ChromaKey))
			{
				if (PendingViews.ContainsByPredicate([&ViewportIt, ViewportFlags](const FViewToRender& InView)
					{
						return InView.ViewportRef->GetViewportFlags() == ViewportFlags
							&& InView.ViewportRef->GetBaseId() == ViewportIt->GetBaseId();
					}))
				{
					// Already queued for rendering by another cluster node.
					continue;
				}
			}

			// Render all contexts of this viewport
			int32 NumRenderableContexts = 0;
			for (int32 ContextNum = 0; ContextNum < ViewportIt->GetContexts().Num(); ContextNum++)
			{
				if (SingleEyeContextIndex != INDEX_NONE && ContextNum != SingleEyeContextIndex)
				{
					// Skip contexts
					continue;
				}

				const FDisplayClusterViewport_Context& SrcContext = ViewportIt->GetContexts()[ContextNum];

				// Collect only viewports that can be rendered
				if (SrcContext.bValidData && SrcContext.bCalculated)
				{
					PendingViews.Add({ ViewportIt.ToSharedRef(), ContextNum });
					NumRenderableContexts++;
				}
				else
				{
					// Notify about skipped viewports whose context data is not yet valid or calculated
					UE_LOGF(LogMovieRenderPipeline, Warning, "nDisplay viewport '%ls' on node '%ls' cannot be rendered; ignoring this viewport.", *ViewportIt->GetId(), *ViewportIt->GetClusterNodeId());
				}
			}

			// Count this viewport only if it contributed at least one renderable context;
			// viewports whose contexts were all invalid don't add to the topology count.
			if (NumRenderableContexts > 0)
			{
				NumRenderableViewports++;
			}
		}

		// Keep the node's RenderDeviceContext alive only when it has work to do — empty nodes
		// would otherwise inflate ClusterNodes.Num() and skew the topology classification.
		if (NumRenderableViewports > 0)
		{
			ClusterNodes.Emplace(ClusterNodeId, RenderDeviceContext);
		}
	}

	// nDisplay MRG composites an outer viewport right after rendering it (PostRendererSubmission),
	// so the ICVFX viewports it composites must render first.
	if (RenderSettings->GetRenderFeatures().IsICVFXComposingEnabled())
	{
		Algo::StableSort(
			MakeArrayView(PendingViews),
			[](const FViewToRender& A, const FViewToRender& B)
			{
				return EnumHasAnyFlags(A.ViewportRef->GetViewportFlags(), EDisplayClusterViewportFlags::ICVFX_AnyRole)
					&& !EnumHasAnyFlags(B.ViewportRef->GetViewportFlags(), EDisplayClusterViewportFlags::ICVFX_AnyRole);
			});
	}

	// Emit one camera entry per pending view; CameraViewports drives the actual render loop.
	bool bHasAnyViewportVisibleInFinalOutput = false;
	for (const FViewToRender& ViewIt : PendingViews)
	{
		CameraViewports.Add({
			RenderSettings,
			ClusterInfo,
			ViewIt.ViewportRef,
			ViewIt.ContextNum });

		// Track whether any rendered viewport is visible on the backbuffer.
		if (ViewIt.ViewportRef->GetRenderSettings().bVisible)
		{
			bHasAnyViewportVisibleInFinalOutput = true;
		}
	}

	// With Warp Blend enabled, viewports not visible on the backbuffer are excluded from output (see IsExcludedFromOutput()).
	// If none are visible, nothing would be written, so disable Warp Blend and output the viewports as-is.
	if (!bHasAnyViewportVisibleInFinalOutput && RenderSettings->bApplyWarpBlend)
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "DCRA '%ls': WarpBlend has been disabled because none of the rendered viewports are visible in the final output.", *RootActor->GetActorLabel());
		RenderSettings->bApplyWarpBlend = false;

		// The cluster nodes already exist, so push the updated render features to keep nDisplay in sync.
		UpdateClusterNodesRenderFeatures();
	}

	return !CameraViewports.IsEmpty();
}

// Explicit instantiations — Initialize<T> is defined in this TU; callers in other TUs
// need these symbols to be emitted here so the linker can resolve them.
template bool FDisplayClusterMovieGraphRenderCameraSource::Initialize<UDisplayClusterMovieGraphDeferredRenderPassNode>(
	const UDisplayClusterMovieGraphDeferredRenderPassNode&, const UMovieGraphPipeline*, const UMovieGraphEvaluatedConfig*, const FIntPoint&);

template bool FDisplayClusterMovieGraphRenderCameraSource::Initialize<UDisplayClusterMovieGraphPathTracerRenderPassNode>(
	const UDisplayClusterMovieGraphPathTracerRenderPassNode&, const UMovieGraphPipeline*, const UMovieGraphEvaluatedConfig*, const FIntPoint&);


