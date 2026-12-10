// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshSelectionSceneViewExtension.h"

#include "Components/PrimitiveComponent.h"
#include "FXRenderingUtils.h"
#include "GlobalShader.h"
#include "Math/TranslationMatrix.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector4.h"
#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"
#include "PixelFormat.h"
#include "PixelShaderUtils.h"
#include "PostProcess/MobilePostProcessInputs.h"
#include "PostProcess/PostProcessInputs.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RHIStaticStates.h"
#include "SceneTexturesConfig.h"
#include "SceneView.h"
#include "Selection/DynamicMeshSelectableOverlayPass.h"
#include "Selection/DynamicMeshSelectionPixelSpace.h"
#include "Selection/DynamicMeshSelectionTriangleVisibilityPass.h"
#include "SystemTextures.h"

namespace UE::Geometry
{

namespace DynamicMeshSelectionSceneViewExtensionLocals
{

static FRDGBufferRef RegisterEyeAdaptation(FRDGBuilder& InOutGraphBuilder, const FSceneView& InView)
{
	if (InView.HasValidEyeAdaptationBuffer())
	{
		return InOutGraphBuilder.RegisterExternalBuffer(
			InView.GetEyeAdaptationBuffer(), ERDGBufferFlags::MultiFrame);
	}

	return GSystemTextures.GetDefaultStructuredBuffer(InOutGraphBuilder, sizeof(FVector4f), FVector4f::One());
}

} // namespace DynamicMeshSelectionSceneViewExtensionLocals

using namespace DynamicMeshSelectionSceneViewExtensionLocals;

FDynamicMeshSelectionSceneViewExtension::FDynamicMeshSelectionSceneViewExtension(
	const FAutoRegister& InAutoRegister, UWorld* InWorld)
	: FWorldSceneViewExtension(InAutoRegister, InWorld)
{
}

void FDynamicMeshSelectionSceneViewExtension::SetVisible(bool bInVisible)
{
	const bool bBecameHidden = DisplayState.bVisible && bInVisible == false;

	DisplayState.bVisible = bInVisible;
	bDisplayDirty = true;

	if (bBecameHidden && DisplayState.VisibilityBufferCache.IsValid())
	{
		DisplayState.VisibilityBufferCache->Reset();
	}
}

void FDynamicMeshSelectionSceneViewExtension::SetStyle(const FGeometrySelectionVisualizerStyle& InStyle)
{
	DisplayState.Style = InStyle;
	bDisplayDirty = true;
}

void FDynamicMeshSelectionSceneViewExtension::SetShowBackFaces(bool bInShowBackFaces)
{
	DisplayState.bShowBackFaces = bInShowBackFaces;
	bDisplayDirty = true;
}

void FDynamicMeshSelectionSceneViewExtension::SetLocalToWorld(const FTransform& InLocalToWorld)
{
	DisplayState.LocalToWorld = InLocalToWorld;
	bDisplayDirty = true;
}

void FDynamicMeshSelectionSceneViewExtension::SetSelectable(
	const FDynamicMeshSelectables::FSelectionMode& InMode, FDynamicMeshSelectableModeData::FRenderDataPtr InModeRenderData)
{
	DisplayState.Mode = InMode;
	DisplayState.ModeRenderData = MoveTemp(InModeRenderData);
	DisplayState.SelectionMask.Reset();
	DisplayState.HoverMask.Reset();
	DisplayState.SoftWeights.Reset();
	DisplayState.MarqueePreviewSelectableInRegionMask.Reset();
	bDisplayDirty = true;
}

void FDynamicMeshSelectionSceneViewExtension::SetSelection(
	FDynamicMeshSelectableBitMaskGPUPtr InMask, FDynamicMeshSelectableSoftWeightsGPUPtr InSoftWeights)
{
	DisplayState.SelectionMask = MoveTemp(InMask);
	DisplayState.SoftWeights = MoveTemp(InSoftWeights);
	bDisplayDirty = true;
}

void FDynamicMeshSelectionSceneViewExtension::SetHover(FDynamicMeshSelectableBitMaskGPUPtr InMask)
{
	DisplayState.HoverMask = MoveTemp(InMask);
	bDisplayDirty = true;
}

void FDynamicMeshSelectionSceneViewExtension::SetMarqueePreview(
	FDynamicMeshSelectableBitMaskGPUPtr InSelectableInRegionMask, EGeometrySelectionChangeType InChangeType)
{
	DisplayState.MarqueePreviewSelectableInRegionMask = MoveTemp(InSelectableInRegionMask);
	DisplayState.MarqueePreviewChangeType = InChangeType;
	bDisplayDirty = true;
}

void FDynamicMeshSelectionSceneViewExtension::SetVisibilityBufferCache(
	FDynamicMeshSelectionVisibilityBufferCachePtr InVisibilityBufferCache)
{
	DisplayState.VisibilityBufferCache = MoveTemp(InVisibilityBufferCache);
	bDisplayDirty = true;
}

void FDynamicMeshSelectionSceneViewExtension::SetMeshComponent(const UPrimitiveComponent* InMeshComponent)
{
	MeshComponent = InMeshComponent;
}

void FDynamicMeshSelectionSceneViewExtension::SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView)
{
	// Views are rebuilt every frame, so the component reappears as soon as this stops adding it
	if (DisplayState.bVisible == false || DisplayState.ModeRenderData.IsValid() == false
		|| InViewFamily.EngineShowFlags.Wireframe == false)
	{
		return;
	}

	const UPrimitiveComponent* Component = MeshComponent.Get();
	if (Component == nullptr)
	{
		return;
	}

	const FPrimitiveComponentId ComponentId = Component->GetPrimitiveSceneId();
	if (ComponentId.IsValid())
	{
		InView.HiddenPrimitives.Add(ComponentId);
	}
}

void FDynamicMeshSelectionSceneViewExtension::PostCreateSceneRenderer(
	const FSceneViewFamily& InViewFamily, ISceneRenderer* InRenderer)
{
	if (bDisplayDirty == false)
	{
		return;
	}

	bDisplayDirty = false;

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectionSetDisplay)(
		[Extension = SharedThis(this), DisplayState = DisplayState](FRHICommandListImmediate&)
		{
			Extension->DisplayState_RenderThread = DisplayState;
		});
}

void FDynamicMeshSelectionSceneViewExtension::PreRenderViewFamily_RenderThread(
	FRDGBuilder& InOutGraphBuilder, FSceneViewFamily& InOutViewFamily)
{
	if (DisplayState_RenderThread.VisibilityBufferCache.IsValid())
	{
		DisplayState_RenderThread.VisibilityBufferCache->PollSurfaceHitReadbacks_RenderThread();
	}
}

void FDynamicMeshSelectionSceneViewExtension::PrePostProcessPass_RenderThread(
	FRDGBuilder& InOutGraphBuilder, const FSceneView& InView, const FPostProcessingInputs& InPostProcessInputs)
{
	if (InPostProcessInputs.SceneTextures == nullptr)
	{
		return;
	}

	Render_RenderThread(
		InOutGraphBuilder, InView, InPostProcessInputs.SceneTextures->GetContents()->SceneColorTexture,
		InPostProcessInputs.SceneTextures->GetContents()->SceneDepthTexture);
}

void FDynamicMeshSelectionSceneViewExtension::PrePostProcessPassMobile_RenderThread(
	FRDGBuilder& InOutGraphBuilder, const FSceneView& InView, const FMobilePostProcessingInputs& InPostProcessInputs)
{
	if (InPostProcessInputs.SceneTextures == nullptr)
	{
		return;
	}

	const FMobileSceneTextureUniformParameters& SceneTextures = *InPostProcessInputs.SceneTextures->GetContents();
	const FRDGSystemTextures& SystemTextures = FRDGSystemTextures::Get(InOutGraphBuilder);
	FRDGTextureRef SceneDepth = SceneTextures.SceneDepthTexture;
	if (SceneDepth == SystemTextures.DepthDummy)
	{
		SceneDepth = SceneTextures.SceneDepthAuxTexture != SystemTextures.Black
			? SceneTextures.SceneDepthAuxTexture
			: nullptr;
	}

	Render_RenderThread(InOutGraphBuilder, InView, SceneTextures.SceneColorTexture, SceneDepth);
}

void FDynamicMeshSelectionSceneViewExtension::Render_RenderThread(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	FRDGTextureRef InOutSceneColor,
	FRDGTextureRef InSceneDepth)
{
	if (DisplayState_RenderThread.CanRender_RenderThread() == false || InOutSceneColor == nullptr || InSceneDepth == nullptr)
	{
		return;
	}

	FDynamicMeshSelectionPixelSpace PixelSpace;
	PixelSpace.ViewRect = UE::FXRenderingUtils::GetRawViewRectUnsafe(InView);
	PixelSpace.UnscaledViewRect = InView.UnscaledViewRect;
	if (PixelSpace.IsValid() == false)
	{
		return;
	}

	const FMatrix LocalToWorld = DisplayState_RenderThread.LocalToWorld.ToMatrixWithScale();
	const FMatrix LocalToTranslatedWorld =
		LocalToWorld * FTranslationMatrix(InView.ViewMatrices.GetPreViewTranslation());
	const FMatrix TranslatedWorldToClipWithoutJitter =
		InView.ViewMatrices.GetTranslatedViewMatrix() * InView.ViewMatrices.GetViewToClipNoAA();

	FDynamicMeshSelectionTriangleVisibilityInputs VisibilityInputs;
	VisibilityInputs.LocalToWorld = LocalToWorld;
	VisibilityInputs.LocalToClip = FMatrix44f(LocalToTranslatedWorld * TranslatedWorldToClipWithoutJitter);
	VisibilityInputs.LocalViewOrigin =
		FVector3f(LocalToWorld.InverseTransformPosition(InView.ViewMatrices.GetViewOrigin()));
	VisibilityInputs.LocalViewDirection =
		FVector3f(LocalToWorld.InverseTransformVector(InView.GetViewDirection()).GetSafeNormal());
	VisibilityInputs.bPerspective = InView.IsPerspectiveProjection();
	VisibilityInputs.bShowBackFaces = DisplayState_RenderThread.bShowBackFaces;
	VisibilityInputs.PixelSpace = PixelSpace;

	const FDynamicMeshSelectableModeData::FRenderData& ModeRenderData = *DisplayState_RenderThread.ModeRenderData;

	const FDynamicMeshSelectableVisibilityPositions VisibilityPositions = ModeRenderData.DeriveVisibilityPositionsFunc(InOutGraphBuilder);
	if (VisibilityPositions.VertexPositionsPerTriangleCorner == nullptr)
	{
		return;
	}

	FDynamicMeshSelectionSurfaceDepth SurfaceDepth;
	FDynamicMeshSelectionVisibilityBuffer VisibilityBuffer = AddDynamicMeshSelectionTriangleVisibilityPass(
		InOutGraphBuilder, VisibilityInputs, VisibilityPositions.VertexPositionsPerTriangleCorner, SurfaceDepth);
	if (VisibilityBuffer.IsValid() == false)
	{
		return;
	}

	VisibilityBuffer.VertexPositionPerPoint = VisibilityPositions.VertexPositionPerPoint;
	VisibilityBuffer.VertexPositionPairPerLine = VisibilityPositions.VertexPositionPairPerLine;

	if (ModeRenderData.AddFrontFacingPassesFunc)
	{
		ModeRenderData.AddFrontFacingPassesFunc(InOutGraphBuilder, VisibilityBuffer);
	}

	if (DisplayState_RenderThread.VisibilityBufferCache.IsValid())
	{
		DisplayState_RenderThread.VisibilityBufferCache->Store_RenderThread(
			InOutGraphBuilder, InView.GetViewKey(), ModeRenderData, VisibilityBuffer);
	}

	const auto GetMaskForModeOrNull = [&ModeRenderData](const FDynamicMeshSelectableBitMaskGPUPtr& InMask)
	{
		return InMask.IsValid() && InMask->IsFor(ModeRenderData) ? InMask : FDynamicMeshSelectableBitMaskGPUPtr();
	};

	FDynamicMeshSelectableOverlayInputs OverlayInputs;
	OverlayInputs.SelectionMask = GetMaskForModeOrNull(DisplayState_RenderThread.SelectionMask);
	OverlayInputs.HoverMask = GetMaskForModeOrNull(DisplayState_RenderThread.HoverMask);
	OverlayInputs.SoftWeights = DisplayState_RenderThread.SoftWeights;
	OverlayInputs.LocalToWorld = DisplayState_RenderThread.LocalToWorld;
	OverlayInputs.Style = DisplayState_RenderThread.Style;
	OverlayInputs.VisibilityBuffer = VisibilityBuffer;
	OverlayInputs.SurfaceDepth = SurfaceDepth;
	OverlayInputs.SceneDepth = InSceneDepth;
	// Per view rather than pushed from the game thread, so each viewport follows its own view mode.
	// Picking is unaffected: it reads the visibility buffer cached above.
	OverlayInputs.bXRay = InView.Family != nullptr && InView.Family->EngineShowFlags.Wireframe;

	const FDynamicMeshSelectableBitMaskGPUPtr MarqueePreviewSelectableInRegionMask =
		GetMaskForModeOrNull(DisplayState_RenderThread.MarqueePreviewSelectableInRegionMask);
	const bool bShowMarqueePreview = OverlayInputs.SelectionMask.IsValid() && MarqueePreviewSelectableInRegionMask.IsValid();
	if (bShowMarqueePreview)
	{
		OverlayInputs.SelectionMask = AddDynamicMeshSelectableApplyMarqueePreviewPass(
			InOutGraphBuilder, InView, *OverlayInputs.SelectionMask, *MarqueePreviewSelectableInRegionMask,
			DisplayState_RenderThread.MarqueePreviewChangeType);
	}

	const FDynamicMeshSelectableOverlayLayers OverlayLayers =
		ModeRenderData.AddOverlayPassesFunc(InOutGraphBuilder, InView, OverlayInputs);
	if (OverlayLayers.IsEmpty())
	{
		return;
	}

	FDynamicMeshSelectableOverlayComposePS::FParameters* ComposeParameters =
		InOutGraphBuilder.AllocParameters<FDynamicMeshSelectableOverlayComposePS::FParameters>();
	ComposeParameters->View = InView.ViewUniformBuffer;
	const int32 OverlayLayerCount = OverlayLayers.Num();
	check(OverlayLayerCount <= ComposeParameters->OverlayLayers.Num());
	for (int32 OverlayLayerIndex = 0; OverlayLayerIndex < OverlayLayerCount; ++OverlayLayerIndex)
	{
		ComposeParameters->OverlayLayers[OverlayLayerIndex] = OverlayLayers[OverlayLayerIndex];
	}
	ComposeParameters->EyeAdaptationBuffer = InOutGraphBuilder.CreateSRV(RegisterEyeAdaptation(InOutGraphBuilder, InView));

	ComposeParameters->RenderTargets[0] = FRenderTargetBinding(InOutSceneColor, ERenderTargetLoadAction::ELoad);

	FDynamicMeshSelectableOverlayComposePS::FPermutationDomain ComposePermutationVector;
	ComposePermutationVector.Set<FDynamicMeshSelectableOverlayLayerCount>(OverlayLayerCount);
	TShaderMapRef<FDynamicMeshSelectableOverlayComposePS> ComposePixelShader(
		GetGlobalShaderMap(InView.GetShaderPlatform()), ComposePermutationVector);

	FPixelShaderUtils::AddFullscreenPass(
		InOutGraphBuilder,
		GetGlobalShaderMap(InView.GetShaderPlatform()),
		RDG_EVENT_NAME("DynamicMeshSelection.Compose"),
		ComposePixelShader,
		ComposeParameters,
		FIntRect(FIntPoint::ZeroValue, InOutSceneColor->Desc.Extent),
		TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha,
			BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI());
}

} // namespace UE::Geometry
