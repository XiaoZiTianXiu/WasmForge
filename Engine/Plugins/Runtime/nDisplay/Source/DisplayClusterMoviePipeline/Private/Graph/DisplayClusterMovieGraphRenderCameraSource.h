// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/MovieGraphRenderCameraSource.h"

#include "DisplayClusterMoviePipelineViewportManager.h"
#include "DisplayClusterMoviePipelineViewportCameraInfo.h"

#include "DisplayClusterMoviePipelineEnums.h"
#include "DisplayClusterMoviePipelineRenderSettings.h"

#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphDefaultRenderer.h"

#include "Render/PostProcess/IDisplayClusterBloom.h"

class IDisplayClusterViewportProxy;
class UDisplayClusterMovieGraphDeferredRenderPassNode;
struct FMovieGraphResolveArgs;
struct FMovieGraphRenderDataIdentifier;

/**
 * nDisplay implementation of FMovieGraphRenderCameraSource.
 *
 * Replaces the default MRP cameras with the nDisplay viewports defined by a render pass node.
 * During Initialize(), it resolves the root actor, enumerates viewports across all cluster nodes,
 * and creates one FDisplayClusterMoviePipelineViewportManager per node so that multiple nDisplay
 * instances in the same graph can render independently.
 */
struct FDisplayClusterMovieGraphRenderCameraSource
	: public FMovieGraphRenderCameraSource
{
	FDisplayClusterMovieGraphRenderCameraSource()
		: ClusterInfo(MakeShared<UE::DisplayClusterMoviePipeline::FClusterInfo>())
		, RenderSettings(MakeShared<UE::DisplayClusterMoviePipeline::FRenderSettings>())
		, Bloom(IDisplayClusterBloom::Create())
	{ }

	/** Releases the bloom the cluster nodes share. */
	virtual ~FDisplayClusterMovieGraphRenderCameraSource();

public:
	// FMovieGraphRenderCameraSource Interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual void OnBeginFrame(const UMovieGraphPipeline* InMoviePipeline, const FMovieGraphTimeStepData* InTimeData) override;

	virtual int32 GetNumCameras() const override { return CameraViewports.Num(); }

	virtual bool GetCameraName(const int32 InCameraIndex, FString& OutCameraName) const override;
	virtual bool GetCameraViewActor(const int32 InCameraIndex, AActor*& OutCameraActor) const override;
	virtual bool GetCameraOverscan(const int32 InCameraIndex, float& OutCameraOverscan) const override;

	virtual bool GetCameraViewInfo(const int32 InCameraIndex, FMinimalViewInfo& OutViewInfo) const override;
	virtual void SetupCameraViewProjectionData(const int32 InCameraIndex, FSceneViewProjectionData& InOutProjectionData) const override;

	virtual bool GetCameraOverscannedResolution(const int32 InCameraIndex, FIntPoint& InOutOverscannedResolution, FIntRect& InOutOverscanCropRectangle, float& InOutOverscanFraction) const override;
	// ~FMovieGraphRenderCameraSource Interface

public:
	/**
	 * Resolves the root actor and viewports, creates per-cluster-node viewport managers, and
	 * populates this source with the resulting render pass layer data.
	 * Returns false if the root actor could not be resolved or no viewports are available.
	 *
	 * @param InRenderPassNode      Render pass node providing configuration (output method, viewports, etc.).
	 * @param InMovieGraphPipeline  Active pipeline, used to resolve the sequence player and world.
	 * @param InEvaluatedConfig     Evaluated graph config for the current shot.
	 * @param InTileCount           the result of GetTileCount() from render pass node.
	 */
	template<typename TDisplayClusterRenderPassNode>
	bool Initialize(
		const TDisplayClusterRenderPassNode& InRenderPassNode,
		const UMovieGraphPipeline* InMovieGraphPipeline,
		const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
		const FIntPoint& InTileCount);

	/**
	 * Implements FMovieGraphImagePassBase::ModifyProjectionMatrixForTiling() for nDisplay.
	 * Replaces the matrix with the tile's sub-frustum of the nDisplay asymmetric frustum.
	 *
	 * @param InCameraIndex         Index into the camera viewport list.
	 * @param InTilingParams        Tiling configuration for the current sample.
	 * @param bInOrthographic       Whether the camera uses an orthographic projection (unused: nDisplay is always perspective).
	 * @param InOutProjectionMatrix Projection matrix to adjust for the current tile.
	 * @param OutDoFSensorScale     Receives the sensor scale factor used for depth-of-field calculations.
	 * @return                      True if the matrix was replaced; false to fall back to the MRG implementation (no tiling, or no valid viewport context).
	 */
	bool ModifyProjectionMatrixForTiling(
		const int32 InCameraIndex,
		const UE::MovieGraph::DefaultRenderer::FMovieGraphTilingParams& InTilingParams,
		const bool bInOrthographic,
		FMatrix& InOutProjectionMatrix,
		float& OutDoFSensorScale) const;

	/**
	 * Returns the set of nDisplay filename tokens for the UI, every token with an empty value (no DCRA or live viewports are present in that context).
	 *
	 * @param InRenderDataIdentifier  Identifier used to derive the metadata path prefix.
	 * @param OutMergedFormatArgs     Receives the nDisplay filename and metadata token entries.
	 */
	static void GetFormatResolveArgs(const FMovieGraphRenderDataIdentifier& InRenderDataIdentifier, FMovieGraphResolveArgs& OutMergedFormatArgs);

	/**
	 * Applies nDisplay-specific overrides (e.g. layer name) to the sample state for the given camera.
	 *
	 * @param InCameraIndex          Index into the camera viewport list.
	 * @param InRenderDataIdentifier Identifier for the current render data, used to derive per-viewport overrides.
	 * @param InOutSampleState       Sample state to modify in place.
	 */
	void ApplyCameraOverridesToSampleState(
		const int32 InCameraIndex,
		const FMovieGraphRenderDataIdentifier& InRenderDataIdentifier,
		UE::MovieGraph::FMovieGraphSampleState& InOutSampleState) const;

	/**
	 * Called after MRG submits the view family of the given camera, for samples whose output is kept.
	 * Runs the nDisplay viewport processing (OCIO, gamma, post-process, mips) on what MRG rendered:
	 *   1. Sets the MRG render target as the internal RTT of the camera's nDisplay viewport.
	 *      For inner frustum and chromakey cameras, this is the matching viewport on every cluster node
	 *      (see GetViewportProxiesSharingRenderTarget()), so the outer viewports of each node can composite it.
	 *   2. Calls IDisplayClusterViewportProxy::UpdateDeferredResources_RenderThread() on each of those viewports.
	 *   3. Copies the processed result of the first viewport back into the MRG render target.
	 * The work runs in a render command.
	 *
	 * @param InCameraIndex   Index into the camera viewport list.
	 * @param InRenderTarget  Render target MRG rendered this camera into; processed in place.
	 */
	void OnViewFamilySubmitted(const int32 InCameraIndex, FRenderTarget* InRenderTarget) const;

	/**
	 * Called after the renderer submits a frame; applies warp-blend to the canvas render target for the given camera.
	 *
	 * @param InCameraIndex             Index into the camera viewport list.
	 * @param InSampleState             Sample state for the current frame.
	 * @param InRenderTargetInitParams  Parameters used to initialize the render target.
	 * @param InCanvas                  Canvas whose render target receives the warp-blend result.
	 * @param InCameraInfo              Camera and tiling parameters for the current sample.
	 */
	void PostRendererSubmission(
		const int32 InCameraIndex,
		const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
		const UE::MovieGraph::DefaultRenderer::FRenderTargetInitParams& InRenderTargetInitParams,
		FCanvas& InCanvas,
		const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo) const;

	/**
	 * Called after MRG creates the scene view; lets the nDisplay viewport configure it for the camera's context.
	 * Applies the capture mode setup (e.g. no ray tracing for ICVFX chromakey and lightcard, unless path traced),
	 * the viewport's visibility settings (hidden / show-only actor lists), camera motion blur, depth of field and OCIO.
	 * When 'Include OCIO' is enabled and the viewport has a valid OCIO, adds a view extension to InOutViewFamily
	 * that applies the viewport OCIO after the tonemapper. Also adds a view extension that applies nDisplay's seamless
	 * bloom to the views that get it in place of the engine's bloom (Stage Settings > Bloom Settings).
	 * nDisplay cluster-only features are skipped.
	 *
	 * @param InCameraIndex    Index into the camera viewport list.
	 * @param InOutViewFamily  View family that owns the view.
	 * @param InOutView        Scene view to modify in place.
	 */
	void ApplyViewportSettingsToSceneView(const int32 InCameraIndex, FSceneViewFamily& InOutViewFamily, FSceneView& InOutView) const;

	/**
	 * Called before MRG creates the view family; applies the show flags of the camera's nDisplay viewport.
	 * (e.g. an ICVFX CK/LC viewport renders essentially unlit, without post-processing).
	 *
	 * @param InCameraIndex         Index into the camera viewport list.
	 * @param InOutEngineShowFlags  Show flags to modify in place.
	 */
	void SetupEngineShowFlags(const int32 InCameraIndex, FEngineShowFlags& InOutEngineShowFlags) const;

	/**
	 * Determines whether a viewport should be excluded from the output.
	 * nDisplay viewports may be hidden from the backbuffer but still used for
	 * ICVFX compositing, media sharing, or other purposes.
	 *
	 * @return True if Warp Blend is enabled and the viewport is not visible in the backbuffer.
	 */
	bool IsExcludedFromOutput(const int32 InCameraIndex) const;

	/** Returns true if PostRendererSubmission() applies Warp Blend to the render target of the specified camera. */
	bool IsWarpBlendApplied(const int32 InCameraIndex) const;

	/**
	 * True if the camera at InCameraIndex renders and outputs the additional post-process materials.
	 * - Inner frustum, Chromakey and light cards: never.
	 * - Outer viewports: only when not warped, because the PPM buffers are read back before warp-blend.
	 */
	bool ShouldRenderAdditionalPostProcessMaterials(const int32 InCameraIndex) const;

public:
	/**
	 * Returns the viewport for the given camera index, or nullptr if out of range.
	 *
	 * @param CameraIndex    Index into the camera viewport list.
	 * @param OutContextNum  Receives the view context index (0 = mono/left, 1 = right).
	 * @return               The viewport, or nullptr if CameraIndex is out of range.
	 */
	inline IDisplayClusterViewport* FindViewport(const int32 CameraIndex, int32& OutContextNum) const
	{
		OutContextNum = 0;

		if (CameraViewports.IsValidIndex(CameraIndex))
		{
			OutContextNum = CameraViewports[CameraIndex].ContextNum;
			return FindViewport(CameraViewports[CameraIndex]);
		}

		return nullptr;
	}

	/**
	 * Returns the viewport proxies that share the camera's RTT.
	 *
	 * Every cluster node creates its own inner frustum and chromakey viewports for the same ICVFX camera,
	 * but MRG renders them only once, so they all share one RTT. For any other camera, only the camera's
	 * own viewport proxy is returned.
	 * Note: setups where the inner frustum uses per-node OCIO are not covered.
	 *
	 * @param CameraIndex    Index into the camera viewport list.
	 * @param OutContextNum  Receives the view context index (0 = mono/left, 1 = right).
	 * @return               Viewport proxies sharing the RTT; empty if CameraIndex is out of range or no viewport is found.
	 */
	TArray<TSharedRef<IDisplayClusterViewportProxy, ESPMode::ThreadSafe>> GetViewportProxiesSharingRenderTarget(const int32 CameraIndex, int32& OutContextNum) const;

	/**
	 * Returns the viewport for the given camera entry, or nullptr if the cluster node or viewport is not found.
	 *
	 * @param InCamera  Camera entry identifying the cluster node and viewport to look up.
	 * @return          The viewport, or nullptr if the cluster node or viewport ID is not registered.
	 */
	inline IDisplayClusterViewport* FindViewport(const UE::DisplayClusterMoviePipeline::FViewportCameraInfo& InCamera) const
	{
		if (const TSharedRef<FDisplayClusterMoviePipelineViewportManager, ESPMode::ThreadSafe>* DeviceContext = ClusterNodes.Find(InCamera.ClusterNodeInfo->Id))
		{
			return (*DeviceContext)->ViewportManagerRef->FindViewport(InCamera.ViewportId);
		}

		return nullptr;
	}

private:
	/**
	 * Pushes the render features of RenderSettings to the viewport manager of every cluster node.
	 * The viewport managers copy them only on creation, so call this whenever RenderSettings changes
	 * after the cluster nodes have been created.
	 */
	void UpdateClusterNodesRenderFeatures();

private:
	/** Root actor info, populated by Initialize(). Shared with every entry in CameraViewports. */
	TSharedRef<UE::DisplayClusterMoviePipeline::FClusterInfo> ClusterInfo;

	/** Cached render settings. */
	const TSharedRef<UE::DisplayClusterMoviePipeline::FRenderSettings> RenderSettings;

	/**
	 * nDisplay's seamless bloom, shared by the viewport managers of every cluster node, which render the same frames, so each
	 * bloom map and its blurs are made once a frame for all of them. A render layer has one of its own, as layers can hide
	 * different actors from the scene and so from the maps.
	 */
	const TSharedRef<IDisplayClusterBloom, ESPMode::ThreadSafe> Bloom;

	/** Viewports selected for rendering this shot, populated by Initialize(). */
	TArray<UE::DisplayClusterMoviePipeline::FViewportCameraInfo> CameraViewports;

	/**
	 * One viewport manager per cluster node (keyed by node ID).
	 * Each node gets its own manager instead of sharing the DCRA's manager,
	 * so multiple nDisplay nodes in the same graph can render independently.
	 */
	TMap<FString, TSharedRef<FDisplayClusterMoviePipelineViewportManager, ESPMode::ThreadSafe>> ClusterNodes;
};
