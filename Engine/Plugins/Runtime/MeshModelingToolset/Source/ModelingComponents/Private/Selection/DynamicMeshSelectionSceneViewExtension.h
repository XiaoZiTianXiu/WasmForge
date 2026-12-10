// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Transform.h"
#include "RenderGraphFwd.h"
#include "SceneViewExtension.h"
#include "Selection/DynamicMeshSelectables.h"
#include "Selection/DynamicMeshSelectionVisibilityBufferCache.h"
#include "Selection/GeometrySelectionVisualizer.h"
#include "Selections/GeometrySelection.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UPrimitiveComponent;

namespace UE::Geometry
{

class FDynamicMeshSelectionSceneViewExtension : public FWorldSceneViewExtension
{
public:
	FDynamicMeshSelectionSceneViewExtension(const FAutoRegister& InAutoRegister, UWorld* InWorld);

	void SetVisible(bool bInVisible);
	void SetStyle(const FGeometrySelectionVisualizerStyle& InStyle);
	void SetShowBackFaces(bool bInShowBackFaces);
	void SetLocalToWorld(const FTransform& InLocalToWorld);
	void SetSelectable(
		const FDynamicMeshSelectables::FSelectionMode& InMode, FDynamicMeshSelectableModeData::FRenderDataPtr InModeRenderData);
	void SetSelection(FDynamicMeshSelectableBitMaskGPUPtr InMask, FDynamicMeshSelectableSoftWeightsGPUPtr InSoftWeights);
	void SetHover(FDynamicMeshSelectableBitMaskGPUPtr InMask);
	void SetMarqueePreview(FDynamicMeshSelectableBitMaskGPUPtr InSelectableInRegionMask, EGeometrySelectionChangeType InChangeType);
	void SetVisibilityBufferCache(FDynamicMeshSelectionVisibilityBufferCachePtr InVisibilityBufferCache);
	void SetMeshComponent(const UPrimitiveComponent* InMeshComponent);

	virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override;

	virtual void PostCreateSceneRenderer(const FSceneViewFamily& InViewFamily, ISceneRenderer* InRenderer) override;

	virtual void PreRenderViewFamily_RenderThread(FRDGBuilder& InOutGraphBuilder, FSceneViewFamily& InOutViewFamily) override;

	virtual void PrePostProcessPass_RenderThread(
		FRDGBuilder& InOutGraphBuilder, const FSceneView& InView, const FPostProcessingInputs& InPostProcessInputs) override;

	virtual void PrePostProcessPassMobile_RenderThread(
		FRDGBuilder& InOutGraphBuilder, const FSceneView& InView, const FMobilePostProcessingInputs& InPostProcessInputs) override;

private:
	struct FDisplayState
	{
		bool bVisible = false;
		FGeometrySelectionVisualizerStyle Style;
		bool bShowBackFaces = true;
		FTransform LocalToWorld = FTransform::Identity;

		FDynamicMeshSelectables::FSelectionMode Mode;
		FDynamicMeshSelectableModeData::FRenderDataPtr ModeRenderData;
		FDynamicMeshSelectableBitMaskGPUPtr SelectionMask;
		FDynamicMeshSelectableBitMaskGPUPtr HoverMask;
		FDynamicMeshSelectableSoftWeightsGPUPtr SoftWeights;

		FDynamicMeshSelectableBitMaskGPUPtr MarqueePreviewSelectableInRegionMask;
		EGeometrySelectionChangeType MarqueePreviewChangeType = EGeometrySelectionChangeType::Replace;

		FDynamicMeshSelectionVisibilityBufferCachePtr VisibilityBufferCache;

		bool CanRender_RenderThread() const
		{
			return bVisible && ModeRenderData.IsValid()
				&& ModeRenderData->DeriveVisibilityPositionsFunc && ModeRenderData->AddOverlayPassesFunc;
		}
	};

	void Render_RenderThread(
		FRDGBuilder& InOutGraphBuilder,
		const FSceneView& InView,
		FRDGTextureRef InOutSceneColor,
		FRDGTextureRef InSceneDepth);

	FDisplayState DisplayState;
	bool bDisplayDirty = false;

	// Game thread only. Hidden in wireframe views while the overlay is shown, since the overlay draws its edges.
	TWeakObjectPtr<const UPrimitiveComponent> MeshComponent;

	FDisplayState DisplayState_RenderThread;
};

} // namespace UE::Geometry
