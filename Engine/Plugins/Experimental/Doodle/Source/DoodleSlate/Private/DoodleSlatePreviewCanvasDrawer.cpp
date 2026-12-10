// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSlatePreviewCanvasDrawer.h"
#include "BatchedElements.h"
#include "DoodleSlateCanvasDrawerFunctions.h"
#include "Geometry/DoodleGeoScene.h"
#include "MeshPassProcessor.h"
#include "RHIStaticStates.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"

namespace UE::Doodle
{

void FSlatePreviewCanvasDrawer::Draw_RenderThread(FRDGBuilder& InGraphBuilder, const FDrawPassInputs& InInputs)
{
	if (!InInputs.OutputTexture || DrawParams.ClippingRect.Area() <= 0 || GeometryScene->VertexCount <= 0)
	{
		return;
	}

	RDG_EVENT_SCOPE_STAT(InGraphBuilder, DoodleCanvas, "DoodlePreviewCanvas");

	const uint16 MSAASampleCount = GetMSAASampleCount();
	const bool bDebugWireframe   = IsDebugWireframeEnabled();

	const bool bUseMSAA = MSAASampleCount > 1 && !bDebugWireframe && RHISupportsMSAA(GMaxRHIShaderPlatform);

	FRDGTexture* SceneColorTexture = InInputs.OutputTexture;
	if (bUseMSAA)
	{
		SceneColorTexture = CreateSceneColor(InGraphBuilder, InInputs.OutputTexture, MSAASampleCount);
	}

	if (bDebugWireframe)
	{
		AddWireframePass_RenderThread(InGraphBuilder, SceneColorTexture, InInputs.DisplayGamma);
	}
	else
	{
		AddPrimitivesPass_RenderThread(InGraphBuilder, SceneColorTexture, bUseMSAA ? MSAASampleCount : 1, InInputs.DisplayGamma);
	}

	if (bUseMSAA)
	{
		// The preview always draws opaque
		constexpr float Opacity = 1.f;
		AddMSAACompositePass_RenderThread(InGraphBuilder, SceneColorTexture, InInputs.OutputTexture, DrawParams, Opacity);
	}
}

void FSlatePreviewCanvasDrawer::AddWireframePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InSceneColorTexture, float InDisplayGamma)
{
	TGuardValue<bool> GeometrySceneGuard(bGeometrySceneGuard, true);
	const FGeometryScene& GeometrySceneRef = GeometryScene.Get();

	FBatchedElements* const BatchedElements = InGraphBuilder.AllocObject<FBatchedElements>();
	AddPrimitivesWireframe_RenderThread(BatchedElements, GeometrySceneRef, PrimitiveTransforms, DrawParams);

	FMeshPassProcessorRenderState RenderState;
	RenderState.SetDepthStencilState(TStaticDepthStencilState</*DepthWrite*/false, CF_Always>::GetRHI());

	AddBatchedElementsPass_RenderThread(InGraphBuilder
		, RDG_EVENT_NAME("DoodlePreviewWireframe")
		, BatchedElements
		, InSceneColorTexture
		, RenderState
		, CreateProxySceneView(InGraphBuilder, DrawParams)
		, DrawParams
		, InDisplayGamma);
}

void FSlatePreviewCanvasDrawer::AddPrimitivesPass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InSceneColorTexture, uint16 InMSAASampleCount, float InDisplayGamma)
{
	TGuardValue<bool> GeometrySceneGuard(bGeometrySceneGuard, true);
	const FGeometryScene& GeometrySceneRef = GeometryScene.Get();

	const int32 PrimitiveCount = GeometrySceneRef.PrimitiveCount;
	if (PrimitiveCount <= 0)
	{
		return;
	}

	FGeometryRenderState RenderState;
	RenderState.BlendState = GetSceneBlendState();
	RenderState.DepthStencilState = GetPrimitiveDepthStencilState();
	RenderState.DepthPrimitiveCount = PrimitiveCount;

	FGeometryDraw Draw;
	Draw.ChunkBuffers = GetGeometrySceneBuffers_RenderThread(InGraphBuilder.RHICmdList);
	Draw.PrimitiveTransforms = GetPrimitiveTransformsBuffer_RenderThread(InGraphBuilder.RHICmdList);
	Draw.Ranges = MakeSceneIndexRanges(InGraphBuilder, GeometrySceneRef);

	AddGeometryPass_RenderThread(InGraphBuilder
		, RDG_EVENT_NAME("DoodlePreview")
		, Draw
		, InSceneColorTexture
		, CreatePrimitiveDepth(InGraphBuilder, InSceneColorTexture, InMSAASampleCount)
		, RenderState
		, DrawParams
		, InDisplayGamma);
}

} // UE::Doodle
