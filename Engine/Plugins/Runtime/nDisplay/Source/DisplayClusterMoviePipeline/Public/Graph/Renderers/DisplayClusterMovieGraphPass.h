// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/Renderers/MovieGraphPathTracerPass.h"

class UDisplayClusterMovieGraphDeferredRenderPassNode;
class UDisplayClusterMovieGraphPathTracerRenderPassNode;
struct FDisplayClusterMovieGraphRenderCameraSource;

namespace UE::MovieGraph::Rendering
{
	/**
	 * nDisplay override of an MRG image pass.
	 * Member functions are defined in DisplayClusterMovieGraphPass.cpp, which instantiates the two passes below.
	 *
	 * @tparam TBasePass        MRG pass to extend: FMovieGraphDeferredPass, or FMovieGraphPathTracerPass which derives from it.
	 * @tparam TRenderPassNode  nDisplay render pass node that creates this pass.
	 */
	template<typename TBasePass, typename TRenderPassNode>
	struct TDisplayClusterMovieGraphPass : public TBasePass
	{
		//~ Begin FMovieGraphImagePassBase
		virtual UMovieGraphImagePassBaseNode* GetParentNode(UMovieGraphEvaluatedConfig* InConfig) const override;

		virtual void ModifyProjectionMatrixForTiling(
			const UE::MovieGraph::DefaultRenderer::FMovieGraphTilingParams& InTilingParams,
			const bool bInOrthographic, FMatrix& InOutProjectionMatrix, float& OutDoFSensorScale) const override;

		virtual void PostRendererSubmission(
			const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
			const UE::MovieGraph::DefaultRenderer::FRenderTargetInitParams& InRenderTargetInitParams,
			FCanvas& InCanvas,
			const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo) const override;

		virtual TSharedRef<FSceneViewFamilyContext> CreateSceneViewFamily(const FViewFamilyInitData& InInitData) const override;

		virtual FSceneView* CreateSceneView(
			const FSceneViewInitOptions& InInitOptions,
			TSharedRef<FSceneViewFamilyContext> InViewFamily,
			const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo) const override;

		virtual void Setup(
			TWeakObjectPtr<UMovieGraphDefaultRenderer> InRenderer,
			TWeakObjectPtr<UMovieGraphImagePassBaseNode> InRenderPassNode,
			const FMovieGraphRenderPassLayerData& InLayer) override;

		virtual DefaultRenderer::FRenderTargetInitParams GetRenderTargetInitParams(
			const FMovieGraphTimeStepData& InTimeData,
			const FIntPoint& InResolution) override;

		virtual void OnViewFamilySubmitted(
			const FMovieGraphSampleState& InSampleState,
			const DefaultRenderer::FRenderTargetInitParams& InRenderTargetInitParams,
			FRenderTarget* InRenderTarget,
			const DefaultRenderer::FCameraInfo& InCameraInfo,
			const bool bInIsOutputDiscarded) const override;

		virtual bool ShouldRenderAdditionalPostProcessMaterials() const override;

		virtual void ApplyMovieGraphOverridesToSampleState(FMovieGraphSampleState& SampleState) const override;
		//~ End FMovieGraphImagePassBase

	private:
		/** Returns the nDisplay camera source of this pass, or nullptr if the render pass node did not create one. */
		const FDisplayClusterMovieGraphRenderCameraSource* GetDisplayClusterCameraSource() const;
	};

	/** nDisplay override of FMovieGraphDeferredPass. */
	using FDisplayClusterMovieGraphDeferredPass = TDisplayClusterMovieGraphPass<FMovieGraphDeferredPass, UDisplayClusterMovieGraphDeferredRenderPassNode>;

	/** nDisplay override of FMovieGraphPathTracerPass. */
	using FDisplayClusterMovieGraphPathTracerPass = TDisplayClusterMovieGraphPass<FMovieGraphPathTracerPass, UDisplayClusterMovieGraphPathTracerRenderPassNode>;
}
