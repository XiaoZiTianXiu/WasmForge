// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSlateCanvasDrawer.h"
#include "BatchedElements.h"
#include "CommonRenderResources.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "DoodleLog.h"
#include "DoodleSlateCanvasDrawerFunctions.h"
#include "DoodleSlateEraseMask.h"
#include "DoodleViewFunctions.h"
#include "Geometry/DoodleGeo.h"
#include "Geometry/DoodleGeoScene.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "MeshPassProcessor.h"
#include "Misc/EnumerateRange.h"
#include "RHIStaticStates.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

bool bSlateCacheScene = true;
FAutoConsoleVariableRef CVarSlateCacheScene(TEXT("Doodle.Slate.CacheScene")
	, bSlateCacheScene
	, TEXT("Draws the canvas scene into a cache texture the size of the window, and only draws it again when the scene changes")
	, ECVF_RenderThreadSafe);

class FDoodleOutlinePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDoodleOutlinePS);
	SHADER_USE_PARAMETER_STRUCT(FDoodleOutlinePS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters,)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, MaskTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, MaskSampler)
		SHADER_PARAMETER(FLinearColor, OutlineColor)
		SHADER_PARAMETER(int32, OutlineThickness)
		SHADER_PARAMETER(FVector2f, TexelSize)
		SHADER_PARAMETER(float, DisplayGamma)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5)
			&& !IsConsolePlatform(Parameters.Platform)
			&& !IsMobilePlatform(Parameters.Platform);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDoodleOutlinePS, "/Plugin/Doodle/Private/DoodleOutline.usf", "MainPS", SF_Pixel);

} // Anonymous namespace
} // Private

void FSlateCanvasDrawer::SetSelectedPrimitives_RenderThread(TArray<int32> InSelectedPrimitives)
{
	SelectedPrimitives = MoveTemp(InSelectedPrimitives);
}

void FSlateCanvasDrawer::ReleaseSceneCache_RenderThread()
{
	SceneCache.SafeRelease();
}

void FSlateCanvasDrawer::SetEraseMask_RenderThread(TSharedPtr<FSlateEraseMask> InEraseMask)
{
	EraseMask = MoveTemp(InEraseMask);
}

void FSlateCanvasDrawer::Draw_RenderThread(FRDGBuilder& InGraphBuilder, const FDrawPassInputs& InInputs)
{
	if (!InInputs.OutputTexture || DrawParams.ClippingRect.Area() <= 0 || GeometryScene->VertexCount <= 0)
	{
		SceneCache.SafeRelease();
		return;
	}

	RDG_EVENT_SCOPE_STAT(InGraphBuilder, DoodleCanvas, "DoodleCanvas");

	const uint16 MSAASampleCount = GetMSAASampleCount();
	const bool bDebugWireframe = IsDebugWireframeEnabled();
	const bool bUseMSAA = MSAASampleCount > 1 && !bDebugWireframe && RHISupportsMSAA(GMaxRHIShaderPlatform);

	// A soft erase mask fades each primitive on its own, as erasing does, so primitives on top of each other show through. So the scene is drawn again with the mask, instead of taken from the cache.
	const bool bSoftEraseMask = EraseMask.IsValid() && EraseMask->IsSoft_RenderThread();

	// Wireframe lines don't write alpha, so they can't be composited from the cache
	const bool bUseSceneCache = Private::bSlateCacheScene && DrawParams.bCacheScene && !bDebugWireframe && !bSoftEraseMask;

	FRDGTexture* SceneTexture = InInputs.OutputTexture;
	bool bDrawScene = true;
	if (bUseSceneCache)
	{
		SceneTexture = GetSceneCache_RenderThread(InGraphBuilder, InInputs, bUseMSAA ? MSAASampleCount : 1, bDrawScene);
	}
	else
	{
		SceneCache.SafeRelease();

		// Opacity fades the drawn scene as a whole. Without MSAA the scene draws into a texture of its own first
		if (!bUseMSAA && !bDebugWireframe)
		{
			SceneTexture = CreateSceneColor(InGraphBuilder, InInputs.OutputTexture, 1);
		}
	}

	FRDGTexture* SceneColorTexture = SceneTexture;
	if (bDrawScene && bUseMSAA)
	{
		SceneColorTexture = CreateSceneColor(InGraphBuilder, SceneTexture, MSAASampleCount);
	}

	FRDGTexture* const EraseMaskTexture = EraseMask.IsValid()
		? EraseMask->GetTexture_RenderThread(InGraphBuilder, InInputs.OutputTexture->Desc.Extent)
		: nullptr;

	// A hard erase mask is applied when compositing into the output, and a soft one when drawing the scene
	FRDGTexture* const CompositeEraseMask = bSoftEraseMask ? nullptr : EraseMaskTexture;

	if (bDrawScene)
	{
		TGuardValue<bool> GeometrySceneGuard(bGeometrySceneGuard, true);
		const FGeometryScene& GeometrySceneRef = GeometryScene.Get();

		if (bDebugWireframe)
		{
			FMeshPassProcessorRenderState RenderState;
			RenderState.SetDepthStencilState(TStaticDepthStencilState</*DepthWrite*/false, CF_Always>::GetRHI());

			FBatchedElements* const BatchedElements = InGraphBuilder.AllocObject<FBatchedElements>();
			AddPrimitivesWireframe_RenderThread(BatchedElements, GeometrySceneRef, PrimitiveTransforms, DrawParams);

			AddBatchedElementsPass_RenderThread(InGraphBuilder
				, RDG_EVENT_NAME("DoodleSceneWireframe")
				, BatchedElements
				, SceneColorTexture
				, RenderState
				, CreateProxySceneView(InGraphBuilder, DrawParams)
				, DrawParams
				, InInputs.DisplayGamma);
		}
		else
		{
			FGeometryRenderState RenderState;
			RenderState.BlendState = GetSceneBlendState();
			RenderState.DepthStencilState = GetPrimitiveDepthStencilState();
			RenderState.DepthPrimitiveCount = GeometrySceneRef.PrimitiveCount;

			FGeometryDraw Draw;
			Draw.ChunkBuffers = GetGeometrySceneBuffers_RenderThread(InGraphBuilder.RHICmdList);
			Draw.PrimitiveTransforms = GetPrimitiveTransformsBuffer_RenderThread(InGraphBuilder.RHICmdList);
			Draw.EraseBuffers = GetGeometryEraseBuffers_RenderThread(InGraphBuilder.RHICmdList);
			Draw.EraseMask = bSoftEraseMask ? EraseMaskTexture : nullptr;
			Draw.Ranges = MakeSceneIndexRanges(InGraphBuilder, GeometrySceneRef);

			AddGeometryPass_RenderThread(InGraphBuilder
				, RDG_EVENT_NAME("DoodleScene")
				, Draw
				, SceneColorTexture
				, CreatePrimitiveDepth(InGraphBuilder, SceneColorTexture, bUseMSAA ? MSAASampleCount : 1)
				, RenderState
				, DrawParams
				, InInputs.DisplayGamma);
		}
	}

	const bool bSceneHasOwnTexture = SceneTexture != InInputs.OutputTexture;
	if (bDrawScene && bUseMSAA)
	{
		const float Opacity = bSceneHasOwnTexture ? 1.f : DrawParams.GlobalOpacity;

		// The erase mask is only applied when compositing into the output, not to the cache
		FRDGTexture* const EraseMaskMSAA = bSceneHasOwnTexture ? nullptr : CompositeEraseMask;

		AddMSAACompositePass_RenderThread(InGraphBuilder, SceneColorTexture, SceneTexture, DrawParams, Opacity, EraseMaskMSAA);
	}

	if (bSceneHasOwnTexture)
	{
		AddCompositePass_RenderThread(InGraphBuilder, SceneTexture, InInputs.OutputTexture, DrawParams, DrawParams.GlobalOpacity, CompositeEraseMask);
	}

	AddSelectionOutlinePass_RenderThread(InGraphBuilder, InInputs.OutputTexture, EraseMaskTexture, bUseMSAA ? MSAASampleCount : 1, InInputs.DisplayGamma);
}

FRDGTexture* FSlateCanvasDrawer::GetSceneCache_RenderThread(FRDGBuilder& InGraphBuilder, const FDrawPassInputs& InInputs, uint16 InSampleCount, bool& bOutDrawScene)
{
	const FIntPoint Extent = InInputs.OutputTexture->Desc.Extent;

	const bool bResized = !SceneCache.IsValid() || SceneCache->GetDesc().Extent != Extent;
	if (bResized)
	{
		const FRDGTextureDesc CacheDesc = FRDGTextureDesc::Create2D(Extent
			, PF_FloatRGBA
			, FClearValueBinding::Transparent
			, TexCreate_RenderTargetable | TexCreate_ShaderResource);

		SceneCache = AllocatePooledTexture(CacheDesc, TEXT("DoodleSceneCache"));
	}

	FRDGTexture* const SceneCacheTexture = InGraphBuilder.RegisterExternalTexture(SceneCache);

	const FSceneCacheKey CacheKey
		{
			.DrawChangeId = DrawChangeId,
			.SampleCount = InSampleCount,
			.DisplayGamma = InInputs.DisplayGamma
		};

	bOutDrawScene = bResized || CacheKey != SceneCacheKey;
	if (bOutDrawScene)
	{
		AddClearRenderTargetPass(InGraphBuilder, SceneCacheTexture, FLinearColor::Transparent);
		SceneCacheKey = CacheKey;
	}

	return SceneCacheTexture;
}

void FSlateCanvasDrawer::AddSelectionOutlinePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InOutputTexture, FRDGTexture* InEraseMask, uint16 InMSAASampleCount, float InDisplayGamma)
{
	if (SelectedPrimitives.IsEmpty() || !DrawParams.bDrawSelectionOutline)
	{
		return;
	}

	const FIntPoint Extent = InOutputTexture->Desc.Extent;

	const FRDGTextureDesc MaskDesc = FRDGTextureDesc::Create2D(Extent
		, PF_R8
		, FClearValueBinding::Black
		, TexCreate_RenderTargetable | TexCreate_ShaderResource
		, /*NumMips*/1
		, InMSAASampleCount);

	FRDGTexture* const SelectionMaskMSAA = InGraphBuilder.CreateTexture(MaskDesc, InMSAASampleCount > 1 ? TEXT("DoodleSelectionMaskMS") : TEXT("DoodleSelectionMask"));
	AddClearRenderTargetPass(InGraphBuilder, SelectionMaskMSAA);

	{
		TGuardValue<bool> GeometrySceneGuard(bGeometrySceneGuard, true);
		const FGeometryScene& GeometrySceneRef = GeometryScene.Get();

		// Nothing tests this, but Metal hangs drawing into a multisampled target with none bound. See UE-217933
		FRDGTexture* const CoverageStencil = CreateMSAACoverageStencil(InGraphBuilder, SelectionMaskMSAA, InMSAASampleCount);

		FGeometryRenderState RenderState;
		RenderState.BlendState = TStaticBlendState<>::GetRHI();
		RenderState.DepthStencilState = TStaticDepthStencilState</*DepthWrite*/false, CF_Always>::GetRHI();

		FGeometryDraw Draw;
		Draw.ChunkBuffers = GetGeometrySceneBuffers_RenderThread(InGraphBuilder.RHICmdList);
		Draw.PrimitiveTransforms = GetPrimitiveTransformsBuffer_RenderThread(InGraphBuilder.RHICmdList);
		Draw.EraseBuffers = GetGeometryEraseBuffers_RenderThread(InGraphBuilder.RHICmdList);
		Draw.EraseMask = InEraseMask;
		Draw.Ranges = MakePrimitiveIndexRanges(InGraphBuilder, GeometrySceneRef, SelectedPrimitives);
		Draw.bSolidColor = true;

		// The outline follows what is erased fully, not the soft fade
		Draw.bSoftErase = false;

		constexpr float DisplayGamma = 1.f;

		AddGeometryPass_RenderThread(InGraphBuilder
			, RDG_EVENT_NAME("DoodleSelectionMask")
			, Draw
			, SelectionMaskMSAA
			, CoverageStencil
			, RenderState
			, DrawParams
			, DisplayGamma);
	}

	FRDGTexture* const SelectionMask = InMSAASampleCount > 1
		? AddMSAAMaskResolvePass_RenderThread(InGraphBuilder, SelectionMaskMSAA, DrawParams)
		: SelectionMaskMSAA;

	FGlobalShaderMap* const GlobalShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

	const TShaderMapRef<FScreenPassVS> VertexShader(GlobalShaderMap);
	const TShaderMapRef<Private::FDoodleOutlinePS> PixelShader(GlobalShaderMap);

	Private::FDoodleOutlinePS::FParameters* const Parameters = InGraphBuilder.AllocParameters<Private::FDoodleOutlinePS::FParameters>();
	Parameters->MaskTexture      = SelectionMask;
	Parameters->MaskSampler      = TStaticSamplerState<SF_Bilinear>::GetRHI();
	Parameters->TexelSize        = FVector2f::UnitVector / FVector2f(Extent);
	Parameters->OutlineColor     = DrawParams.SelectionOutlineColor;
	Parameters->OutlineThickness = DrawParams.SelectionOutlineThickness;
	Parameters->DisplayGamma     = InDisplayGamma;
	Parameters->RenderTargets[0] = FRenderTargetBinding(InOutputTexture, ERenderTargetLoadAction::ELoad);

	FRHIBlendState* const PremultipliedAlpha = TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();

	const FScreenPassTextureViewport MaskViewport(Extent, DrawParams.ClippingRect);
	const FScreenPassTextureViewport OutputViewport(Extent, DrawParams.ClippingRect);

	AddDrawScreenPass(InGraphBuilder
		, RDG_EVENT_NAME("DoodleSelectionOutline")
		, FScreenPassViewInfo()
		, OutputViewport
		, MaskViewport
		, VertexShader
		, PixelShader
		, PremultipliedAlpha
		, Parameters);
}

} // UE::Doodle
