// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "GlobalShader.h"
#include "SceneView.h"
#include "ShaderParameterMacros.h"
#include "ShaderParameterStruct.h"
#include "ShaderPermutation.h"

class FDynamicMeshSelectableDeriveRenderablePositionsCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(
		FDynamicMeshSelectableDeriveRenderablePositionsCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableDeriveRenderablePositionsCS, FGlobalShader);

public:
	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, NumRenderableVertices)

		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, MeshPositions)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, MeshVertexIDPerRenderableVertex)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, OutRenderablePositions)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectionTriangleVisibilityVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectionTriangleVisibilityVS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectionTriangleVisibilityVS, FGlobalShader);

public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FMatrix44f, LocalToClip)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectionTriangleVisibilityPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectionTriangleVisibilityPS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectionTriangleVisibilityPS, FGlobalShader);

public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(float, FrontFaceSign)
		SHADER_PARAMETER(uint32, bShowBackFaces)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicMeshSelectableOcclusionParameters, )
	SHADER_PARAMETER(FMatrix44f, LocalToClip)
	SHADER_PARAMETER(FVector2f, ViewSize)
	SHADER_PARAMETER(uint32, bPerspective)
	SHADER_PARAMETER(FVector3f, LocalViewOrigin)
	SHADER_PARAMETER(FVector3f, LocalViewDirection)
	SHADER_PARAMETER(float, RelativeCoplanarTolerance)
	SHADER_PARAMETER(float, ProjectedTriangleTolerancePixels)

	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, VertexPositionsPerTriangleCorner)
END_SHADER_PARAMETER_STRUCT()

class FDynamicMeshSelectableFrontFacingCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableFrontFacingCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableFrontFacingCS, FGlobalShader);

public:
	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectableOcclusionParameters, Occlusion)

		SHADER_PARAMETER(uint32, NumTriangles)
		SHADER_PARAMETER(uint32, NumSlotsPerTriangle)
		SHADER_PARAMETER(uint32, bElementIndexIsTriangleIndex)
		SHADER_PARAMETER(uint32, NumElements)

		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, ElementPerTriangleSlot)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutFrontFacingMask)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionRegionParameters, )
	SHADER_PARAMETER(FIntPoint, Min)
	SHADER_PARAMETER(FIntPoint, Size)
	SHADER_PARAMETER(uint32, bUseMask)

	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, Mask)
END_SHADER_PARAMETER_STRUCT()

enum class EDynamicMeshSelectableRegionTestOperation : uint8
{
	CollectInRegion,
	Pick,
	MAX
};

class FDynamicMeshSelectableRegionTestOperationDim : SHADER_PERMUTATION_ENUM_CLASS("REGION_TEST_OPERATION", EDynamicMeshSelectableRegionTestOperation);

enum class EDynamicMeshSelectablePickStage : uint32
{
	FindMinDistance = 0,
	FindNearestSelectable = 1
};

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionPickParameters, )
	SHADER_PARAMETER(FVector2f, CursorPosition)
	SHADER_PARAMETER(float, TolerancePixels)
	SHADER_PARAMETER(uint32, CycleStartSelectableIndex)
	SHADER_PARAMETER(uint32, Stage)
	SHADER_PARAMETER(uint32, bPreferMask)

	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, PreferredSelectableMask)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, InOutNearestSelectable)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionSurfaceSearchParameters, )
	SHADER_PARAMETER(FIntPoint, SearchMin)
	SHADER_PARAMETER(FIntPoint, SearchSize)
	SHADER_PARAMETER(FVector2f, CursorPosition)
	SHADER_PARAMETER(float, TolerancePixels)

	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, VisibilityTriangleIndex)

	SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, InOutNearestSurface)
END_SHADER_PARAMETER_STRUCT()

class FDynamicMeshSelectionFindNearestSurfaceDistanceCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectionFindNearestSurfaceDistanceCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectionFindNearestSurfaceDistanceCS, FGlobalShader);

public:
	static constexpr uint32 ThreadGroupSize = 8;
	static constexpr uint32 NumNearestSurfaceWords = 2;
	static constexpr uint32 NoNearestSurface = 0xFFFFFFFFu;

	using FParameters = FDynamicMeshSelectionSurfaceSearchParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectionFindNearestSurfacePixelCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectionFindNearestSurfacePixelCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectionFindNearestSurfacePixelCS, FGlobalShader);

public:
	static constexpr uint32 ThreadGroupSize = FDynamicMeshSelectionFindNearestSurfaceDistanceCS::ThreadGroupSize;

	using FParameters = FDynamicMeshSelectionSurfaceSearchParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectionWriteSurfaceHitCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectionWriteSurfaceHitCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectionWriteSurfaceHitCS, FGlobalShader);

public:
	static constexpr uint32 TriangleWord = 0;
	static constexpr uint32 LocalPositionWord = 1;
	static constexpr uint32 NumSurfaceHitWords = 4;
	static constexpr uint32 NoSurfaceHit = 0xFFFFFFFFu;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FIntPoint, SearchMin)
		SHADER_PARAMETER(FIntPoint, SearchSize)
		SHADER_PARAMETER(FMatrix44f, ClipToLocal)
		SHADER_PARAMETER(FVector2f, ViewSize)

		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, VisibilityTriangleIndex)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, VertexPositionsPerTriangleCorner)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, NearestSurface)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutSurfaceHit)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectionRegionFanVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectionRegionFanVS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectionRegionFanVS, FGlobalShader);

public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FVector2f, RegionSize)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectionRegionFanPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectionRegionFanPS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectionRegionFanPS, FGlobalShader);

public:
	using FParameters = FEmptyShaderParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectionRegionCoverPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectionRegionCoverPS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectionRegionCoverPS, FGlobalShader);

public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectableVertexRegionTestCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableVertexRegionTestCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableVertexRegionTestCS, FGlobalShader);

public:
	static constexpr uint32 ThreadGroupSize = 64;

	using FPermutationDomain = TShaderPermutationDomain<FDynamicMeshSelectableRegionTestOperationDim>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectableOcclusionParameters, Occlusion)
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionRegionParameters, Region)
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionPickParameters, Pick)

		SHADER_PARAMETER(uint32, NumPoints)
		SHADER_PARAMETER(uint32, NumSelectables)
		SHADER_PARAMETER(uint32, bIncludeOccluded)
		SHADER_PARAMETER(uint32, bUseFrontFacingPointMask)

		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float>, VertexPositionPerPoint)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, FrontFacingPointMask)

		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, VisibilityTriangleIndex)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutSelectableInRegionMask)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectableEdgeRegionTestVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableEdgeRegionTestVS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableEdgeRegionTestVS, FGlobalShader);

public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectableOcclusionParameters, Occlusion)

		SHADER_PARAMETER(float, LineWidthPixels)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectableEdgeRegionTestPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableEdgeRegionTestPS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableEdgeRegionTestPS, FGlobalShader);

public:
	using FPermutationDomain = TShaderPermutationDomain<FDynamicMeshSelectableRegionTestOperationDim>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectableOcclusionParameters, Occlusion)
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionRegionParameters, Region)
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionPickParameters, Pick)

		SHADER_PARAMETER(float, LineWidthPixels)

		SHADER_PARAMETER(uint32, NumSelectables)
		SHADER_PARAMETER(uint32, bSelectableIndexIsLineIndex)
		SHADER_PARAMETER(uint32, bIncludeOccluded)
		SHADER_PARAMETER(uint32, bUseFrontFacingLineMask)

		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SelectableEdgePerLine)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, FrontFacingLineMask)

		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, VisibilityTriangleIndex)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutSelectableInRegionMask)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicMeshSelectableFaceRegionTestVertexParameters, )
	SHADER_PARAMETER(FMatrix44f, LocalToClip)
	SHADER_PARAMETER(FVector2f, ViewSize)
END_SHADER_PARAMETER_STRUCT()

class FDynamicMeshSelectableFaceRegionTestTriangleVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableFaceRegionTestTriangleVS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableFaceRegionTestTriangleVS, FGlobalShader);

public:
	using FParameters = FDynamicMeshSelectableFaceRegionTestVertexParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectableFaceRegionTestTriangleCenterVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableFaceRegionTestTriangleCenterVS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableFaceRegionTestTriangleCenterVS, FGlobalShader);

public:
	using FParameters = FDynamicMeshSelectableFaceRegionTestVertexParameters;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectableFaceRegionTestPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableFaceRegionTestPS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableFaceRegionTestPS, FGlobalShader);

public:
	using FPermutationDomain = TShaderPermutationDomain<FDynamicMeshSelectableRegionTestOperationDim>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionRegionParameters, Region)
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectionPickParameters, Pick)

		SHADER_PARAMETER(uint32, NumSelectables)
		SHADER_PARAMETER(uint32, bSelectableFaceIndexIsTriangleIndex)
		SHADER_PARAMETER(uint32, bIncludeOccluded)
		SHADER_PARAMETER(uint32, bUseFrontFacingFaceMask)

		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SelectableFacePerTriangle)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, FrontFacingFaceMask)

		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, VisibilityTriangleIndex)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutSelectableInRegionMask)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectableOverlayLayerCount : SHADER_PERMUTATION_SPARSE_INT("OVERLAY_LAYER_COUNT", 1, 2);

/** X-ray overlay for wireframe view modes: occluded elements are drawn dimmed and depth-sorted instead of hidden. */
class FDynamicMeshSelectableOverlayXRay : SHADER_PERMUTATION_BOOL("OVERLAY_XRAY");

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicMeshSelectableOverlayCommonParameters, )
	SHADER_PARAMETER(FMatrix44f, LocalToClip)
	SHADER_PARAMETER(FVector2f, ViewSize)
	SHADER_PARAMETER(FIntPoint, ViewRectMin)
	SHADER_PARAMETER(FVector2f, SceneDepthJitterPixels)

	SHADER_PARAMETER(FVector4f, UnselectedColor)
	SHADER_PARAMETER(FVector4f, SelectedColor)
	SHADER_PARAMETER(FVector4f, HoverOverSelectedColor)
	SHADER_PARAMETER(FVector4f, HoverOverUnselectedColor)

	SHADER_PARAMETER(float, SceneDeviceDepthMinimumTolerance)
	SHADER_PARAMETER(float, SceneDeviceDepthRelativeTolerance)
	SHADER_PARAMETER(float, OcclusionSlopeWeight)

	SHADER_PARAMETER(float, OccludedBrightness)
	SHADER_PARAMETER(float, DepthNudgeViewUnitsPerPixel)
	SHADER_PARAMETER(float, OrthoDeviceDepthPerViewUnit)
	SHADER_PARAMETER(uint32, bPerspectiveView)

	SHADER_PARAMETER(uint32, NumSelectableWords)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, SelectionMask)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, HoverMask)

	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<uint>, VisibilityTriangleIndex)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, VisibilityDepth)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float2>, VisibilityDepthGradient)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, SceneDepth)
END_SHADER_PARAMETER_STRUCT()

class FDynamicMeshSelectablePointOverlayVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectablePointOverlayVS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectablePointOverlayVS, FGlobalShader);

public:
	static constexpr uint32 NumVerticesPerPoint = 1;
	static constexpr uint32 NumTrianglesPerQuad = 2;

	using FPermutationDomain = TShaderPermutationDomain<FDynamicMeshSelectableOverlayXRay>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableOverlayCommonParameters, Common)

		SHADER_PARAMETER(float, MaxPointSizePixels)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectablePointOverlayPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectablePointOverlayPS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectablePointOverlayPS, FGlobalShader);

public:
	using FPermutationDomain = TShaderPermutationDomain<FDynamicMeshSelectableOverlayXRay>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableOverlayCommonParameters, Common)

		SHADER_PARAMETER(float, MaxPointSizePixels)
		SHADER_PARAMETER(float, UnselectedPointSizePixels)
		SHADER_PARAMETER(float, SelectedPointSizePixels)

		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, VisibleSelectableMask)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, DrawnSelectableMask)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectableDeriveLineOverlayAttributesCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableDeriveLineOverlayAttributesCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableDeriveLineOverlayAttributesCS, FGlobalShader);

public:
	static constexpr uint32 ThreadGroupSize = 64;
	static constexpr uint32 MaxSelectablesPerLine = 2;
	static constexpr uint32 NumUintsPerLine = 3;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, NumLines)
		SHADER_PARAMETER(uint32, NumSelectableWords)
		SHADER_PARAMETER(uint32, bSelectableIndexIsLineIndex)
		SHADER_PARAMETER(uint32, NumSelectablesPerLine)
		SHADER_PARAMETER(uint32, bRequireAllSelectablesPerLine)
		SHADER_PARAMETER(uint32, MaxVertexID)
		SHADER_PARAMETER(uint32, bUseFrontFacingLineMask)

		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, SelectionMask)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, HoverMask)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SelectablesPerLine)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, VertexIDPairPerLine)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float>, SoftWeightPerVertexID)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, FrontFacingLineMask)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, OutLineOverlayAttributes)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectableApplyMarqueePreviewCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableApplyMarqueePreviewCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableApplyMarqueePreviewCS, FGlobalShader);

public:
	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, NumSelectableWords)
		SHADER_PARAMETER(uint32, bKeepSelection)
		SHADER_PARAMETER(uint32, bRemoveRegion)

		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, SelectionMask)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, SelectableInRegionMask)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutDisplayedSelectionMask)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectableMarkHoveredSelectableCS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableMarkHoveredSelectableCS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableMarkHoveredSelectableCS, FGlobalShader);

public:
	static constexpr uint32 NumPickStageWords = 2;
	static constexpr uint32 MinDistanceWord = 0;
	static constexpr uint32 NearestSelectableWord = 1;
	static constexpr uint32 PickStageClearValue = 0xFFFFFFFFu;
	static constexpr uint32 PickStageWrappedFlag = 0x80000000u;
	static constexpr uint32 PickStageNotPreferredFlag = 0x40000000u;
	static constexpr uint32 PickStageSelectableIndexMask = 0x3FFFFFFFu;
	static constexpr uint32 NoCycleStartSelectableIndex = 0xFFFFFFFFu;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, NumSelectables)

		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, NearestSelectable)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, OutHoverMask)
	END_SHADER_PARAMETER_STRUCT()

	static void SetPickStageDefines(FShaderCompilerEnvironment& OutEnvironment);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
	static void ModifyCompilationEnvironment(
		const FGlobalShaderPermutationParameters& InParameters, FShaderCompilerEnvironment& OutEnvironment);
};

class FDynamicMeshSelectableLineOverlayVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableLineOverlayVS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableLineOverlayVS, FGlobalShader);

public:
	static constexpr uint32 NumVerticesPerLine = 2;
	static constexpr uint32 NumTrianglesPerQuad = 2;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableOverlayCommonParameters, Common)

		SHADER_PARAMETER(float, LineWidthPixels)
		SHADER_PARAMETER(uint32, bDrawSelected)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectableLineOverlayPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableLineOverlayPS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableLineOverlayPS, FGlobalShader);

public:
	using FPermutationDomain = TShaderPermutationDomain<FDynamicMeshSelectableOverlayXRay>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableOverlayCommonParameters, Common)
		SHADER_PARAMETER_STRUCT(FDynamicMeshSelectableOcclusionParameters, Occlusion)

		SHADER_PARAMETER(float, LineWidthPixels)
		SHADER_PARAMETER(FVector4f, SoftSelectedColor)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectableTriangleOverlayVS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableTriangleOverlayVS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableTriangleOverlayVS, FGlobalShader);

public:
	static constexpr uint32 NumVerticesPerTriangle = 3;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableOverlayCommonParameters, Common)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectableTriangleOverlayPS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableTriangleOverlayPS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableTriangleOverlayPS, FGlobalShader);

public:
	using FPermutationDomain = TShaderPermutationDomain<FDynamicMeshSelectableOverlayXRay>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicMeshSelectableOverlayCommonParameters, Common)

		SHADER_PARAMETER(uint32, bSelectableFaceIndexIsTriangleIndex)
		SHADER_PARAMETER(float, FrontFaceSign)
		SHADER_PARAMETER(uint32, bShowBackFaces)

		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SelectableFacePerTriangle)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

class FDynamicMeshSelectableOverlayComposePS : public FGlobalShader
{
	DECLARE_EXPORTED_GLOBAL_SHADER(FDynamicMeshSelectableOverlayComposePS, MESHMODELINGTOOLSETSHADERS_API);
	SHADER_USE_PARAMETER_STRUCT(FDynamicMeshSelectableOverlayComposePS, FGlobalShader);

public:
	using FPermutationDomain = TShaderPermutationDomain<FDynamicMeshSelectableOverlayLayerCount>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)

		SHADER_PARAMETER_RDG_TEXTURE_ARRAY(Texture2D, OverlayLayers, [2])
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EyeAdaptationBuffer)

		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& InParameters);
};

MESHMODELINGTOOLSETSHADERS_API FRHIVertexDeclaration* GetDynamicMeshSelectionTriangleVertexDeclaration();
MESHMODELINGTOOLSETSHADERS_API FRHIVertexDeclaration* GetDynamicMeshSelectablePointOverlayVertexDeclaration();
MESHMODELINGTOOLSETSHADERS_API FRHIVertexDeclaration* GetDynamicMeshSelectableLineOverlayVertexDeclaration();
MESHMODELINGTOOLSETSHADERS_API FRHIVertexDeclaration* GetDynamicMeshSelectableLinePositionsVertexDeclaration();
MESHMODELINGTOOLSETSHADERS_API FRHIVertexDeclaration* GetDynamicMeshSelectableTriangleCornersVertexDeclaration();
MESHMODELINGTOOLSETSHADERS_API FRHIVertexDeclaration* GetDynamicMeshSelectionRegionFanVertexDeclaration();
