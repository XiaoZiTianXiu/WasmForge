// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshSelectableOverlayPass.h"

#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "Math/TranslationMatrix.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector4.h"
#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"
#include "PipelineStateCache.h"
#include "PixelFormat.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphEvent.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RHIStaticStates.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Geometry
{

namespace DynamicMeshSelectableOverlayPassLocals
{

static float PointSizeUnscaledPixels_RenderThread = 8.0f;
static float LineWidthUnscaledPixels_RenderThread = 1.5f;
static float OccludedBrightness_RenderThread = 0.5f;

static TAutoConsoleVariable<float> CVarLineWidthMultiplier(
	TEXT("modeling.Selection.Visualizer.LineWidthMultiplier"), 1.0f,
	TEXT("Scales selection overlay line widths, including wireframe. Nonpositive values hide lines."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarPointSizeMultiplier(
	TEXT("modeling.Selection.Visualizer.PointSizeMultiplier"), 1.0f,
	TEXT("Scales selection overlay point sizes. Nonpositive values hide points."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarOcclusionSlopeWeight(
	TEXT("modeling.Selection.Visualizer.OcclusionSlopeWeight"), 2.0f,
	TEXT("Scales the local scene-depth gradient used to tolerate subpixel target-depth sampling differences."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarXRayDepthNudgeScale(
	TEXT("modeling.Selection.Visualizer.XRayDepthNudgeScale"), 1.0f,
	TEXT("Scales how far points and selected lines are moved toward the camera when the x-ray overlay depth-sorts them, so they stay on top of the edges that meet them."),
	ECVF_RenderThreadSafe);

BEGIN_SHADER_PARAMETER_STRUCT(FPointOverlayPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectablePointOverlayVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectablePointOverlayPS::FParameters, PS)

	RDG_BUFFER_ACCESS(VertexPositionPerPoint, ERHIAccess::VertexOrIndexBuffer)

	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FLineOverlayPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableLineOverlayVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableLineOverlayPS::FParameters, PS)

	RDG_BUFFER_ACCESS(VertexPositionPairPerLine, ERHIAccess::VertexOrIndexBuffer)
	RDG_BUFFER_ACCESS(LineOverlayAttributes, ERHIAccess::VertexOrIndexBuffer)

	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FTriangleOverlayPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableTriangleOverlayVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableTriangleOverlayPS::FParameters, PS)

	RDG_BUFFER_ACCESS(VertexPositionsPerTriangleCorner, ERHIAccess::VertexOrIndexBuffer)

	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

[[nodiscard]] static FRDGBufferRef CreateEmptyHoverMask(FRDGBuilder& InOutGraphBuilder, int32 InNumWords)
{
	FRDGBufferRef Mask = InOutGraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FMath::Max(1, InNumWords)), TEXT("DynamicMeshSelection.EmptyHoverMask"));
	AddClearUAVPass(InOutGraphBuilder, InOutGraphBuilder.CreateUAV(Mask), 0u);
	return Mask;
}

static bool TryMakeCommonParameters(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableOverlayInputs& InOverlayInputs,
	bool bInUseSelection,
	FDynamicMeshSelectableOverlayCommonParameters& OutCommon)
{
	if (bInUseSelection && InOverlayInputs.SelectionMask.IsValid() == false)
	{
		return false;
	}

	check(InOverlayInputs.VisibilityBuffer.IsValid());
	check(InOverlayInputs.SurfaceDepth.IsValid());
	check(InOverlayInputs.SceneDepth != nullptr);

	const FDynamicMeshSelectionPixelSpace& PixelSpace = InOverlayInputs.VisibilityBuffer.PixelSpace;

	const FMatrix LocalToWorld = InOverlayInputs.LocalToWorld.ToMatrixWithScale();
	const FMatrix LocalToTranslatedWorld =
		LocalToWorld * FTranslationMatrix(InView.ViewMatrices.GetPreViewTranslation());
	OutCommon.LocalToClip = FMatrix44f(LocalToTranslatedWorld * InView.ViewMatrices.GetTranslatedWorldToClip());

	const FIntPoint ViewSize = PixelSpace.ViewRect.Size();
	const FVector2D ProjectionJitter = InView.ViewMatrices.GetTemporalAAJitter();

	OutCommon.ViewSize = FVector2f((float)ViewSize.X, (float)ViewSize.Y);
	OutCommon.ViewRectMin = PixelSpace.ViewRect.Min;
	OutCommon.SceneDepthJitterPixels = FVector2f(
		(float)(ProjectionJitter.X * ViewSize.X * 0.5),
		(float)(ProjectionJitter.Y * ViewSize.Y * -0.5));

	OutCommon.UnselectedColor = FVector4f(InOverlayInputs.Style.Unselected);
	OutCommon.SelectedColor = FVector4f(InOverlayInputs.Style.Selected);
	OutCommon.HoverOverSelectedColor = FVector4f(InOverlayInputs.Style.HoverOverSelected);
	OutCommon.HoverOverUnselectedColor = FVector4f(InOverlayInputs.Style.HoverOverUnselected);

	const bool bHalfPrecisionSceneDepth = InOverlayInputs.SceneDepth->Desc.Format == PF_R16F;
	OutCommon.SceneDeviceDepthMinimumTolerance = bHalfPrecisionSceneDepth ? 1.0e-3f : 2.0e-7f;
	OutCommon.SceneDeviceDepthRelativeTolerance = InView.IsPerspectiveProjection()
		? (bHalfPrecisionSceneDepth ? 1.0f / 1024.0f : 1.0e-5f)
		: 0.0f;
	OutCommon.OcclusionSlopeWeight = FMath::Max(0.0f, CVarOcclusionSlopeWeight.GetValueOnRenderThread());

	OutCommon.OccludedBrightness = OccludedBrightness_RenderThread;

	// One pixel in view units: at unit view distance for perspective, absolute for orthographic
	const FMatrix& Projection = InView.ViewMatrices.GetViewToClipNoAA();
	const double ProjectionScaleY = FMath::Max(FMath::Abs(Projection.M[1][1]), UE_SMALL_NUMBER);
	OutCommon.DepthNudgeViewUnitsPerPixel = (float)(2.0 / (FMath::Max(ViewSize.Y, 1) * ProjectionScaleY))
		* FMath::Max(0.0f, CVarXRayDepthNudgeScale.GetValueOnRenderThread());
	OutCommon.OrthoDeviceDepthPerViewUnit = (float)FMath::Abs(Projection.M[2][2]);
	OutCommon.bPerspectiveView = InView.IsPerspectiveProjection() ? 1u : 0u;

	if (bInUseSelection)
	{
		OutCommon.NumSelectableWords = (uint32)InOverlayInputs.SelectionMask->NumWords();
		OutCommon.SelectionMask = InOutGraphBuilder.CreateSRV(InOverlayInputs.SelectionMask->Register_RenderThread(InOutGraphBuilder));
		OutCommon.HoverMask = InOutGraphBuilder.CreateSRV(InOverlayInputs.HoverMask.IsValid()
			? InOverlayInputs.HoverMask->Register_RenderThread(InOutGraphBuilder)
			: CreateEmptyHoverMask(InOutGraphBuilder, InOverlayInputs.SelectionMask->NumWords()));
	}
	else
	{
		OutCommon.NumSelectableWords = 0u;
		OutCommon.SelectionMask = InOutGraphBuilder.CreateSRV(GSystemTextures.GetDefaultStructuredBuffer(InOutGraphBuilder, sizeof(uint32)));
		OutCommon.HoverMask = OutCommon.SelectionMask;
	}

	OutCommon.VisibilityTriangleIndex = InOverlayInputs.VisibilityBuffer.TriangleIndex;
	OutCommon.VisibilityDepth = InOverlayInputs.SurfaceDepth.Depth;
	OutCommon.VisibilityDepthGradient = InOverlayInputs.SurfaceDepth.DepthGradient;
	OutCommon.SceneDepth = InOverlayInputs.SceneDepth;

	return true;
}

static FDepthStencilBinding CreateOverlayDepthBinding(FRDGBuilder& InOutGraphBuilder, const FIntPoint& InOverlaySize)
{
	FRDGTextureRef OverlayDepth = InOutGraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(
			InOverlaySize, PF_DepthStencil, FClearValueBinding::DepthFar, TexCreate_DepthStencilTargetable),
		TEXT("DynamicMeshSelection.OverlayDepth"));
	return FDepthStencilBinding(
		OverlayDepth, ERenderTargetLoadAction::EClear, ERenderTargetLoadAction::ENoAction,
		FExclusiveDepthStencil::DepthWrite_StencilNop);
}

static FDepthStencilBinding MakeXRayDepthBinding(FRDGTextureRef InXRayDepth)
{
	return FDepthStencilBinding(
		InXRayDepth, ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ENoAction,
		FExclusiveDepthStencil::DepthWrite_StencilNop);
}

static void SetOverlayViewport(FRHICommandList& InOutRHICmdList, const FIntPoint& InOverlaySize)
{
	InOutRHICmdList.SetViewport(0.0f, 0.0f, 0.0f, (float)InOverlaySize.X, (float)InOverlaySize.Y, 1.0f);
}

}

using namespace DynamicMeshSelectableOverlayPassLocals;

void SetDynamicMeshSelectableDisplaySettings(float InPointSizeUnscaledPixels, float InLineWidthUnscaledPixels, float InOccludedBrightness)
{
	check(IsInGameThread());

	ENQUEUE_RENDER_COMMAND(SetDynamicMeshSelectableDisplaySettings)(
		[PointSizeUnscaledPixels = FMath::Max(0.0f, InPointSizeUnscaledPixels), LineWidthUnscaledPixels = FMath::Max(0.0f, InLineWidthUnscaledPixels),
			OccludedBrightness = FMath::Clamp(InOccludedBrightness, 0.0f, 1.0f)](FRHICommandListImmediate&)
		{
			PointSizeUnscaledPixels_RenderThread = PointSizeUnscaledPixels;
			LineWidthUnscaledPixels_RenderThread = LineWidthUnscaledPixels;
			OccludedBrightness_RenderThread = OccludedBrightness;
		});
}

float GetDynamicMeshSelectableMaxPointSizePixels(const FDynamicMeshSelectionPixelSpace& InPixelSpace)
{
	check(IsInRenderingThread());

	const float SizeMultiplier = FMath::Max(0.0f, CVarPointSizeMultiplier.GetValueOnRenderThread());
	return InPixelSpace.UnscaledToViewPixels(PointSizeUnscaledPixels_RenderThread * SizeMultiplier);
}

float GetDynamicMeshSelectableLineWidthPixels(const FDynamicMeshSelectionPixelSpace& InPixelSpace)
{
	check(IsInRenderingThread());

	const float SizeMultiplier = FMath::Max(0.0f, CVarLineWidthMultiplier.GetValueOnRenderThread());
	return InPixelSpace.UnscaledToViewPixels(LineWidthUnscaledPixels_RenderThread * SizeMultiplier);
}

FRDGTextureRef CreateDynamicMeshSelectableXRayDepth(
	FRDGBuilder& InOutGraphBuilder, const FDynamicMeshSelectableOverlayInputs& InOverlayInputs)
{
	FRDGTextureRef XRayDepth = InOutGraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(
			InOverlayInputs.VisibilityBuffer.PixelSpace.ViewRect.Size(), PF_DepthStencil, FClearValueBinding::DepthFar,
			TexCreate_DepthStencilTargetable),
		TEXT("DynamicMeshSelection.XRayDepth"));
	AddClearDepthStencilPass(InOutGraphBuilder, XRayDepth);
	return XRayDepth;
}

void AddDynamicMeshSelectablePointOverlayPass(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableOverlayInputs& InOverlayInputs,
	FRDGTextureRef InOutOverlayLayer,
	FRDGBufferRef InVertexPositionPerPoint,
	FRDGBufferRef InVisibleSelectableMask,
	FRDGBufferRef InDrawnSelectableMask,
	FRDGTextureRef InOutXRayDepth)
{
	check(IsInRenderingThread());
	check(InOutOverlayLayer != nullptr);
	check(InVertexPositionPerPoint != nullptr);
	check(InVisibleSelectableMask != nullptr);
	check(InOverlayInputs.bXRay == false || InDrawnSelectableMask != nullptr);
	check(InOverlayInputs.bXRay == (InOutXRayDepth != nullptr));

	const uint32 NumPoints = (uint32)(InVertexPositionPerPoint->GetSize()
		/ (sizeof(FVector3f) * FDynamicMeshSelectablePointOverlayVS::NumVerticesPerPoint));

	const float SizeMultiplier = FMath::Max(0.0f, CVarPointSizeMultiplier.GetValueOnRenderThread());
	if (SizeMultiplier <= 0.0f || PointSizeUnscaledPixels_RenderThread <= 0.0f)
	{
		return;
	}

	constexpr bool bUseSelection = true;
	FDynamicMeshSelectableOverlayCommonParameters Common;
	if (TryMakeCommonParameters(InOutGraphBuilder, InView, InOverlayInputs, bUseSelection, Common) == false)
	{
		return;
	}

	const FDynamicMeshSelectionPixelSpace& PixelSpace = InOverlayInputs.VisibilityBuffer.PixelSpace;
	const float MaxPointSizePixels = GetDynamicMeshSelectableMaxPointSizePixels(PixelSpace);

	FPointOverlayPassParameters* PassParameters = InOutGraphBuilder.AllocParameters<FPointOverlayPassParameters>();
	PassParameters->VS.Common = Common;
	PassParameters->VS.MaxPointSizePixels = MaxPointSizePixels;

	PassParameters->PS.Common = Common;
	PassParameters->PS.MaxPointSizePixels = MaxPointSizePixels;
	PassParameters->PS.UnselectedPointSizePixels = MaxPointSizePixels;
	PassParameters->PS.SelectedPointSizePixels = MaxPointSizePixels;
	PassParameters->PS.VisibleSelectableMask = InOutGraphBuilder.CreateSRV(InVisibleSelectableMask);
	// Outside x-ray the drawn points are exactly the visible ones
	PassParameters->PS.DrawnSelectableMask = InDrawnSelectableMask != nullptr
		? InOutGraphBuilder.CreateSRV(InDrawnSelectableMask)
		: PassParameters->PS.VisibleSelectableMask;

	PassParameters->VertexPositionPerPoint = InVertexPositionPerPoint;

	const FIntPoint OverlaySize = InOverlayInputs.VisibilityBuffer.PixelSpace.ViewRect.Size();
	PassParameters->RenderTargets[0] = FRenderTargetBinding(InOutOverlayLayer, ERenderTargetLoadAction::ELoad);
	PassParameters->RenderTargets.DepthStencil = InOutXRayDepth != nullptr
		? MakeXRayDepthBinding(InOutXRayDepth)
		: CreateOverlayDepthBinding(InOutGraphBuilder, OverlaySize);

	FDynamicMeshSelectablePointOverlayVS::FPermutationDomain VertexPermutationVector;
	VertexPermutationVector.Set<FDynamicMeshSelectableOverlayXRay>(InOverlayInputs.bXRay);
	FDynamicMeshSelectablePointOverlayPS::FPermutationDomain PixelPermutationVector;
	PixelPermutationVector.Set<FDynamicMeshSelectableOverlayXRay>(InOverlayInputs.bXRay);
	TShaderMapRef<FDynamicMeshSelectablePointOverlayVS> VertexShader(GetGlobalShaderMap(InView.GetShaderPlatform()), VertexPermutationVector);
	TShaderMapRef<FDynamicMeshSelectablePointOverlayPS> PixelShader(GetGlobalShaderMap(InView.GetShaderPlatform()), PixelPermutationVector);

	InOutGraphBuilder.AddPass(
		RDG_EVENT_NAME("DynamicMeshSelection.DrawOverlayPoints"),
		PassParameters,
		ERDGPassFlags::Raster,
		[PassParameters, VertexShader, PixelShader, OverlaySize, InVertexPositionPerPoint, NumPoints](FRHICommandList& InOutRHICmdList)
		{
			SetOverlayViewport(InOutRHICmdList, OverlaySize);

			FGraphicsPipelineStateInitializer PSOInit;
			InOutRHICmdList.ApplyCachedRenderTargets(PSOInit);
			PSOInit.BlendState = TStaticBlendState<>::GetRHI();
			constexpr bool bEnableDepthWrite = true;
			PSOInit.DepthStencilState = TStaticDepthStencilState<bEnableDepthWrite, CF_DepthNearOrEqual>::GetRHI();
			PSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			PSOInit.PrimitiveType = PT_TriangleStrip;
			PSOInit.BoundShaderState.VertexDeclarationRHI = GetDynamicMeshSelectablePointOverlayVertexDeclaration();
			PSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			PSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
			SetGraphicsPipelineState(InOutRHICmdList, PSOInit, 0);

			SetShaderParameters(InOutRHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
			SetShaderParameters(InOutRHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

			InOutRHICmdList.SetStreamSource(0, InVertexPositionPerPoint->GetRHI(), 0);
			InOutRHICmdList.DrawPrimitive(0, FDynamicMeshSelectablePointOverlayVS::NumTrianglesPerQuad, NumPoints);
		});
}

void AddDynamicMeshSelectableLineOverlayPass(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableOverlayInputs& InOverlayInputs,
	FRDGTextureRef InOutOverlayLayer,
	FRDGBufferRef InVertexPositionPairPerLine,
	FRDGBufferRef InVertexIDPairPerLine,
	bool bInSelectableIndexIsLineIndex,
	FRDGBufferRef InSelectablesPerLine,
	uint32 InNumSelectablesPerLine,
	EDynamicMeshSelectableLineSelectionRule InSelectionRule,
	FRDGTextureRef InOutXRayDepth)
{
	check(IsInRenderingThread());
	check(InOutOverlayLayer != nullptr);
	check(InVertexPositionPairPerLine != nullptr);
	check(InVertexIDPairPerLine != nullptr);
	check(InNumSelectablesPerLine <= FDynamicMeshSelectableDeriveLineOverlayAttributesCS::MaxSelectablesPerLine);
	check(bInSelectableIndexIsLineIndex == false || (InSelectablesPerLine == nullptr && InNumSelectablesPerLine == 0));
	check(InOverlayInputs.bXRay == (InOutXRayDepth != nullptr));

	const bool bUseSelectablesPerLine = InNumSelectablesPerLine > 0;
	const bool bUseSelection = bInSelectableIndexIsLineIndex || bUseSelectablesPerLine;
	check(bUseSelectablesPerLine == false || InSelectablesPerLine != nullptr);

	const uint32 NumLines = InVertexIDPairPerLine->Desc.NumElements / FDynamicMeshSelectableLineOverlayVS::NumVerticesPerLine;
	check(InVertexIDPairPerLine->Desc.NumElements == NumLines * FDynamicMeshSelectableLineOverlayVS::NumVerticesPerLine);
	check(InVertexPositionPairPerLine->GetSize()
		== NumLines * sizeof(FVector3f) * FDynamicMeshSelectableLineOverlayVS::NumVerticesPerLine);
	check(bUseSelectablesPerLine == false || InSelectablesPerLine->Desc.NumElements == NumLines * InNumSelectablesPerLine);

	const float SizeMultiplier = FMath::Max(0.0f, CVarLineWidthMultiplier.GetValueOnRenderThread());
	if (SizeMultiplier <= 0.0f || LineWidthUnscaledPixels_RenderThread <= 0.0f)
	{
		return;
	}

	FDynamicMeshSelectableOverlayCommonParameters Common;
	if (TryMakeCommonParameters(InOutGraphBuilder, InView, InOverlayInputs, bUseSelection, Common) == false)
	{
		return;
	}

	FRDGBufferRef LineOverlayAttributes = InOutGraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(
			sizeof(uint32), NumLines * FDynamicMeshSelectableDeriveLineOverlayAttributesCS::NumUintsPerLine),
		TEXT("DynamicMeshSelection.LineOverlayAttributes"));

	FDynamicMeshSelectableDeriveLineOverlayAttributesCS::FParameters* DeriveParameters =
		InOutGraphBuilder.AllocParameters<FDynamicMeshSelectableDeriveLineOverlayAttributesCS::FParameters>();
	DeriveParameters->NumLines = NumLines;
	DeriveParameters->NumSelectableWords = Common.NumSelectableWords;
	DeriveParameters->bSelectableIndexIsLineIndex = bInSelectableIndexIsLineIndex ? 1u : 0u;
	DeriveParameters->NumSelectablesPerLine = InNumSelectablesPerLine;
	DeriveParameters->bRequireAllSelectablesPerLine =
		InSelectionRule == EDynamicMeshSelectableLineSelectionRule::AllSelectables ? 1u : 0u;
	DeriveParameters->SelectionMask = Common.SelectionMask;
	DeriveParameters->HoverMask = Common.HoverMask;
	DeriveParameters->SelectablesPerLine = InOutGraphBuilder.CreateSRV(
		bUseSelectablesPerLine ? InSelectablesPerLine : GSystemTextures.GetDefaultBuffer(InOutGraphBuilder, sizeof(uint32)), PF_R32_UINT);
	DeriveParameters->VertexIDPairPerLine = InOutGraphBuilder.CreateSRV(InVertexIDPairPerLine, PF_R32_UINT);

	FRDGBufferRef FrontFacingLineMask = InOverlayInputs.VisibilityBuffer.FrontFacingLineMask;
	DeriveParameters->bUseFrontFacingLineMask = FrontFacingLineMask != nullptr ? 1u : 0u;
	DeriveParameters->FrontFacingLineMask = InOutGraphBuilder.CreateSRV(
		FrontFacingLineMask != nullptr ? FrontFacingLineMask : GSystemTextures.GetDefaultStructuredBuffer(InOutGraphBuilder, sizeof(uint32)));

	if (InOverlayInputs.SoftWeights.IsValid())
	{
		DeriveParameters->MaxVertexID = (uint32)InOverlayInputs.SoftWeights->GetMaxVertexID();
		DeriveParameters->SoftWeightPerVertexID = InOutGraphBuilder.CreateSRV(InOverlayInputs.SoftWeights->Register_RenderThread(InOutGraphBuilder));
	}
	else
	{
		DeriveParameters->MaxVertexID = 0u;
		DeriveParameters->SoftWeightPerVertexID =
			InOutGraphBuilder.CreateSRV(GSystemTextures.GetDefaultStructuredBuffer(InOutGraphBuilder, sizeof(float)));
	}

	DeriveParameters->OutLineOverlayAttributes = InOutGraphBuilder.CreateUAV(LineOverlayAttributes, PF_R32_UINT);

	TShaderMapRef<FDynamicMeshSelectableDeriveLineOverlayAttributesCS> DeriveShader(GetGlobalShaderMap(InView.GetShaderPlatform()));
	FComputeShaderUtils::AddPass(
		InOutGraphBuilder,
		RDG_EVENT_NAME("DynamicMeshSelection.DeriveLineOverlayAttributes"),
		DeriveShader,
		DeriveParameters,
		FComputeShaderUtils::GetGroupCount((int32)NumLines, (int32)FDynamicMeshSelectableDeriveLineOverlayAttributesCS::ThreadGroupSize));

	FLineOverlayPassParameters* PassParameters = InOutGraphBuilder.AllocParameters<FLineOverlayPassParameters>();
	PassParameters->VS.Common = Common;
	PassParameters->VS.LineWidthPixels = InOverlayInputs.VisibilityBuffer.PixelSpace.UnscaledToViewPixels(LineWidthUnscaledPixels_RenderThread * SizeMultiplier);
	PassParameters->VS.bDrawSelected = 0u;

	PassParameters->PS.Common = Common;
	PassParameters->PS.Occlusion = GetDynamicMeshSelectableOcclusionParameters(InOutGraphBuilder, InOverlayInputs.VisibilityBuffer);
	PassParameters->PS.LineWidthPixels = PassParameters->VS.LineWidthPixels;
	PassParameters->PS.SoftSelectedColor = FVector4f(InOverlayInputs.Style.SoftSelected);

	PassParameters->VertexPositionPairPerLine = InVertexPositionPairPerLine;
	PassParameters->LineOverlayAttributes = LineOverlayAttributes;

	const FIntPoint OverlaySize = InOverlayInputs.VisibilityBuffer.PixelSpace.ViewRect.Size();
	PassParameters->RenderTargets[0] = FRenderTargetBinding(InOutOverlayLayer, ERenderTargetLoadAction::ELoad);
	const bool bXRay = InOutXRayDepth != nullptr;
	if (bXRay)
	{
		PassParameters->RenderTargets.DepthStencil = MakeXRayDepthBinding(InOutXRayDepth);
	}

	FDynamicMeshSelectableLineOverlayPS::FPermutationDomain PixelPermutationVector;
	PixelPermutationVector.Set<FDynamicMeshSelectableOverlayXRay>(bXRay);
	TShaderMapRef<FDynamicMeshSelectableLineOverlayVS> VertexShader(GetGlobalShaderMap(InView.GetShaderPlatform()));
	TShaderMapRef<FDynamicMeshSelectableLineOverlayPS> PixelShader(GetGlobalShaderMap(InView.GetShaderPlatform()), PixelPermutationVector);

	InOutGraphBuilder.AddPass(
		RDG_EVENT_NAME("DynamicMeshSelection.DrawOverlayLines"),
		PassParameters,
		ERDGPassFlags::Raster,
		[PassParameters, VertexShader, PixelShader, OverlaySize, InVertexPositionPairPerLine, LineOverlayAttributes, NumLines, bUseSelection, bXRay](FRHICommandList& InOutRHICmdList)
		{
			SetOverlayViewport(InOutRHICmdList, OverlaySize);

			FGraphicsPipelineStateInitializer PSOInit;
			InOutRHICmdList.ApplyCachedRenderTargets(PSOInit);
			PSOInit.BlendState = TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha,
				BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();
			// Lines of one surface layer barely overlap, so draw order is enough; x-ray stacks layers and needs depth
			constexpr bool bEnableDepthWrite = false;
			constexpr bool bEnableXRayDepthWrite = true;
			PSOInit.DepthStencilState = bXRay
				? TStaticDepthStencilState<bEnableXRayDepthWrite, CF_DepthNearOrEqual>::GetRHI()
				: TStaticDepthStencilState<bEnableDepthWrite, CF_Always>::GetRHI();
			PSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			PSOInit.PrimitiveType = PT_TriangleStrip;
			PSOInit.BoundShaderState.VertexDeclarationRHI = GetDynamicMeshSelectableLineOverlayVertexDeclaration();
			PSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			PSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
			SetGraphicsPipelineState(InOutRHICmdList, PSOInit, 0);

			SetShaderParameters(InOutRHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
			SetShaderParameters(InOutRHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

			InOutRHICmdList.SetStreamSource(0, InVertexPositionPairPerLine->GetRHI(), 0);
			InOutRHICmdList.SetStreamSource(1, LineOverlayAttributes->GetRHI(), 0);
			InOutRHICmdList.DrawPrimitive(0, FDynamicMeshSelectableLineOverlayVS::NumTrianglesPerQuad, NumLines);

			if (bUseSelection)
			{
				FDynamicMeshSelectableLineOverlayVS::FParameters SelectedVertexParameters = PassParameters->VS;
				SelectedVertexParameters.bDrawSelected = 1u;
				SetShaderParameters(InOutRHICmdList, VertexShader, VertexShader.GetVertexShader(), SelectedVertexParameters);
				InOutRHICmdList.DrawPrimitive(0, FDynamicMeshSelectableLineOverlayVS::NumTrianglesPerQuad, NumLines);
			}
		});
}

void AddDynamicMeshSelectableTriangleOverlayPass(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableOverlayInputs& InOverlayInputs,
	FRDGTextureRef InOutOverlayLayer,
	FRDGBufferRef InVertexPositionsPerTriangleCorner,
	bool bInSelectableFaceIndexIsTriangleIndex,
	FRDGBufferRef InSelectableFacePerTriangle)
{
	check(IsInRenderingThread());
	check(InOutOverlayLayer != nullptr);
	check(InVertexPositionsPerTriangleCorner != nullptr);
	check(bInSelectableFaceIndexIsTriangleIndex == (InSelectableFacePerTriangle == nullptr));

	const uint32 NumTriangles = (uint32)(InVertexPositionsPerTriangleCorner->GetSize()
		/ (sizeof(FVector3f) * FDynamicMeshSelectableTriangleOverlayVS::NumVerticesPerTriangle));
	check(bInSelectableFaceIndexIsTriangleIndex || InSelectableFacePerTriangle->Desc.NumElements == NumTriangles);

	constexpr bool bUseSelection = true;
	FDynamicMeshSelectableOverlayCommonParameters Common;
	if (TryMakeCommonParameters(InOutGraphBuilder, InView, InOverlayInputs, bUseSelection, Common) == false)
	{
		return;
	}

	FTriangleOverlayPassParameters* PassParameters = InOutGraphBuilder.AllocParameters<FTriangleOverlayPassParameters>();
	PassParameters->VS.Common = Common;

	PassParameters->PS.Common = Common;
	PassParameters->PS.bSelectableFaceIndexIsTriangleIndex = bInSelectableFaceIndexIsTriangleIndex ? 1u : 0u;
	PassParameters->PS.FrontFaceSign = GetDynamicMeshSelectionFrontFaceSign(InOverlayInputs.LocalToWorld.ToMatrixWithScale());
	PassParameters->PS.bShowBackFaces = InOverlayInputs.VisibilityBuffer.bShowBackFaces ? 1u : 0u;
	PassParameters->PS.SelectableFacePerTriangle = InOutGraphBuilder.CreateSRV(
		bInSelectableFaceIndexIsTriangleIndex
			? GSystemTextures.GetDefaultBuffer(InOutGraphBuilder, sizeof(uint32))
			: InSelectableFacePerTriangle,
		PF_R32_UINT);

	PassParameters->VertexPositionsPerTriangleCorner = InVertexPositionsPerTriangleCorner;

	const FIntPoint OverlaySize = InOverlayInputs.VisibilityBuffer.PixelSpace.ViewRect.Size();
	PassParameters->RenderTargets[0] = FRenderTargetBinding(InOutOverlayLayer, ERenderTargetLoadAction::ELoad);
	PassParameters->RenderTargets.DepthStencil = CreateOverlayDepthBinding(InOutGraphBuilder, OverlaySize);

	TShaderMapRef<FDynamicMeshSelectableTriangleOverlayVS> VertexShader(GetGlobalShaderMap(InView.GetShaderPlatform()));
	FDynamicMeshSelectableTriangleOverlayPS::FPermutationDomain PixelPermutationVector;
	PixelPermutationVector.Set<FDynamicMeshSelectableOverlayXRay>(InOverlayInputs.bXRay);
	TShaderMapRef<FDynamicMeshSelectableTriangleOverlayPS> PixelShader(GetGlobalShaderMap(InView.GetShaderPlatform()), PixelPermutationVector);

	InOutGraphBuilder.AddPass(
		RDG_EVENT_NAME("DynamicMeshSelection.DrawOverlayTriangles"),
		PassParameters,
		ERDGPassFlags::Raster,
		[PassParameters, VertexShader, PixelShader, OverlaySize, InVertexPositionsPerTriangleCorner, NumTriangles](FRHICommandList& InOutRHICmdList)
		{
			SetOverlayViewport(InOutRHICmdList, OverlaySize);

			FGraphicsPipelineStateInitializer PSOInit;
			InOutRHICmdList.ApplyCachedRenderTargets(PSOInit);
			PSOInit.BlendState = TStaticBlendState<>::GetRHI();
			constexpr bool bEnableDepthWrite = true;
			PSOInit.DepthStencilState = TStaticDepthStencilState<bEnableDepthWrite, CF_DepthNearOrEqual>::GetRHI();
			PSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			PSOInit.PrimitiveType = PT_TriangleList;
			PSOInit.BoundShaderState.VertexDeclarationRHI = GetDynamicMeshSelectionTriangleVertexDeclaration();
			PSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			PSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
			SetGraphicsPipelineState(InOutRHICmdList, PSOInit, 0);

			SetShaderParameters(InOutRHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
			SetShaderParameters(InOutRHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

			InOutRHICmdList.SetStreamSource(0, InVertexPositionsPerTriangleCorner->GetRHI(), 0);
			InOutRHICmdList.DrawPrimitive(0, NumTriangles, 1);
		});
}

FDynamicMeshSelectableBitMaskGPURef AddDynamicMeshSelectableApplyMarqueePreviewPass(
	FRDGBuilder& InOutGraphBuilder,
	const FSceneView& InView,
	const FDynamicMeshSelectableBitMaskGPU& InSelectionMask,
	const FDynamicMeshSelectableBitMaskGPU& InSelectableInRegionMask,
	EGeometrySelectionChangeType InChangeType)
{
	check(InSelectionMask.GetModeSerial() == InSelectableInRegionMask.GetModeSerial());

	const int32 NumSelectableWords = InSelectionMask.NumWords();
	FDynamicMeshSelectableBitMaskGPURef DisplayedSelectionMask =
		MakeShared<FDynamicMeshSelectableBitMaskGPU, ESPMode::ThreadSafe>(NumSelectableWords, InSelectionMask.GetModeSerial());

	FDynamicMeshSelectableApplyMarqueePreviewCS::FParameters* PassParameters =
		InOutGraphBuilder.AllocParameters<FDynamicMeshSelectableApplyMarqueePreviewCS::FParameters>();
	PassParameters->NumSelectableWords = (uint32)NumSelectableWords;
	PassParameters->bKeepSelection = InChangeType != EGeometrySelectionChangeType::Replace ? 1u : 0u;
	PassParameters->bRemoveRegion = InChangeType == EGeometrySelectionChangeType::Remove ? 1u : 0u;
	PassParameters->SelectionMask = InOutGraphBuilder.CreateSRV(InSelectionMask.Register_RenderThread(InOutGraphBuilder));
	PassParameters->SelectableInRegionMask = InOutGraphBuilder.CreateSRV(InSelectableInRegionMask.Register_RenderThread(InOutGraphBuilder));
	PassParameters->OutDisplayedSelectionMask = InOutGraphBuilder.CreateUAV(DisplayedSelectionMask->AllocateForFill_RenderThread(InOutGraphBuilder));

	TShaderMapRef<FDynamicMeshSelectableApplyMarqueePreviewCS> ComputeShader(GetGlobalShaderMap(InView.GetShaderPlatform()));
	FComputeShaderUtils::AddPass(
		InOutGraphBuilder,
		RDG_EVENT_NAME("DynamicMeshSelection.ApplyMarqueePreview"),
		ComputeShader,
		PassParameters,
		FComputeShaderUtils::GetGroupCount(NumSelectableWords, (int32)FDynamicMeshSelectableApplyMarqueePreviewCS::ThreadGroupSize));

	return DisplayedSelectionMask;
}

}
