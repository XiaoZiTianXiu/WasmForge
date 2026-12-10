// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "PipelineStateCache.h"
#include "RHI.h"

namespace MeshModelingToolsetShadersLocals
{
	static bool ShouldCompileSelectableShader(const FGlobalShaderPermutationParameters& InParameters)
	{
		return IsFeatureLevelSupported(InParameters.Platform, ERHIFeatureLevel::ES3_1);
	}
}

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableDeriveRenderablePositionsCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableDerivePositions.usf",
	"DeriveRenderablePositionsCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectablePointOverlayVS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectablePointOverlay.usf",
	"PointOverlayVS", SF_Vertex);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectablePointOverlayPS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectablePointOverlay.usf",
	"PointOverlayPS", SF_Pixel);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableDeriveLineOverlayAttributesCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableDeriveLineOverlayAttributes.usf",
	"DeriveLineOverlayAttributesCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableApplyMarqueePreviewCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableMarqueePreview.usf",
	"ApplyMarqueePreviewCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectionFindNearestSurfaceDistanceCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionSurfaceHit.usf",
	"FindNearestSurfaceDistanceCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectionFindNearestSurfacePixelCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionSurfaceHit.usf",
	"FindNearestSurfacePixelCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectionWriteSurfaceHitCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionSurfaceHit.usf",
	"WriteSurfaceHitCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableMarkHoveredSelectableCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableHoverMask.usf",
	"MarkHoveredSelectableCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableLineOverlayVS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableLineOverlay.usf",
	"LineOverlayVS", SF_Vertex);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableLineOverlayPS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableLineOverlay.usf",
	"LineOverlayPS", SF_Pixel);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableTriangleOverlayVS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableTriangleOverlay.usf",
	"TriangleOverlayVS", SF_Vertex);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableTriangleOverlayPS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableTriangleOverlay.usf",
	"TriangleOverlayPS", SF_Pixel);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableOverlayComposePS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableOverlayCompose.usf",
	"SelectableOverlayComposePS", SF_Pixel);

bool FDynamicMeshSelectableDeriveRenderablePositionsCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableDeriveRenderablePositionsCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	OutEnvironment.SetDefine(TEXT("THREAD_GROUP_SIZE"), ThreadGroupSize);
}

bool FDynamicMeshSelectablePointOverlayVS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectablePointOverlayPS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableDeriveLineOverlayAttributesCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableDeriveLineOverlayAttributesCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	OutEnvironment.SetDefine(TEXT("THREAD_GROUP_SIZE"), ThreadGroupSize);
}

bool FDynamicMeshSelectableApplyMarqueePreviewCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableApplyMarqueePreviewCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	OutEnvironment.SetDefine(TEXT("THREAD_GROUP_SIZE"), ThreadGroupSize);
}

bool FDynamicMeshSelectionFindNearestSurfaceDistanceCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectionFindNearestSurfaceDistanceCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	OutEnvironment.SetDefine(TEXT("THREAD_GROUP_SIZE"), ThreadGroupSize);
}

bool FDynamicMeshSelectionFindNearestSurfacePixelCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectionFindNearestSurfacePixelCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	OutEnvironment.SetDefine(TEXT("THREAD_GROUP_SIZE"), ThreadGroupSize);
}

bool FDynamicMeshSelectionWriteSurfaceHitCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableMarkHoveredSelectableCS::SetPickStageDefines(FShaderCompilerEnvironment& OutEnvironment)
{
	auto SetUintDefine = [&OutEnvironment](const TCHAR* InName, uint32 InValue)
	{
		OutEnvironment.SetDefine(InName, *FString::Printf(TEXT("0x%08Xu"), InValue));
	};

	SetUintDefine(TEXT("PICK_STAGE_MIN_DISTANCE_WORD"), MinDistanceWord);
	SetUintDefine(TEXT("PICK_STAGE_NEAREST_SELECTABLE_WORD"), NearestSelectableWord);
	SetUintDefine(TEXT("PICK_STAGE_CLEAR_VALUE"), PickStageClearValue);
	SetUintDefine(TEXT("PICK_STAGE_WRAPPED_FLAG"), PickStageWrappedFlag);
	SetUintDefine(TEXT("PICK_STAGE_NOT_PREFERRED_FLAG"), PickStageNotPreferredFlag);
	SetUintDefine(TEXT("PICK_STAGE_SELECTABLE_INDEX_MASK"), PickStageSelectableIndexMask);
	SetUintDefine(TEXT("PICK_STAGE_NO_CYCLE_START_INDEX"), NoCycleStartSelectableIndex);
	SetUintDefine(TEXT("PICK_STAGE_FIND_MIN_DISTANCE"), (uint32)EDynamicMeshSelectablePickStage::FindMinDistance);
	SetUintDefine(TEXT("PICK_STAGE_FIND_NEAREST_SELECTABLE"), (uint32)EDynamicMeshSelectablePickStage::FindNearestSelectable);
}

bool FDynamicMeshSelectableMarkHoveredSelectableCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableMarkHoveredSelectableCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	SetPickStageDefines(OutEnvironment);
}

bool FDynamicMeshSelectableLineOverlayVS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableLineOverlayPS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableTriangleOverlayVS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableTriangleOverlayPS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableOverlayComposePS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

FRHIVertexDeclaration* GetDynamicMeshSelectablePointOverlayVertexDeclaration()
{
	constexpr bool bUseInstanceIndex = true;
	FVertexDeclarationElementList Elements;
	Elements.Add(FVertexElement(0, 0, VET_Float3, 0, (uint16)sizeof(FVector3f), bUseInstanceIndex));

	return PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
}

FRHIVertexDeclaration* GetDynamicMeshSelectableLineOverlayVertexDeclaration()
{
	const uint16 PositionStride = (uint16)(sizeof(FVector3f) * FDynamicMeshSelectableLineOverlayVS::NumVerticesPerLine);
	const uint16 AttributeStride = (uint16)(sizeof(uint32) * FDynamicMeshSelectableDeriveLineOverlayAttributesCS::NumUintsPerLine);
	constexpr bool bUseInstanceIndex = true;
	FVertexDeclarationElementList Elements;
	Elements.Add(FVertexElement(0, 0, VET_Float3, 0, PositionStride, bUseInstanceIndex));
	Elements.Add(FVertexElement(0, (uint8)sizeof(FVector3f), VET_Float3, 1, PositionStride, bUseInstanceIndex));
	Elements.Add(FVertexElement(1, 0, VET_UInt, 2, AttributeStride, bUseInstanceIndex));
	Elements.Add(FVertexElement(1, (uint8)sizeof(uint32), VET_Float2, 3, AttributeStride, bUseInstanceIndex));

	return PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
}

FRHIVertexDeclaration* GetDynamicMeshSelectableLinePositionsVertexDeclaration()
{
	const uint16 PositionStride = (uint16)(sizeof(FVector3f) * FDynamicMeshSelectableLineOverlayVS::NumVerticesPerLine);
	constexpr bool bUseInstanceIndex = true;
	FVertexDeclarationElementList Elements;
	Elements.Add(FVertexElement(0, 0, VET_Float3, 0, PositionStride, bUseInstanceIndex));
	Elements.Add(FVertexElement(0, (uint8)sizeof(FVector3f), VET_Float3, 1, PositionStride, bUseInstanceIndex));

	return PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
}

FRHIVertexDeclaration* GetDynamicMeshSelectableTriangleCornersVertexDeclaration()
{
	const uint16 CornerStride = (uint16)(sizeof(FVector3f) * FDynamicMeshSelectableTriangleOverlayVS::NumVerticesPerTriangle);
	constexpr bool bUseInstanceIndex = true;
	FVertexDeclarationElementList Elements;
	Elements.Add(FVertexElement(0, 0, VET_Float3, 0, CornerStride, bUseInstanceIndex));
	Elements.Add(FVertexElement(0, (uint8)sizeof(FVector3f), VET_Float3, 1, CornerStride, bUseInstanceIndex));
	Elements.Add(FVertexElement(0, (uint8)(sizeof(FVector3f) * 2), VET_Float3, 2, CornerStride, bUseInstanceIndex));

	return PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
}

FRHIVertexDeclaration* GetDynamicMeshSelectionRegionFanVertexDeclaration()
{
	constexpr bool bUseInstanceIndex = false;
	FVertexDeclarationElementList Elements;
	Elements.Add(FVertexElement(0, 0, VET_Float2, 0, (uint16)sizeof(FVector2f), bUseInstanceIndex));

	return PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
}

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectionRegionFanVS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionRegionMask.usf",
	"RegionFanVS", SF_Vertex);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectionRegionFanPS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionRegionMask.usf",
	"RegionFanPS", SF_Pixel);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectionRegionCoverPS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionRegionMask.usf",
	"RegionCoverPS", SF_Pixel);

bool FDynamicMeshSelectionRegionFanVS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectionRegionFanPS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectionRegionCoverPS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectionRegionCoverPS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	OutEnvironment.SetRenderTargetOutputFormat(0, PF_R8_UINT);
}

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectionTriangleVisibilityVS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionTriangleVisibility.usf",
	"TriangleVisibilityVS", SF_Vertex);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectionTriangleVisibilityPS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionTriangleVisibility.usf",
	"TriangleVisibilityPS", SF_Pixel);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableFrontFacingCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectionTriangleVisibility.usf",
	"SelectableFrontFacingCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableVertexRegionTestCS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableRegionTest.usf",
	"SelectableVertexRegionTestCS", SF_Compute);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableEdgeRegionTestVS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableRegionTest.usf",
	"SelectableEdgeRegionTestVS", SF_Vertex);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableEdgeRegionTestPS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableRegionTest.usf",
	"SelectableEdgeRegionTestPS", SF_Pixel);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableFaceRegionTestTriangleVS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableRegionTest.usf",
	"SelectableFaceRegionTestTriangleVS", SF_Vertex);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableFaceRegionTestTriangleCenterVS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableRegionTest.usf",
	"SelectableFaceRegionTestTriangleCenterVS", SF_Vertex);

IMPLEMENT_GLOBAL_SHADER(
	FDynamicMeshSelectableFaceRegionTestPS,
	"/Plugin/MeshModelingToolset/Private/ModelingComponents/Selection/DynamicMeshSelectableRegionTest.usf",
	"SelectableFaceRegionTestPS", SF_Pixel);

bool FDynamicMeshSelectionTriangleVisibilityVS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectionTriangleVisibilityPS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableFrontFacingCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableFrontFacingCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	OutEnvironment.SetDefine(TEXT("THREAD_GROUP_SIZE"), ThreadGroupSize);
}

bool FDynamicMeshSelectableVertexRegionTestCS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableVertexRegionTestCS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	OutEnvironment.SetDefine(TEXT("THREAD_GROUP_SIZE"), ThreadGroupSize);
	FDynamicMeshSelectableMarkHoveredSelectableCS::SetPickStageDefines(OutEnvironment);
}

bool FDynamicMeshSelectableEdgeRegionTestVS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableEdgeRegionTestPS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableEdgeRegionTestPS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	FDynamicMeshSelectableMarkHoveredSelectableCS::SetPickStageDefines(OutEnvironment);
}

bool FDynamicMeshSelectableFaceRegionTestTriangleVS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableFaceRegionTestTriangleCenterVS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

bool FDynamicMeshSelectableFaceRegionTestPS::ShouldCompilePermutation(
	const FGlobalShaderPermutationParameters& InParameters)
{
	return MeshModelingToolsetShadersLocals::ShouldCompileSelectableShader(InParameters);
}

void FDynamicMeshSelectableFaceRegionTestPS::ModifyCompilationEnvironment(
	const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FGlobalShader::ModifyCompilationEnvironment(InParameters, OutEnvironment);

	FDynamicMeshSelectableMarkHoveredSelectableCS::SetPickStageDefines(OutEnvironment);
}

FRHIVertexDeclaration* GetDynamicMeshSelectionTriangleVertexDeclaration()
{
	constexpr bool bUseInstanceIndex = false;
	FVertexDeclarationElementList Elements;
	Elements.Add(FVertexElement(0, 0, VET_Float3, 0, (uint16)sizeof(FVector3f), bUseInstanceIndex));

	return PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
}
