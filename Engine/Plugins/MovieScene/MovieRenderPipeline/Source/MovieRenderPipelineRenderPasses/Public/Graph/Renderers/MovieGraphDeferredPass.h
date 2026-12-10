// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Graph/Renderers/MovieGraphImagePassBase.h"

#define UE_API MOVIERENDERPIPELINERENDERPASSES_API

struct FSceneViewStateSystemMemoryMirror;

namespace UE::MovieGraph::Rendering
{
	struct FMovieGraphPostRendererSubmissionParams
	{
		UE::MovieGraph::FMovieGraphSampleState SampleState;
		UE::MovieGraph::DefaultRenderer::FRenderTargetInitParams RenderTargetInitParams;
		UE::MovieGraph::DefaultRenderer::FCameraInfo CameraInfo;
	};

	struct FMovieGraphDeferredPass : public FMovieGraphImagePassBase
	{
		// FMovieGraphImagePassBase Interface
		UE_API virtual void Setup(TWeakObjectPtr<UMovieGraphDefaultRenderer> InRenderer, TWeakObjectPtr<UMovieGraphImagePassBaseNode> InRenderPassNode, const FMovieGraphRenderPassLayerData& InLayer) override;
		UE_API virtual void Teardown() override;
		UE_API virtual void Render(const FMovieGraphTraversalContext& InFrameTraversalContext, const FMovieGraphTimeStepData& InTimeData) override;
		UE_API virtual void GatherOutputPasses(UMovieGraphEvaluatedConfig* InConfig, TArray<FMovieGraphRenderDataIdentifier>& OutExpectedPasses) const override;
		UE_API virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
		UE_API virtual FName GetBranchName() const override;
		UE_API virtual FString GetCameraName() const override;
		UE_API virtual UMovieGraphImagePassBaseNode* GetParentNode(UMovieGraphEvaluatedConfig* InConfig) const override;
		UE_API virtual bool ShouldDiscardOutput(const TSharedRef<FSceneViewFamilyContext>& InFamily, const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo) const override;
		UE_API virtual int32 GetRenderCameraIndex() const override;
		// End FMovieGraphImagePassBase

	protected:
		/** Data about the resolution and camera that can be used in the next render. */
		struct FResolutionAndCameraInfo
		{
			float OverscanFraction = 0.f;
			float CameraAspectRatio = 0.f;
			bool bRenderAllCameras = false;
			DefaultRenderer::FCameraInfo CameraInfo;
			FIntPoint BackbufferResolution;
			FIntPoint AccumulatorResolution;
			FIntRect AccumulatorResolutionCropRect;
			FIntPoint TileSize;
		};

		/** Result of CreateConfiguredView() — contains the fully configured ViewFamily, View, FViewFamilyInitData, and FSceneViewInitOptions. */
		struct FCreateViewResult
		{
			explicit FCreateViewResult(const TSharedRef<FSceneViewFamilyContext> InViewFamily);

			TSharedRef<FSceneViewFamilyContext> ViewFamily;
			FSceneView* View = nullptr;
			FViewFamilyInitData ViewFamilyInitData;
			FSceneViewInitOptions SceneViewInitOptions;
		};

		UE_API bool HasRenderResourceParametersChanged(const FIntPoint& AccumulatorResolution, const FIntPoint& BackbufferResolution) const;
		UE_API virtual void PostRendererSubmission(const UE::MovieGraph::FMovieGraphSampleState& InSampleState, const UE::MovieGraph::DefaultRenderer::FRenderTargetInitParams& InRenderTargetInitParams, FCanvas& InCanvas, const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo) const override;
		UE_API virtual FSceneViewStateInterface* GetSceneViewState(UMovieGraphImagePassBaseNode* ParentNodeThisFrame, int32_t TileX, int32_t TileY);

		/** Provides the resolution and camera information that should be used for the next render. */
		UE_API FResolutionAndCameraInfo GetResolutionAndCameraInfo(UMovieGraphEvaluatedConfig* InEvaluatedConfig) const;

		/**
		 * Encapsulates the shared view creation pipeline: GetSceneViewState -> CreateSceneViewFamily ->
		 * CreateViewInitOptions -> CalculateProjectionMatrix -> ModifyProjectionMatrixForTiling ->
		 * CreateSceneView -> ApplyMovieGraphOverrides. Used by both the base Render() and derived passes.
		 * Respects the bAutoRestoreViewStateMirror flag: when false, the per-call SystemMemoryMirrorRestore()
		 * is skipped so derived passes can manage restore/backup at their own granularity.
		 */
		UE_API FCreateViewResult CreateConfiguredView(
			UE::MovieGraph::DefaultRenderer::FCameraInfo& InOutCameraInfo,
			const FViewFamilyInitData& InViewFamilyInitData,
			const FIntPoint& InBackbufferResolution,
			const FIntPoint& InAccumulatorResolution,
			UMovieGraphImagePassBaseNode* InParentNode,
			const int32 TileX,
			const int32 TileY);

		/** Computes the projection matrix jitter amount for the current sample. Override to provide a custom jitter. */
		UE_API virtual FVector2D ComputeProjectionMatrixJitter(const FVector2D& InDefaultJitter, const FIntPoint& InBackbufferResolution) const;

		/**
		 * Called on the game thread once per submitted view family, right after BeginRenderingViewFamily() and after the
		 * render target's RTV to SRV transition has been enqueued. Lets passes that consume the result GPU-side (for example
		 * handing it to another system for compositing) access the render target without a CPU readback. No-op by default.
		 * 
		 * Unlike PostRendererSubmission(), this is called for every submission: each tile, each spatial sample, and warm-up
		 * or history-only samples. It is called whether or not the output is discarded or written to disk, and it is not
		 * delayed by the post-submission queue. Overrides should check bInIsOutputDiscarded, InCameraInfo's tiling/sampling
		 * params (and InSampleState) if only specific samples are relevant.
		 *
		 * InRenderTarget is pooled and gets overwritten by the next submission of this pass. Any work that reads it must be
		 * enqueued on the render thread from within this call so it runs in order.
		 *
		 * bInIsOutputDiscarded is true when the renderer discards the result of this submission: warm-up and history-only
		 * samples, and samples rejected by ShouldDiscardOutput() (e.g. every path tracer sample before the last, while it is
		 * still converging). Such submissions never reach PostRendererSubmission(). It does not depend on whether the pass
		 * writes its beauty pass to disk.
		 *
		 * Note: this is called only from FMovieGraphDeferredPass::Render(). Derived passes that override Render() with their
		 *       own submission path must call it themselves if they want this behavior.
		 */
		UE_API virtual void OnViewFamilySubmitted(
			const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
			const UE::MovieGraph::DefaultRenderer::FRenderTargetInitParams& InRenderTargetInitParams,
			FRenderTarget* InRenderTarget,
			const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo,
			const bool bInIsOutputDiscarded) const;

		/**
		 * Whether this pass renders and outputs the parent node's additional post-process materials.
		 * Returning false drops only the PPM passes, the beauty pass is unaffected.
		 */
		UE_API virtual bool ShouldRenderAdditionalPostProcessMaterials() const;

		/**
		 * Populates the standard per-layer/per-view metadata (camera matrices, location/rotation,
		 * cine-camera attributes, blended PP settings) shared by all deferred-style passes. Derived passes
		 * that build their own SampleState should call this so their layers carry the same camera/view
		 * metadata as stock deferred passes.
		 */
		static UE_API void WritePerViewMetadata(
			TMap<FString, FString>& InOutMetadata,
			const FSceneView& InView,
			const FSceneViewInitOptions& InViewInitOptions,
			const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo,
			const FMovieGraphRenderDataIdentifier& InIdentifier);

	protected:
		FMovieGraphRenderPassLayerData LayerData;

		/** Unique identifier passed in GatherOutputPasses and with each render that identifies the data produced by this renderer. */
		FMovieGraphRenderDataIdentifier RenderDataIdentifier;

		UE_DEPRECATED(5.6, "SceneViewState is no longer used. Use SceneViewStates instead with reference at FIntPoint(0,0).")
		FSceneViewStateReference SceneViewState;

		// Scene View history used by the renderer. When using an auto-exposure pass it'll use (-1, -1), otherwise one-per tile (and one at 0,0 if not using tiling).
		TMap<FIntPoint, FSceneViewStateReference> SceneViewStates;

		// Used when using Page to System Memory
		TPimplPtr<FSceneViewStateSystemMemoryMirror> SystemMemoryMirror;

		/**
		 * When true (default), CreateConfiguredView() calls SystemMemoryMirrorRestore() on the view state
		 * returned by GetSceneViewState (gated on GetEnableHistoryPerTile() && GetEnablePageToSystemMemory()).
		 * Derived passes that reuse the same view state across multiple renders within a single logical
		 * iteration should clear this flag in Setup() and backup/restore view state as needed.
		 */
		bool bAutoRestoreViewStateMirror = true;

		// The number of frames to delay to send frames from SubmissionQueue to post-render submission.
		int32 FramesToDelayPostSubmission;
		
		// If using cooldown, the number of cool-down frames we still need to process.
		int32 RemainingCooldownReadbackFrames;

		// FIFO queue of rendered frames. It allows frames to be sent to post-render submission with a delay if needed (e.g., when temporal denoising is used with path tracers).  
		TQueue<FMovieGraphPostRendererSubmissionParams> SubmissionQueue;

		// Did we initialize a auto-exposure sceneview history during setup?
		bool bHasAutoExposurePass = false;

		/** Whether the main beauty pass should be written to disk. Turn this off if only the PPM passes should be written. */
		bool bWriteBeautyPassToDisk = true;

		// Track the last Accumulator resolution we used, so that we can detect when it is changed and log that information.
		FIntPoint PrevAccumulatorResolution;

		// Track the last backbuffer resolution we used, so that we can detect when it is changed and log that information.
		FIntPoint PrevBackbufferResolution;
	}; 
}

#undef UE_API
