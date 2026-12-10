// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Renderers/DisplayClusterMovieGraphPass.h"

#include "Graph/DisplayClusterMovieGraphRenderCameraSource.h"
#include "Graph/Nodes/DisplayClusterMovieGraphDeferredPassNode.h"
#include "Graph/Nodes/DisplayClusterMovieGraphPathTracerPassNode.h"

#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphDefaultRenderer.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/Nodes/MovieGraphCameraNode.h"

#include "MoviePipelineUtils.h"

namespace UE::MovieGraph::Rendering
{
	template<typename TBasePass, typename TRenderPassNode>
	const FDisplayClusterMovieGraphRenderCameraSource* TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::GetDisplayClusterCameraSource() const
	{
		return static_cast<const FDisplayClusterMovieGraphRenderCameraSource*>(this->GetRenderCameraSource().Get());
	}

	template<typename TBasePass, typename TRenderPassNode>
	void TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::ModifyProjectionMatrixForTiling(const UE::MovieGraph::DefaultRenderer::FMovieGraphTilingParams& InTilingParams, const bool bInOrthographic, FMatrix& InOutProjectionMatrix, float& OutDoFSensorScale) const
	{
		if (const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource())
		{
			if (CameraSource->ModifyProjectionMatrixForTiling(this->GetRenderCameraIndex(), InTilingParams, bInOrthographic, InOutProjectionMatrix, OutDoFSensorScale))
			{
				return;
			}
		}

		TBasePass::ModifyProjectionMatrixForTiling(InTilingParams, bInOrthographic, InOutProjectionMatrix, OutDoFSensorScale);
	}

	template<typename TBasePass, typename TRenderPassNode>
	void TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::PostRendererSubmission(
		const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
		const UE::MovieGraph::DefaultRenderer::FRenderTargetInitParams& InRenderTargetInitParams,
		FCanvas& InCanvas,
		const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo) const
	{
		if (const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource())
		{
			CameraSource->PostRendererSubmission(this->GetRenderCameraIndex(), InSampleState, InRenderTargetInitParams, InCanvas, InCameraInfo);
		}

		this->FMovieGraphImagePassBase::PostRendererSubmission(InSampleState, InRenderTargetInitParams, InCanvas, InCameraInfo);
	}

	template<typename TBasePass, typename TRenderPassNode>
	TSharedRef<FSceneViewFamilyContext> TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::CreateSceneViewFamily(const FViewFamilyInitData& InInitData) const
	{
		const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource();

		FViewFamilyInitData ViewFamilyInitData = InInitData;
		if (CameraSource)
		{
			// Apply the nDisplay capture mode show flags before MRG applies the view mode and CVar overrides.
			CameraSource->SetupEngineShowFlags(this->GetRenderCameraIndex(), ViewFamilyInitData.ShowFlags);
		}

		TSharedRef<FSceneViewFamilyContext> ViewFamily = TBasePass::CreateSceneViewFamily(ViewFamilyInitData);

		return ViewFamily;
	}

	template<typename TBasePass, typename TRenderPassNode>
	FSceneView* TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::CreateSceneView(
		const FSceneViewInitOptions& InInitOptions,
		TSharedRef<FSceneViewFamilyContext> InViewFamily,
		const UE::MovieGraph::DefaultRenderer::FCameraInfo& InCameraInfo) const
	{
		if (FSceneView* SceneView = TBasePass::CreateSceneView(InInitOptions, InViewFamily, InCameraInfo))
		{
			if (const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource())
			{
				CameraSource->ApplyViewportSettingsToSceneView(this->GetRenderCameraIndex(), InViewFamily.Get(), *SceneView);
			}

			return SceneView;
		}

		return nullptr;
	}

	template<typename TBasePass, typename TRenderPassNode>
	void TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::Setup(
		TWeakObjectPtr<UMovieGraphDefaultRenderer> InRenderer,
		TWeakObjectPtr<UMovieGraphImagePassBaseNode> InRenderPassNode,
		const FMovieGraphRenderPassLayerData& InLayer)
	{
		TBasePass::Setup(InRenderer, InRenderPassNode, InLayer);

		if (const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource())
		{
			if (CameraSource->IsExcludedFromOutput(this->GetRenderCameraIndex()))
			{
				// Renders normally into the pooled render target, but is neither registered with the
				// output merger (GatherOutputPasses) nor read back to the CPU (Render). The result stays
				// GPU-side for the nDisplay composition stage.
				this->bWriteBeautyPassToDisk = false;
			}
		}
	}

	// Keep internal layers out of the Render Preview window too.
	template<typename TBasePass, typename TRenderPassNode>
	DefaultRenderer::FRenderTargetInitParams TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::GetRenderTargetInitParams(
		const FMovieGraphTimeStepData& InTimeData, const FIntPoint& InResolution)
	{
		DefaultRenderer::FRenderTargetInitParams InitParams =
			TBasePass::GetRenderTargetInitParams(InTimeData, InResolution);

		if (const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource())
		{
			if (CameraSource->IsExcludedFromOutput(this->GetRenderCameraIndex()))
			{
				InitParams.bIncludeInPreviewWindow = false;
			}
		}

		return InitParams;
	}

	template<typename TBasePass, typename TRenderPassNode>
	void TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::OnViewFamilySubmitted(
		const FMovieGraphSampleState& InSampleState,
		const DefaultRenderer::FRenderTargetInitParams& InRenderTargetInitParams,
		FRenderTarget* InRenderTarget,
		const DefaultRenderer::FCameraInfo& InCameraInfo,
		const bool bInIsOutputDiscarded) const
	{
		// Skip results the renderer discards: they never reach PostRendererSubmission(), where the outer viewports composite.
		// These are the warm-up and history-only samples, and for the path tracer every sample before the last, while the
		// image is still converging.
		if (!InRenderTarget || bInIsOutputDiscarded)
		{
			return;
		}

		if (const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource())
		{
			CameraSource->OnViewFamilySubmitted(this->GetRenderCameraIndex(), InRenderTarget);
		}
	}

	template<typename TBasePass, typename TRenderPassNode>
	bool TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::ShouldRenderAdditionalPostProcessMaterials() const
	{
		if (const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource())
		{
			return CameraSource->ShouldRenderAdditionalPostProcessMaterials(this->GetRenderCameraIndex());
		}

		return TBasePass::ShouldRenderAdditionalPostProcessMaterials();
	}

	template<typename TBasePass, typename TRenderPassNode>
	void TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::ApplyMovieGraphOverridesToSampleState(FMovieGraphSampleState& SampleState) const
	{
		TBasePass::ApplyMovieGraphOverridesToSampleState(SampleState);

		if (const FDisplayClusterMovieGraphRenderCameraSource* CameraSource = GetDisplayClusterCameraSource())
		{
			CameraSource->ApplyCameraOverridesToSampleState(this->GetRenderCameraIndex(), this->RenderDataIdentifier, SampleState);
		}
	}

	template<typename TBasePass, typename TRenderPassNode>
	UMovieGraphImagePassBaseNode* TDisplayClusterMovieGraphPass<TBasePass, TRenderPassNode>::GetParentNode(UMovieGraphEvaluatedConfig* InConfig) const
	{
		const bool bIncludeCDOs = true;
		TRenderPassNode* ParentNode = InConfig->GetSettingForBranch<TRenderPassNode>(this->GetBranchName(), bIncludeCDOs);

		if (!ensureMsgf(ParentNode, TEXT("The nDisplay render pass should not exist without a %s in the graph."), *TRenderPassNode::StaticClass()->GetName()))
		{
			return nullptr;
		}

		return ParentNode;
	}

	// Explicit instantiations: the member functions are defined in this TU only, and the render pass
	// nodes in other TUs need these symbols to be emitted here so the linker can resolve them.
	template struct TDisplayClusterMovieGraphPass<FMovieGraphDeferredPass, UDisplayClusterMovieGraphDeferredRenderPassNode>;
	template struct TDisplayClusterMovieGraphPass<FMovieGraphPathTracerPass, UDisplayClusterMovieGraphPathTracerRenderPassNode>;
}
