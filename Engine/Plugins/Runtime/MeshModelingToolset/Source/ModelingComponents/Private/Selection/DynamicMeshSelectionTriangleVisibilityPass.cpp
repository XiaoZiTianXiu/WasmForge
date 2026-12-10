// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshSelectionTriangleVisibilityPass.h"

#include "GlobalShader.h"
#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"
#include "PipelineStateCache.h"
#include "PixelFormat.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"

namespace UE::Geometry
{

namespace DynamicMeshSelectionTriangleVisibilityPassLocals
{

static constexpr uint32 NoTriangle = 0x7FFFFFFFu;
static constexpr float RelativeCoplanarTolerance = 1.0e-4f;
static constexpr float ProjectedTriangleTolerancePixels = 0.5f;

BEGIN_SHADER_PARAMETER_STRUCT(FTriangleVisibilityPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectionTriangleVisibilityVS::FParameters, VertexShader)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectionTriangleVisibilityPS::FParameters, PixelShader)

	RDG_BUFFER_ACCESS(VertexPositionsPerTriangleCorner, ERHIAccess::VertexOrIndexBuffer)

	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

}

using namespace DynamicMeshSelectionTriangleVisibilityPassLocals;

float GetDynamicMeshSelectionFrontFaceSign(const FMatrix& InLocalToWorld)
{
	return InLocalToWorld.RotDeterminant() < 0.0 ? -1.0f : 1.0f;
}

FDynamicMeshSelectionVisibilityBuffer AddDynamicMeshSelectionTriangleVisibilityPass(
	FRDGBuilder& InOutGraphBuilder, const FDynamicMeshSelectionTriangleVisibilityInputs& InVisibilityInputs, FRDGBufferRef InVertexPositionsPerTriangleCorner,
	FDynamicMeshSelectionSurfaceDepth& OutSurfaceDepth)
{
	FDynamicMeshSelectionVisibilityBuffer Result;
	if (InVisibilityInputs.PixelSpace.IsValid() == false)
	{
		return Result;
	}

	if (InVertexPositionsPerTriangleCorner == nullptr)
	{
		return Result;
	}

	check(InVertexPositionsPerTriangleCorner->GetSize() % (3u * sizeof(FVector3f)) == 0);

	Result.VertexPositionsPerTriangleCorner = InVertexPositionsPerTriangleCorner;
	Result.LocalToWorld = InVisibilityInputs.LocalToWorld;
	Result.LocalToClip = InVisibilityInputs.LocalToClip;
	Result.LocalViewOrigin = InVisibilityInputs.LocalViewOrigin;
	Result.LocalViewDirection = InVisibilityInputs.LocalViewDirection;
	Result.bPerspective = InVisibilityInputs.bPerspective;
	Result.bShowBackFaces = InVisibilityInputs.bShowBackFaces;
	Result.PixelSpace = InVisibilityInputs.PixelSpace;

	const FIntPoint TargetSize = InVisibilityInputs.PixelSpace.ViewRect.Size();
	Result.TriangleIndex = InOutGraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(
			TargetSize, PF_R32_UINT, FClearValueBinding::Black,
			TexCreate_RenderTargetable | TexCreate_ShaderResource | TexCreate_UAV),
		TEXT("DynamicMeshSelection.TriangleIndex"));

	OutSurfaceDepth.Depth = InOutGraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(
			TargetSize, PF_DepthStencil, FClearValueBinding::DepthFar,
			TexCreate_DepthStencilTargetable | TexCreate_ShaderResource),
		TEXT("DynamicMeshSelection.SurfaceDepth"));

	OutSurfaceDepth.DepthGradient = InOutGraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(
			TargetSize, PF_G32R32F, FClearValueBinding::Black,
			TexCreate_RenderTargetable | TexCreate_ShaderResource),
		TEXT("DynamicMeshSelection.SurfaceDepthGradient"));

	AddClearUAVPass(InOutGraphBuilder, InOutGraphBuilder.CreateUAV(Result.TriangleIndex), NoTriangle);

	FTriangleVisibilityPassParameters* Parameters = InOutGraphBuilder.AllocParameters<FTriangleVisibilityPassParameters>();
	Parameters->VertexShader.LocalToClip = InVisibilityInputs.LocalToClip;
	Parameters->PixelShader.FrontFaceSign = GetDynamicMeshSelectionFrontFaceSign(InVisibilityInputs.LocalToWorld);
	Parameters->PixelShader.bShowBackFaces = InVisibilityInputs.bShowBackFaces ? 1u : 0u;
	Parameters->VertexPositionsPerTriangleCorner = InVertexPositionsPerTriangleCorner;

	Parameters->RenderTargets[0] = FRenderTargetBinding(Result.TriangleIndex, ERenderTargetLoadAction::ELoad);
	Parameters->RenderTargets[1] = FRenderTargetBinding(OutSurfaceDepth.DepthGradient, ERenderTargetLoadAction::EClear);
	Parameters->RenderTargets.DepthStencil = FDepthStencilBinding(
		OutSurfaceDepth.Depth, ERenderTargetLoadAction::EClear, ERenderTargetLoadAction::ENoAction,
		FExclusiveDepthStencil::DepthWrite_StencilNop);

	TShaderMapRef<FDynamicMeshSelectionTriangleVisibilityVS> VertexShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	TShaderMapRef<FDynamicMeshSelectionTriangleVisibilityPS> PixelShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));

	const uint32 NumTriangles = (uint32)(InVertexPositionsPerTriangleCorner->GetSize() / (3u * sizeof(FVector3f)));

	InOutGraphBuilder.AddPass(
		RDG_EVENT_NAME("DynamicMeshSelection.TriangleVisibility"),
		Parameters,
		ERDGPassFlags::Raster,
		[Parameters, VertexShader, PixelShader, InVertexPositionsPerTriangleCorner, NumTriangles, TargetSize](FRHICommandList& InOutCommandList)
		{
			InOutCommandList.SetViewport(0.0f, 0.0f, 0.0f, (float)TargetSize.X, (float)TargetSize.Y, 1.0f);

			FGraphicsPipelineStateInitializer PipelineState;
			InOutCommandList.ApplyCachedRenderTargets(PipelineState);

			PipelineState.PrimitiveType = PT_TriangleList;
			PipelineState.BlendState = TStaticBlendState<>::GetRHI();
			PipelineState.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			constexpr bool bEnableDepthWrite = true;
			PipelineState.DepthStencilState = TStaticDepthStencilState<bEnableDepthWrite, CF_DepthNearOrEqual>::GetRHI();

			PipelineState.BoundShaderState.VertexDeclarationRHI = GetDynamicMeshSelectionTriangleVertexDeclaration();
			PipelineState.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			PipelineState.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();

			SetGraphicsPipelineState(InOutCommandList, PipelineState, 0);

			SetShaderParameters(InOutCommandList, VertexShader, VertexShader.GetVertexShader(), Parameters->VertexShader);
			SetShaderParameters(InOutCommandList, PixelShader, PixelShader.GetPixelShader(), Parameters->PixelShader);

			InOutCommandList.SetStreamSource(0, InVertexPositionsPerTriangleCorner->GetRHI(), 0);
			InOutCommandList.DrawPrimitive(0, NumTriangles, 1);
		});

	return Result;
}

FDynamicMeshSelectableOcclusionParameters GetDynamicMeshSelectableOcclusionParameters(
	FRDGBuilder& InOutGraphBuilder, const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer)
{
	check(InVisibilityBuffer.IsValid());

	const FIntPoint TargetSize = InVisibilityBuffer.PixelSpace.ViewRect.Size();

	FDynamicMeshSelectableOcclusionParameters Parameters;
	Parameters.LocalToClip = InVisibilityBuffer.LocalToClip;
	Parameters.ViewSize = FVector2f((float)TargetSize.X, (float)TargetSize.Y);
	Parameters.bPerspective = InVisibilityBuffer.bPerspective ? 1u : 0u;
	Parameters.LocalViewOrigin = InVisibilityBuffer.LocalViewOrigin;
	Parameters.LocalViewDirection = InVisibilityBuffer.LocalViewDirection;
	Parameters.RelativeCoplanarTolerance = RelativeCoplanarTolerance;
	Parameters.ProjectedTriangleTolerancePixels = ProjectedTriangleTolerancePixels;
	Parameters.VertexPositionsPerTriangleCorner = InOutGraphBuilder.CreateSRV(InVisibilityBuffer.VertexPositionsPerTriangleCorner, PF_R32_FLOAT);
	return Parameters;
}

FRDGBufferRef AddDynamicMeshSelectableFrontFacingPass(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer,
	FRDGBufferRef InElementPerTriangleSlot,
	uint32 InNumSlotsPerTriangle,
	uint32 InNumElements,
	const TCHAR* InName)
{
	check(IsInRenderingThread());
	check(InVisibilityBuffer.IsValid());
	check(InNumSlotsPerTriangle > 0);

	const uint32 NumTriangles = (uint32)(InVisibilityBuffer.VertexPositionsPerTriangleCorner->GetSize() / (3u * sizeof(FVector3f)));
	const bool bElementIndexIsTriangleIndex = InElementPerTriangleSlot == nullptr;
	check(bElementIndexIsTriangleIndex || InElementPerTriangleSlot->Desc.NumElements == NumTriangles * InNumSlotsPerTriangle);

	FRDGBufferRef FrontFacingMask = InOutGraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FMath::Max(1u, FMath::DivideAndRoundUp(InNumElements, 32u))), InName);
	AddClearUAVPass(InOutGraphBuilder, InOutGraphBuilder.CreateUAV(FrontFacingMask), 0u);

	if (NumTriangles == 0 || InNumElements == 0)
	{
		return FrontFacingMask;
	}

	FDynamicMeshSelectableFrontFacingCS::FParameters* Parameters =
		InOutGraphBuilder.AllocParameters<FDynamicMeshSelectableFrontFacingCS::FParameters>();
	Parameters->Occlusion = GetDynamicMeshSelectableOcclusionParameters(InOutGraphBuilder, InVisibilityBuffer);
	Parameters->NumTriangles = NumTriangles;
	Parameters->NumSlotsPerTriangle = InNumSlotsPerTriangle;
	Parameters->bElementIndexIsTriangleIndex = bElementIndexIsTriangleIndex ? 1u : 0u;
	Parameters->NumElements = InNumElements;
	Parameters->ElementPerTriangleSlot = InOutGraphBuilder.CreateSRV(
		bElementIndexIsTriangleIndex ? GSystemTextures.GetDefaultBuffer(InOutGraphBuilder, sizeof(uint32)) : InElementPerTriangleSlot,
		PF_R32_UINT);
	Parameters->OutFrontFacingMask = InOutGraphBuilder.CreateUAV(FrontFacingMask);

	TShaderMapRef<FDynamicMeshSelectableFrontFacingCS> ComputeShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	FComputeShaderUtils::AddPass(
		InOutGraphBuilder,
		RDG_EVENT_NAME("DynamicMeshSelection.FrontFacing"),
		ComputeShader,
		Parameters,
		FComputeShaderUtils::GetGroupCount((int32)NumTriangles, (int32)FDynamicMeshSelectableFrontFacingCS::ThreadGroupSize));

	return FrontFacingMask;
}

}
