// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/DisplayClusterMovieGraphRenderCameraSource.h"

#include "DisplayClusterMoviePipelineBloomViewExtension.h"
#include "DisplayClusterMoviePipelineOpenColorIOViewExtension.h"
#include "DisplayClusterMoviePipelineViewportManager.h"
#include "Graph/Nodes/DisplayClusterMovieGraphDeferredPassNode.h"
#include "Graph/Nodes/DisplayClusterMovieGraphPathTracerPassNode.h"
#include "Render/Projection/IDisplayClusterProjectionPolicy.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Render/Viewport/IDisplayClusterViewportManager.h"
#include "Render/Viewport/IDisplayClusterViewportProxy.h"

#include "Graph/MovieGraphDefaultRenderer.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieGraphSequenceDataSource.h"
#include "Graph/Nodes/MovieGraphCameraNode.h"
#include "MoviePipelineUtils.h"

FDisplayClusterMovieGraphRenderCameraSource::~FDisplayClusterMovieGraphRenderCameraSource()
{
	// The cluster nodes' viewport managers release only the blooms they made.
	Bloom->Release();
}

void FDisplayClusterMovieGraphRenderCameraSource::OnBeginFrame(const UMovieGraphPipeline* InMoviePipeline, const FMovieGraphTimeStepData* InTimeData)
{
	UE::DisplayClusterMoviePipeline::FRenderFrameSettings RenderFrameSettings;

	// Determine whether to use external overscan and what value to pass to SetExternalOverscan().
	// - Default: external overscan is enabled. If UMovieGraphCameraSettingNode overrides OverscanPercentage,
	//   that explicit value is forwarded; otherwise ExternalOverscanPtr remains null and the viewport manager
	//   falls back to FMinimalViewInfo.GetOverscan() from the MRP camera.
	// - Viewport: nDisplay's own per-viewport overscan settings apply; external overscan is disabled.
	{
		switch (RenderSettings->OverscanMode)
		{
		case EDisplayClusterMoviePipelineOverscanMode::Default:
		default:
		{
			if (InTimeData && InTimeData->EvaluatedConfig)
			{
				constexpr bool bIncludeCDOs = false;
				if (const UMovieGraphCameraSettingNode* CameraSetting = InTimeData->EvaluatedConfig
					->GetSettingForBranch<UMovieGraphCameraSettingNode>(UMovieGraphNode::GlobalsPinName, bIncludeCDOs))
				{
					if (CameraSetting->bOverride_OverscanPercentage)
					{
						// OverscanPercentage is [0..100]; normalize to [0..1] to match FMinimalViewInfo.Overscan.
						RenderFrameSettings.ExternalOverscan.Fraction = FMath::Clamp(CameraSetting->OverscanPercentage / 100.f, 0.f, 1.f);
					}
				}
			}
			RenderFrameSettings.ExternalOverscan.bActive = true;
			break;
		}
		case EDisplayClusterMoviePipelineOverscanMode::Viewport:
			// nDisplay's own viewport overscan settings are used; external overscan is disabled.
			break;
		}
	}

	if (InTimeData)
	{
		RenderFrameSettings.FrameNumber = FMath::Max(0, InTimeData->RenderedFrameNumber);
	}

	UWorld* CurrentWorld = InMoviePipeline ? InMoviePipeline->GetWorld() : nullptr;

	// Build the render frame for each cluster node.
	for (TPair<FString, TSharedRef<FDisplayClusterMoviePipelineViewportManager, ESPMode::ThreadSafe>>& ClusterNodeIt : ClusterNodes)
	{
		ClusterNodeIt.Value->BeginNewFrame(RenderFrameSettings, CurrentWorld);
	}
}

void FDisplayClusterMovieGraphRenderCameraSource::AddReferencedObjects(FReferenceCollector& Collector)
{
	for (TPair<FString, TSharedRef<FDisplayClusterMoviePipelineViewportManager, ESPMode::ThreadSafe>> ClusterNodeIt : ClusterNodes)
	{
		ClusterNodeIt.Value->ViewportManagerRef->AddReferencedObjects(Collector);
	}
}

void FDisplayClusterMovieGraphRenderCameraSource::UpdateClusterNodesRenderFeatures()
{
	for (const TPair<FString, TSharedRef<FDisplayClusterMoviePipelineViewportManager, ESPMode::ThreadSafe>>& ClusterNodeIt : ClusterNodes)
	{
		ClusterNodeIt.Value->ViewportManagerRef->GetConfiguration().SetRenderFeatures(RenderSettings->GetRenderFeatures());
	}
}

bool FDisplayClusterMovieGraphRenderCameraSource::GetCameraName(const int32 InCameraIndex, FString& OutCameraName) const
{
	if (CameraViewports.IsValidIndex(InCameraIndex))
	{
		OutCameraName = CameraViewports[InCameraIndex].GetUniqueCameraName();

		return true;
	}

	return false;
}

bool FDisplayClusterMovieGraphRenderCameraSource::GetCameraViewActor(const int32 InCameraIndex, AActor*& OutCameraActor) const
{
	// ViewActor drives engine owner-visibility culling (bOwnerNoSee/bOnlyOwnerSee) and first-person VSM shadow clipping,
	// but does not affect view/projection matrices. nDisplay handles visibility through its own system, so nullptr here
	// intentionally bypasses the engine owner-visibility path.
	OutCameraActor = nullptr;

	return true;
}

bool FDisplayClusterMovieGraphRenderCameraSource::GetCameraOverscan(const int32 InCameraIndex, float& OutCameraOverscan) const
{
	// Disable overscan for MRP because nDisplay already handles it.
	OutCameraOverscan = 0.f;

	return true;
}

bool FDisplayClusterMovieGraphRenderCameraSource::GetCameraViewInfo(const int32 InCameraIndex, FMinimalViewInfo& OutViewInfo) const
{
	int32 ContextNum = 0;
	IDisplayClusterViewport* Viewport = FindViewport(InCameraIndex, ContextNum);

	return Viewport && Viewport->SetupViewPoint(ContextNum, OutViewInfo);
}

void FDisplayClusterMovieGraphRenderCameraSource::ApplyViewportSettingsToSceneView(const int32 InCameraIndex, FSceneViewFamily& InOutViewFamily, FSceneView& InOutView) const
{
	int32 ContextNum = 0;
	IDisplayClusterViewport* DCViewport = FindViewport(InCameraIndex, ContextNum);
	if (!DCViewport || !DCViewport->GetContexts().IsValidIndex(ContextNum))
	{
		return;
	}

	UWorld* CurrentWorld = DCViewport->GetConfiguration().GetCurrentWorld();
	DCViewport->SetupSceneView(ContextNum, CurrentWorld, InOutViewFamily, InOutView);

	// MRG does not use the nDisplay view extensions: add the OCIO pass only for viewports that have a valid OCIO configured.
	if (RenderSettings->GetRenderFeatures().bEnableOCIO && DCViewport->HasValidOpenColorIO())
	{
		InOutViewFamily.ViewExtensions.Add(MakeShareable(new FDisplayClusterMoviePipelineOpenColorIOViewExtension(DCViewport->GetViewportProxy())));
	}

	// The seamless bloom pass, for the views that SetupSceneView() above hands over from the engine's bloom.
	if (RenderSettings->GetRenderFeatures().bEnableSeamlessBloom)
	{
		InOutViewFamily.ViewExtensions.Add(MakeShareable(new FDisplayClusterMoviePipelineBloomViewExtension(DCViewport->GetViewportProxy(), static_cast<uint32>(ContextNum))));
	}
}

void FDisplayClusterMovieGraphRenderCameraSource::SetupEngineShowFlags(const int32 InCameraIndex, FEngineShowFlags& InOutEngineShowFlags) const
{
	int32 ContextNum = 0;
	if (const IDisplayClusterViewport* DCViewport = FindViewport(InCameraIndex, ContextNum))
	{
		IDisplayClusterViewportManager::SetupEngineShowFlags(DCViewport->GetRenderSettings().CaptureMode, InOutEngineShowFlags);
	}
}

bool FDisplayClusterMovieGraphRenderCameraSource::IsWarpBlendApplied(const int32 InCameraIndex) const
{
	// WarpBlend is disabled by the user, or by Initialize() when tiling, when the DCRA disallows it,
	// or when no rendered viewport is visible in the final output.
	if (!RenderSettings->GetRenderFeatures().bEnableWarpBlend)
	{
		return false;
	}

	int32 ContextNum = 0;
	IDisplayClusterViewport* Viewport = FindViewport(InCameraIndex, ContextNum);
	if (!Viewport)
	{
		return false;
	}

	// Skip viewports whose projection policy does not support warp-blend.
	return Viewport->GetProjectionPolicy().IsValid()
		&& Viewport->GetProjectionPolicy()->IsWarpBlendSupported(Viewport);
}

bool FDisplayClusterMovieGraphRenderCameraSource::IsExcludedFromOutput(const int32 InCameraIndex) const
{
	if (!CameraViewports.IsValidIndex(InCameraIndex))
	{
		return true;
	}

	// True if Warp Blend is enabled and the viewport is not visible on the backbuffer.
	if (RenderSettings->GetRenderFeatures().bEnableWarpBlend
	&& !CameraViewports[InCameraIndex].bVisibleInFinalOutput)
	{
		return true;
	}

	return false;
}

bool FDisplayClusterMovieGraphRenderCameraSource::ShouldRenderAdditionalPostProcessMaterials(const int32 InCameraIndex) const
{
	if (!CameraViewports.IsValidIndex(InCameraIndex))
	{
		return false;
	}

	const EDisplayClusterViewportFlags ViewportFlags = CameraViewports[InCameraIndex].ViewportFlags;
	if (EnumHasAnyFlags(ViewportFlags, EDisplayClusterViewportFlags::ICVFX_AnyRole))
	{
		return false;
	}

	return !IsWarpBlendApplied(InCameraIndex);
}


TArray<TSharedRef<IDisplayClusterViewportProxy, ESPMode::ThreadSafe>> FDisplayClusterMovieGraphRenderCameraSource::GetViewportProxiesSharingRenderTarget(const int32 CameraIndex, int32& OutContextNum) const
{
	if (!CameraViewports.IsValidIndex(CameraIndex))
	{
		return {};
	}

	const UE::DisplayClusterMoviePipeline::FViewportCameraInfo& CameraInfo = CameraViewports[CameraIndex];
	OutContextNum = CameraInfo.ContextNum;

	if (EnumHasAnyFlags(CameraInfo.ViewportFlags, EDisplayClusterViewportFlags::ICVFX_InnerFrustum | EDisplayClusterViewportFlags::ICVFX_ChromaKey))
	{
		TArray<TSharedRef<IDisplayClusterViewportProxy, ESPMode::ThreadSafe>> DestProxies;

		// return IF or CK viewports with the same base name.
		for (const TPair<FString, TSharedRef<FDisplayClusterMoviePipelineViewportManager, ESPMode::ThreadSafe>>& NodeIt : ClusterNodes)
		{
			// This node's copy of the camera's viewport: same role (flags) of the same ICVFX camera (base id).
			const TSharedPtr<IDisplayClusterViewport, ESPMode::ThreadSafe>* ExistViewport =
				NodeIt.Value->ViewportManagerRef->GetCurrentRenderFrameViewports().FindByPredicate(
					[&CameraInfo](const TSharedPtr<IDisplayClusterViewport, ESPMode::ThreadSafe>& InViewport)
					{
						return InViewport.IsValid()
							&& EnumHasAnyFlags(InViewport->GetViewportFlags(),
								EDisplayClusterViewportFlags::ICVFX_InnerFrustum | EDisplayClusterViewportFlags::ICVFX_ChromaKey)
							&& InViewport->GetViewportFlags() == CameraInfo.ViewportFlags
							&& InViewport->GetBaseId() == CameraInfo.ViewportBaseId;
					});

			if (ExistViewport)
			{
				DestProxies.Add((*ExistViewport)->GetViewportProxy());
			}
		}

		return DestProxies;
	}

	if (IDisplayClusterViewport* SrcViewport = FindViewport(CameraInfo))
	{
		return { SrcViewport->GetViewportProxy() };
	}

	return {};
}

void FDisplayClusterMovieGraphRenderCameraSource::OnViewFamilySubmitted(const int32 InCameraIndex, FRenderTarget* InRenderTarget) const
{
	if (RenderSettings->IsTilingEnabled())
	{
		// With tiling, the render target holds only one tile, but the handoff below works on the full viewport rect,
		// so its copies would go out of bounds. As a result, light cards get no Resolved OCIO or post-render blur when tiling.
		// @TODO: Support tiling by handing over and copying back only the tile rect (tile offset and overlap included).
		return;
	}

	// Dest viewports that receive the render target.
	// Shared refs keep the proxies alive until the render command runs.
	int32 ContextNum = 0;
	TArray<TSharedRef<IDisplayClusterViewportProxy, ESPMode::ThreadSafe>> DestProxies = GetViewportProxiesSharingRenderTarget(InCameraIndex, ContextNum);
	if (DestProxies.IsEmpty())
	{
		return;
	}

	// @TODO: Called once per spatial sample; each sample replaces the one handed over before it, so the composite
	// only sees the last inner frustum sample. Outer samples should composite the matching (or accumulated) IF sample.
	ENQUEUE_RENDER_COMMAND(DisplayClusterMovieGraphOnViewFamilySubmitted)(
		[DestProxies = MoveTemp(DestProxies), ContextNum, InRenderTarget](FRHICommandListImmediate& RHICmdList)
		{
			for (const TSharedRef<IDisplayClusterViewportProxy, ESPMode::ThreadSafe>& DestProxyIt : DestProxies)
			{
				// 1. Use MRP RenderTarget as input for nDisplay
				FDisplayClusterMoviePipelineViewportManager::OverrideViewportResource_RenderThread(
					RHICmdList,
					&DestProxyIt.Get(), ContextNum,
					EDisplayClusterViewportResourceType::InternalRenderTargetResource,
					InRenderTarget);

				// 2. Process RTT in nDisplay: OCIO/Gamma/PP(Blur,etc)/Mips
				DestProxyIt->UpdateDeferredResources_RenderThread(RHICmdList, ContextNum);
			}

			// 3. Copy first result back to RTT
			if (!DestProxies.IsEmpty())
			{
				FDisplayClusterMoviePipelineViewportManager::CopyResourceToRenderTarget_RenderThread(
					RHICmdList,
					&DestProxies[0].Get(), ContextNum,
					EDisplayClusterViewportResourceType::InputShaderResource,
					InRenderTarget);
			}
		});
}

void FDisplayClusterMovieGraphRenderCameraSource::PostRendererSubmission(const int32 InCameraIndex,
	const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
	const UE::MovieGraph::DefaultRenderer::FRenderTargetInitParams& InRenderTargetInitParams,
	FCanvas& InCanvas,
	const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo) const
{
	if (RenderSettings->IsTilingEnabled())
	{
		// Warp-blend needs the full viewport frame, but with tiling the render target holds only one tile.
		// Initialize() already turns warp-blend off when tiling; this guard also covers the full-size copy-back below.
		return;
	}

	if (!IsWarpBlendApplied(InCameraIndex))
	{
		return;
	}

	FRenderTarget* RenderTarget = InCanvas.GetRenderTarget();
	if (!RenderTarget)
	{
		return;
	}

	int32 ContextNum = 0;
	if (IDisplayClusterViewport* Viewport = FindViewport(InCameraIndex, ContextNum))
	{
		ENQUEUE_RENDER_COMMAND(DisplayClusterMovieGraphPostRendererSubmission)(
			[InViewportProxy = Viewport->GetViewportProxy(), ContextNum, RenderTarget](FRHICommandListImmediate& RHICmdList)
			{
				if (!InViewportProxy->GetContexts_RenderThread().IsValidIndex(ContextNum)
				|| !InViewportProxy->GetProjectionPolicy_RenderThread()
				|| !InViewportProxy->GetProjectionPolicy_RenderThread()->IsWarpBlendSupported_RenderThread(&InViewportProxy.Get()))
				{
					return;
				}

				// Apply WarpBlend for all contexts
				// Note: For stereo warpblend will be called twice. This is not produce a bug, because input the same.
				InViewportProxy->GetProjectionPolicy_RenderThread()->ApplyWarpBlend_RenderThread(RHICmdList, &InViewportProxy.Get());

				FDisplayClusterMoviePipelineViewportManager::CopyResourceToRenderTarget_RenderThread(
					RHICmdList,
					&InViewportProxy.Get(), ContextNum,
					EDisplayClusterViewportResourceType::AdditionalTargetableResource,
					RenderTarget);
			});
	}
	else
	{
		// todo: add LOGF msg
	}
}
