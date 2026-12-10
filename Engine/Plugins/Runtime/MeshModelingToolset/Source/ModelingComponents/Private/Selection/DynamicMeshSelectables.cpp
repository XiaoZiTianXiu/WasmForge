// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshSelectables.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "GlobalShader.h"
#include "GroupTopology.h"
#include "Math/Color.h"
#include "MeshModelingToolsetShaders/Selection/DynamicMeshSelectableShaders.h"
#include "PixelFormat.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "SegmentTypes.h"
#include "Selection/DynamicMeshSelectableOverlayPass.h"
#include "Selection/DynamicMeshSelectableRegionTestPass.h"
#include "Selections/GeometrySelectionUtil.h"
#include "Templates/Function.h"
#include "UDynamicMesh.h"

namespace UE::Geometry
{

namespace DynamicMeshSelectablesLocals
{

constexpr bool bWireframeSelectableIndexIsLineIndex = false;

template<typename ElementType>
static FRDGBufferRef UploadBuffer(
	FRDGBuilder& InOutGraphBuilder, TConstArrayView<ElementType> InData, const TCHAR* InName)
{
	check(InData.Num() > 0);

	FRDGBufferRef Buffer = InOutGraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(ElementType), InData.Num()), InName);

	InOutGraphBuilder.QueueBufferUpload(Buffer, InData);

	return Buffer;
}

static void UploadBuffer(
	FRDGBuilder& InOutGraphBuilder,
	TConstArrayView<uint32> InData,
	TRefCountPtr<FRDGPooledBuffer>& OutBuffer,
	const TCHAR* InName)
{
	check(IsInRenderingThread());
	check(OutBuffer.IsValid() == false);

	if (InData.IsEmpty() == false)
	{
		OutBuffer = InOutGraphBuilder.ConvertToExternalBuffer(UploadBuffer(InOutGraphBuilder, InData, InName));
	}
}

[[nodiscard]] static TRefCountPtr<FRDGPooledBuffer> DerivePositions(
	FRDGBuilder& InOutGraphBuilder,
	FRDGBufferRef InMeshPositions,
	const TRefCountPtr<FRDGPooledBuffer>& InVertexIDs,
	const TCHAR* InName)
{
	check(IsInRenderingThread());

	if (InVertexIDs.IsValid() == false)
	{
		return nullptr;
	}

	FRDGBufferRef VertexIDBuffer = InOutGraphBuilder.RegisterExternalBuffer(InVertexIDs);
	const int32 NumVertices = (int32)VertexIDBuffer->Desc.NumElements;

	FRDGBufferRef Positions = InOutGraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(float), NumVertices * 3), InName);

	TShaderMapRef<FDynamicMeshSelectableDeriveRenderablePositionsCS> ComputeShader(
		GetGlobalShaderMap(GMaxRHIShaderPlatform));

	FDynamicMeshSelectableDeriveRenderablePositionsCS::FParameters* Parameters =
		InOutGraphBuilder.AllocParameters<FDynamicMeshSelectableDeriveRenderablePositionsCS::FParameters>();
	Parameters->NumRenderableVertices = (uint32)NumVertices;

	Parameters->MeshPositions = InOutGraphBuilder.CreateSRV(InMeshPositions, PF_R32_FLOAT);
	Parameters->MeshVertexIDPerRenderableVertex = InOutGraphBuilder.CreateSRV(VertexIDBuffer, PF_R32_UINT);

	Parameters->OutRenderablePositions = InOutGraphBuilder.CreateUAV(Positions, PF_R32_FLOAT);

	FComputeShaderUtils::AddPass(
		InOutGraphBuilder,
		RDG_EVENT_NAME("DynamicMeshSelectables.DerivePositions"),
		ComputeShader,
		Parameters,
		FComputeShaderUtils::GetGroupCount(
			NumVertices, FDynamicMeshSelectableDeriveRenderablePositionsCS::ThreadGroupSize));

	return InOutGraphBuilder.ConvertToExternalBuffer(Positions);
}

[[nodiscard]] static FDynamicMeshSelectableDerivedBuffer::FDeriveFunc MakeDerivePositionsFunc(
	const TRefCountPtr<FRDGPooledBuffer>& InVertexIDs, const TCHAR* InName)
{
	return [InVertexIDs, InName](FRDGBuilder& InOutGraphBuilder, FRDGBufferRef InPositionsPerVertexID)
	{
		return DerivePositions(InOutGraphBuilder, InPositionsPerVertexID, InVertexIDs, InName);
	};
}

constexpr uint32 NoSelectableIndex = MAX_uint32;

static uint32 ToSelectableIndexOrNone(TConstArrayView<int32> InSelectablePerMeshID, int32 InMeshID)
{
	return InSelectablePerMeshID.IsValidIndex(InMeshID) && InSelectablePerMeshID[InMeshID] != INDEX_NONE
		? (uint32)InSelectablePerMeshID[InMeshID]
		: NoSelectableIndex;
}

static uint32 ToSelectableIndexOrNone(const int32* InSelectableIndex)
{
	return InSelectableIndex != nullptr ? (uint32)*InSelectableIndex : NoSelectableIndex;
}

static uint32 ToSelectableIndexOrNone(int32 InSelectableIndex, int32 InNumSelectables)
{
	return InSelectableIndex >= 0 && InSelectableIndex < InNumSelectables ? (uint32)InSelectableIndex : NoSelectableIndex;
}

using FAddSelectableRegionTestPassesFunc = TFunction<void(
	FRDGBuilder&, const FDynamicMeshSelectableRegionTestInputs&, const FDynamicMeshSelectableRegionTestOperation&,
	const FDynamicMeshSelectionVisibilityBuffer&)>;

using FAddOverlayPassesFunc = TFunction<FDynamicMeshSelectableOverlayLayers(
	FRDGBuilder&, const FSceneView&, const FDynamicMeshSelectableOverlayInputs&)>;

using FDeriveVisibilityPositionsFunc = TFunction<FDynamicMeshSelectableVisibilityPositions(FRDGBuilder&)>;

using FAddFrontFacingPassesFunc = TFunction<void(FRDGBuilder&, FDynamicMeshSelectionVisibilityBuffer&)>;

constexpr uint32 NumCornersPerTriangle = 3u;
constexpr uint32 NumEdgesPerTriangle = 3u;
constexpr uint32 NumFacesPerTriangle = 1u;

[[nodiscard]] static FRDGBufferRef RegisterDerivedBuffer(
	FRDGBuilder& InOutGraphBuilder, const FDynamicMeshSelectableDerivedBufferPtr& InDerivedBuffer)
{
	if (InDerivedBuffer.IsValid() == false)
	{
		return nullptr;
	}

	const TRefCountPtr<FRDGPooledBuffer>& Buffer = InDerivedBuffer->Derive_RenderThread(InOutGraphBuilder);
	return Buffer.IsValid() ? InOutGraphBuilder.RegisterExternalBuffer(Buffer) : nullptr;
}

[[nodiscard]] static FDeriveVisibilityPositionsFunc MakeDeriveVisibilityPositionsFunc(
	const FDynamicMeshSelectableDerivedBufferRef& InVertexPositionsPerTriangleCorner,
	const FDynamicMeshSelectableDerivedBufferPtr& InVertexPositionPerPoint,
	const FDynamicMeshSelectableDerivedBufferPtr& InVertexPositionPairPerLine)
{
	check(IsInRenderingThread());

	return [InVertexPositionsPerTriangleCorner, InVertexPositionPerPoint, InVertexPositionPairPerLine](FRDGBuilder& InOutGraphBuilder)
	{
		check(IsInRenderingThread());

		FDynamicMeshSelectableVisibilityPositions Positions;
		Positions.VertexPositionsPerTriangleCorner = RegisterDerivedBuffer(InOutGraphBuilder, InVertexPositionsPerTriangleCorner);
		Positions.VertexPositionPerPoint = RegisterDerivedBuffer(InOutGraphBuilder, InVertexPositionPerPoint);
		Positions.VertexPositionPairPerLine = RegisterDerivedBuffer(InOutGraphBuilder, InVertexPositionPairPerLine);
		return Positions;
	};
}

[[nodiscard]] static FAddSelectableRegionTestPassesFunc MakeVertexModeRegionTestPassesFunc()
{
	check(IsInRenderingThread());

	return [](
		FRDGBuilder& InOutGraphBuilder,
		const FDynamicMeshSelectableRegionTestInputs& InRegionTestInputs,
		const FDynamicMeshSelectableRegionTestOperation& InOperation,
		const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer)
	{
		check(IsInRenderingThread());

		if (InVisibilityBuffer.VertexPositionPerPoint == nullptr)
		{
			return;
		}

		AddDynamicMeshSelectableVertexRegionTestPass(InOutGraphBuilder, InRegionTestInputs, InOperation, InVisibilityBuffer);
	};
}

[[nodiscard]] static FAddSelectableRegionTestPassesFunc MakeEdgeModeRegionTestPassesFunc(
	bool bInSelectableIndexIsLineIndex, const TRefCountPtr<FRDGPooledBuffer>& InSelectableEdgePerLine)
{
	check(IsInRenderingThread());

	if (bInSelectableIndexIsLineIndex == false && InSelectableEdgePerLine.IsValid() == false)
	{
		return {};
	}

	return [bInSelectableIndexIsLineIndex, InSelectableEdgePerLine](
		FRDGBuilder& InOutGraphBuilder,
		const FDynamicMeshSelectableRegionTestInputs& InRegionTestInputs,
		const FDynamicMeshSelectableRegionTestOperation& InOperation,
		const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer)
	{
		check(IsInRenderingThread());

		if (InVisibilityBuffer.VertexPositionPairPerLine == nullptr)
		{
			return;
		}

		AddDynamicMeshSelectableEdgeRegionTestPass(
			InOutGraphBuilder, InRegionTestInputs, InOperation, InVisibilityBuffer,
			bInSelectableIndexIsLineIndex,
			bInSelectableIndexIsLineIndex ? nullptr : InOutGraphBuilder.RegisterExternalBuffer(InSelectableEdgePerLine));
	};
}

[[nodiscard]] static FAddSelectableRegionTestPassesFunc MakeFaceModeRegionTestPassesFunc(
	bool bInSelectableFaceIndexIsTriangleIndex, const TRefCountPtr<FRDGPooledBuffer>& InSelectableFacePerTriangle)
{
	check(IsInRenderingThread());

	if (bInSelectableFaceIndexIsTriangleIndex == false && InSelectableFacePerTriangle.IsValid() == false)
	{
		return {};
	}

	return [bInSelectableFaceIndexIsTriangleIndex, InSelectableFacePerTriangle](
		FRDGBuilder& InOutGraphBuilder,
		const FDynamicMeshSelectableRegionTestInputs& InRegionTestInputs,
		const FDynamicMeshSelectableRegionTestOperation& InOperation,
		const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer)
	{
		check(IsInRenderingThread());

		AddDynamicMeshSelectableFaceRegionTestPass(
			InOutGraphBuilder, InRegionTestInputs, InOperation, InVisibilityBuffer,
			bInSelectableFaceIndexIsTriangleIndex,
			bInSelectableFaceIndexIsTriangleIndex ? nullptr : InOutGraphBuilder.RegisterExternalBuffer(InSelectableFacePerTriangle));
	};
}

[[nodiscard]] static FRDGBufferRef AddFrontFacingPassOrNull(
	FRDGBuilder& InOutGraphBuilder,
	const FDynamicMeshSelectionVisibilityBuffer& InVisibilityBuffer,
	const TRefCountPtr<FRDGPooledBuffer>& InElementPerTriangleSlot,
	uint32 InNumSlotsPerTriangle,
	uint32 InNumElements,
	const TCHAR* InName)
{
	if (InElementPerTriangleSlot.IsValid() == false)
	{
		return nullptr;
	}

	return AddDynamicMeshSelectableFrontFacingPass(
		InOutGraphBuilder, InVisibilityBuffer, InOutGraphBuilder.RegisterExternalBuffer(InElementPerTriangleSlot),
		InNumSlotsPerTriangle, InNumElements, InName);
}

[[nodiscard]] static FAddFrontFacingPassesFunc MakeVertexModeFrontFacingPassesFunc(
	int32 InNumSelectables,
	const TRefCountPtr<FRDGPooledBuffer>& InSelectableVertexPerTriangleCorner,
	const TRefCountPtr<FRDGPooledBuffer>& InWireframeLinePerTriangleEdge,
	uint32 InNumWireframeLines)
{
	check(IsInRenderingThread());

	return [InNumSelectables, InSelectableVertexPerTriangleCorner, InWireframeLinePerTriangleEdge, InNumWireframeLines](
		FRDGBuilder& InOutGraphBuilder, FDynamicMeshSelectionVisibilityBuffer& InOutVisibilityBuffer)
	{
		check(IsInRenderingThread());

		if (InOutVisibilityBuffer.bShowBackFaces)
		{
			return;
		}

		InOutVisibilityBuffer.FrontFacingPointMask = AddFrontFacingPassOrNull(
			InOutGraphBuilder, InOutVisibilityBuffer, InSelectableVertexPerTriangleCorner, NumCornersPerTriangle,
			(uint32)InNumSelectables, TEXT("DynamicMeshSelection.FrontFacingPointMask"));
		InOutVisibilityBuffer.FrontFacingLineMask = AddFrontFacingPassOrNull(
			InOutGraphBuilder, InOutVisibilityBuffer, InWireframeLinePerTriangleEdge, NumEdgesPerTriangle,
			InNumWireframeLines, TEXT("DynamicMeshSelection.FrontFacingLineMask"));
	};
}

[[nodiscard]] static FAddFrontFacingPassesFunc MakeEdgeModeFrontFacingPassesFunc(
	const TRefCountPtr<FRDGPooledBuffer>& InLinePerTriangleEdge, uint32 InNumLines)
{
	check(IsInRenderingThread());

	return [InLinePerTriangleEdge, InNumLines](
		FRDGBuilder& InOutGraphBuilder, FDynamicMeshSelectionVisibilityBuffer& InOutVisibilityBuffer)
	{
		check(IsInRenderingThread());

		if (InOutVisibilityBuffer.bShowBackFaces)
		{
			return;
		}

		InOutVisibilityBuffer.FrontFacingLineMask = AddFrontFacingPassOrNull(
			InOutGraphBuilder, InOutVisibilityBuffer, InLinePerTriangleEdge, NumEdgesPerTriangle,
			InNumLines, TEXT("DynamicMeshSelection.FrontFacingLineMask"));
	};
}

[[nodiscard]] static FAddFrontFacingPassesFunc MakeFaceModeFrontFacingPassesFunc(
	int32 InNumSelectables,
	bool bInSelectableFaceIndexIsTriangleIndex,
	const TRefCountPtr<FRDGPooledBuffer>& InSelectableFacePerTriangle,
	const TRefCountPtr<FRDGPooledBuffer>& InWireframeLinePerTriangleEdge,
	uint32 InNumWireframeLines)
{
	check(IsInRenderingThread());

	return [InNumSelectables, bInSelectableFaceIndexIsTriangleIndex, InSelectableFacePerTriangle,
		InWireframeLinePerTriangleEdge, InNumWireframeLines](
		FRDGBuilder& InOutGraphBuilder, FDynamicMeshSelectionVisibilityBuffer& InOutVisibilityBuffer)
	{
		check(IsInRenderingThread());

		if (InOutVisibilityBuffer.bShowBackFaces)
		{
			return;
		}

		InOutVisibilityBuffer.FrontFacingFaceMask = bInSelectableFaceIndexIsTriangleIndex
			? AddDynamicMeshSelectableFrontFacingPass(
				InOutGraphBuilder, InOutVisibilityBuffer, nullptr, NumFacesPerTriangle,
				(uint32)InNumSelectables, TEXT("DynamicMeshSelection.FrontFacingFaceMask"))
			: AddFrontFacingPassOrNull(
				InOutGraphBuilder, InOutVisibilityBuffer, InSelectableFacePerTriangle, NumFacesPerTriangle,
				(uint32)InNumSelectables, TEXT("DynamicMeshSelection.FrontFacingFaceMask"));
		InOutVisibilityBuffer.FrontFacingLineMask = AddFrontFacingPassOrNull(
			InOutGraphBuilder, InOutVisibilityBuffer, InWireframeLinePerTriangleEdge, NumEdgesPerTriangle,
			InNumWireframeLines, TEXT("DynamicMeshSelection.FrontFacingLineMask"));
	};
}

[[nodiscard]] static FRDGTextureRef CreateOverlayLayer(
	FRDGBuilder& InOutGraphBuilder, const FDynamicMeshSelectableOverlayInputs& InOverlayInputs, const TCHAR* InName)
{
	FRDGTextureRef OverlayLayer = InOutGraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(
			InOverlayInputs.VisibilityBuffer.PixelSpace.ViewRect.Size(), PF_FloatRGBA, FClearValueBinding::Transparent,
			TexCreate_RenderTargetable | TexCreate_ShaderResource),
		InName);
	AddClearRenderTargetPass(InOutGraphBuilder, OverlayLayer, FLinearColor::Transparent);
	return OverlayLayer;
}

[[nodiscard]] static FAddOverlayPassesFunc MakeVertexModeOverlayPassesFunc(
	int32 InNumSelectables,
	const FDynamicMeshSelectableDerivedBufferRef& InVertexPositionPerPoint,
	const FDynamicMeshSelectableDerivedBufferPtr& InVertexPositionPairPerWireframeLine,
	const TRefCountPtr<FRDGPooledBuffer>& InVertexIDPairPerWireframeLine,
	const TRefCountPtr<FRDGPooledBuffer>& InSelectableVertexPairPerWireframeLine)
{
	check(IsInRenderingThread());

	return [InNumSelectables, InVertexPositionPerPoint, InVertexPositionPairPerWireframeLine,
		InVertexIDPairPerWireframeLine, InSelectableVertexPairPerWireframeLine](
		FRDGBuilder& InOutGraphBuilder,
		const FSceneView& InView,
		const FDynamicMeshSelectableOverlayInputs& InOverlayInputs)
	{
		check(IsInRenderingThread());

		FDynamicMeshSelectableOverlayLayers OverlayLayers;
		FRDGBufferRef VertexPositionPerPoint = RegisterDerivedBuffer(InOutGraphBuilder, InVertexPositionPerPoint);
		if (VertexPositionPerPoint == nullptr)
		{
			return OverlayLayers;
		}

		// X-ray draws lines and points into one layer with shared depth, so a dimmed back vertex cannot cover a front edge
		FRDGTextureRef XRayDepth = InOverlayInputs.bXRay
			? CreateDynamicMeshSelectableXRayDepth(InOutGraphBuilder, InOverlayInputs)
			: nullptr;

		FRDGBufferRef VertexPositionPairPerWireframeLine = RegisterDerivedBuffer(InOutGraphBuilder, InVertexPositionPairPerWireframeLine);
		if (VertexPositionPairPerWireframeLine != nullptr && InVertexIDPairPerWireframeLine.IsValid()
			&& InSelectableVertexPairPerWireframeLine.IsValid())
		{
			OverlayLayers.Add(CreateOverlayLayer(InOutGraphBuilder, InOverlayInputs, TEXT("DynamicMeshSelection.LineOverlayLayer")));
			AddDynamicMeshSelectableLineOverlayPass(
				InOutGraphBuilder, InView, InOverlayInputs, OverlayLayers.Last(),
				VertexPositionPairPerWireframeLine,
				InOutGraphBuilder.RegisterExternalBuffer(InVertexIDPairPerWireframeLine),
				bWireframeSelectableIndexIsLineIndex, InOutGraphBuilder.RegisterExternalBuffer(InSelectableVertexPairPerWireframeLine), 2u,
				EDynamicMeshSelectableLineSelectionRule::AllSelectables, XRayDepth);
		}

		if (InOverlayInputs.VisibilityBuffer.VertexPositionPerPoint == nullptr)
		{
			return OverlayLayers;
		}

		FDynamicMeshSelectableRegionTestInputs RegionTestInputs;
		RegionTestInputs.NumSelectables = InNumSelectables;
		RegionTestInputs.RegionBounds = FIntRect(FIntPoint::ZeroValue, InOverlayInputs.VisibilityBuffer.PixelSpace.ViewRect.Size());
		RegionTestInputs.RegionBounds.InflateRect(FMath::CeilToInt(GetDynamicMeshSelectableMaxPointSizePixels(InOverlayInputs.VisibilityBuffer.PixelSpace) * 0.5f));

		FRDGBufferRef VisibleSelectableMask = InOutGraphBuilder.CreateBuffer(
			FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FMath::Max(1, FMath::DivideAndRoundUp(InNumSelectables, 32))),
			TEXT("DynamicMeshSelection.VisibleSelectableMask"));
		AddClearUAVPass(InOutGraphBuilder, InOutGraphBuilder.CreateUAV(VisibleSelectableMask), 0u);

		const FDynamicMeshSelectableRegionTestOperation CollectVisibleSelectables(
			TInPlaceType<FDynamicMeshSelectableCollectInRegionOperation>(), FDynamicMeshSelectableCollectInRegionOperation{ VisibleSelectableMask });
		AddDynamicMeshSelectableVertexRegionTestPass(InOutGraphBuilder, RegionTestInputs, CollectVisibleSelectables, InOverlayInputs.VisibilityBuffer);

		// Same test with occlusion ignored, so the points drawn dimmed are exactly the ones picking rejects as occluded
		FRDGBufferRef DrawnSelectableMask = nullptr;
		if (InOverlayInputs.bXRay)
		{
			DrawnSelectableMask = InOutGraphBuilder.CreateBuffer(
				FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FMath::Max(1, FMath::DivideAndRoundUp(InNumSelectables, 32))),
				TEXT("DynamicMeshSelection.DrawnSelectableMask"));
			AddClearUAVPass(InOutGraphBuilder, InOutGraphBuilder.CreateUAV(DrawnSelectableMask), 0u);

			FDynamicMeshSelectableRegionTestInputs IncludeOccludedRegionTestInputs = RegionTestInputs;
			IncludeOccludedRegionTestInputs.bIncludeOccluded = true;

			const FDynamicMeshSelectableRegionTestOperation CollectDrawnSelectables(
				TInPlaceType<FDynamicMeshSelectableCollectInRegionOperation>(), FDynamicMeshSelectableCollectInRegionOperation{ DrawnSelectableMask });
			AddDynamicMeshSelectableVertexRegionTestPass(
				InOutGraphBuilder, IncludeOccludedRegionTestInputs, CollectDrawnSelectables, InOverlayInputs.VisibilityBuffer);
		}

		if (XRayDepth == nullptr || OverlayLayers.IsEmpty())
		{
			OverlayLayers.Add(CreateOverlayLayer(InOutGraphBuilder, InOverlayInputs, TEXT("DynamicMeshSelection.PointOverlayLayer")));
		}
		AddDynamicMeshSelectablePointOverlayPass(
			InOutGraphBuilder, InView, InOverlayInputs, OverlayLayers.Last(), VertexPositionPerPoint, VisibleSelectableMask,
			DrawnSelectableMask, XRayDepth);
		return OverlayLayers;
	};
}

[[nodiscard]] static FAddOverlayPassesFunc MakeEdgeModeOverlayPassesFunc(
	const FDynamicMeshSelectableDerivedBufferRef& InVertexPositionPairPerLine,
	const TRefCountPtr<FRDGPooledBuffer>& InVertexIDPairPerLine,
	bool bInSelectableIndexIsLineIndex,
	const TRefCountPtr<FRDGPooledBuffer>& InSelectableEdgePerLine)
{
	check(IsInRenderingThread());

	if (InVertexIDPairPerLine.IsValid() == false
		|| (bInSelectableIndexIsLineIndex == false && InSelectableEdgePerLine.IsValid() == false))
	{
		return {};
	}

	return [InVertexPositionPairPerLine, InVertexIDPairPerLine, bInSelectableIndexIsLineIndex, InSelectableEdgePerLine](
		FRDGBuilder& InOutGraphBuilder,
		const FSceneView& InView,
		const FDynamicMeshSelectableOverlayInputs& InOverlayInputs)
	{
		check(IsInRenderingThread());

		FDynamicMeshSelectableOverlayLayers OverlayLayers;
		FRDGBufferRef VertexPositionPairPerLine = RegisterDerivedBuffer(InOutGraphBuilder, InVertexPositionPairPerLine);
		if (VertexPositionPairPerLine == nullptr)
		{
			return OverlayLayers;
		}

		OverlayLayers.Add(CreateOverlayLayer(InOutGraphBuilder, InOverlayInputs, TEXT("DynamicMeshSelection.LineOverlayLayer")));

		AddDynamicMeshSelectableLineOverlayPass(
			InOutGraphBuilder, InView, InOverlayInputs, OverlayLayers[0],
			VertexPositionPairPerLine,
			InOutGraphBuilder.RegisterExternalBuffer(InVertexIDPairPerLine),
			bInSelectableIndexIsLineIndex,
			bInSelectableIndexIsLineIndex ? nullptr : InOutGraphBuilder.RegisterExternalBuffer(InSelectableEdgePerLine),
			bInSelectableIndexIsLineIndex ? 0u : 1u,
			EDynamicMeshSelectableLineSelectionRule::AnySelectable,
			InOverlayInputs.bXRay ? CreateDynamicMeshSelectableXRayDepth(InOutGraphBuilder, InOverlayInputs) : nullptr);
		return OverlayLayers;
	};
}

[[nodiscard]] static FAddOverlayPassesFunc MakeFaceModeOverlayPassesFunc(
	const FDynamicMeshSelectableDerivedBufferRef& InVertexPositionsPerTriangleCorner,
	bool bInSelectableFaceIndexIsTriangleIndex,
	const TRefCountPtr<FRDGPooledBuffer>& InSelectableFacePerTriangle,
	const FDynamicMeshSelectableDerivedBufferPtr& InVertexPositionPairPerWireframeLine,
	const TRefCountPtr<FRDGPooledBuffer>& InVertexIDPairPerWireframeLine,
	const TRefCountPtr<FRDGPooledBuffer>& InSelectableFacePairPerWireframeLine)
{
	check(IsInRenderingThread());

	if (bInSelectableFaceIndexIsTriangleIndex == false && InSelectableFacePerTriangle.IsValid() == false)
	{
		return {};
	}

	return [InVertexPositionsPerTriangleCorner, bInSelectableFaceIndexIsTriangleIndex, InSelectableFacePerTriangle,
		InVertexPositionPairPerWireframeLine, InVertexIDPairPerWireframeLine, InSelectableFacePairPerWireframeLine](
		FRDGBuilder& InOutGraphBuilder,
		const FSceneView& InView,
		const FDynamicMeshSelectableOverlayInputs& InOverlayInputs)
	{
		check(IsInRenderingThread());

		FDynamicMeshSelectableOverlayLayers OverlayLayers;
		FRDGBufferRef VertexPositionsPerTriangleCorner = RegisterDerivedBuffer(InOutGraphBuilder, InVertexPositionsPerTriangleCorner);
		if (VertexPositionsPerTriangleCorner == nullptr)
		{
			return OverlayLayers;
		}

		OverlayLayers.Add(CreateOverlayLayer(InOutGraphBuilder, InOverlayInputs, TEXT("DynamicMeshSelection.TriangleOverlayLayer")));

		AddDynamicMeshSelectableTriangleOverlayPass(
			InOutGraphBuilder, InView, InOverlayInputs, OverlayLayers.Last(),
			VertexPositionsPerTriangleCorner,
			bInSelectableFaceIndexIsTriangleIndex,
			bInSelectableFaceIndexIsTriangleIndex ? nullptr : InOutGraphBuilder.RegisterExternalBuffer(InSelectableFacePerTriangle));

		FRDGBufferRef VertexPositionPairPerWireframeLine = RegisterDerivedBuffer(InOutGraphBuilder, InVertexPositionPairPerWireframeLine);
		if (VertexPositionPairPerWireframeLine != nullptr && InVertexIDPairPerWireframeLine.IsValid()
			&& InSelectableFacePairPerWireframeLine.IsValid())
		{
			OverlayLayers.Add(CreateOverlayLayer(InOutGraphBuilder, InOverlayInputs, TEXT("DynamicMeshSelection.LineOverlayLayer")));
			AddDynamicMeshSelectableLineOverlayPass(
				InOutGraphBuilder, InView, InOverlayInputs, OverlayLayers.Last(),
				VertexPositionPairPerWireframeLine,
				InOutGraphBuilder.RegisterExternalBuffer(InVertexIDPairPerWireframeLine),
				bWireframeSelectableIndexIsLineIndex, InOutGraphBuilder.RegisterExternalBuffer(InSelectableFacePairPerWireframeLine), 2u,
				EDynamicMeshSelectableLineSelectionRule::AnySelectable,
				InOverlayInputs.bXRay ? CreateDynamicMeshSelectableXRayDepth(InOutGraphBuilder, InOverlayInputs) : nullptr);
		}
		return OverlayLayers;
	};
}

} // namespace DynamicMeshSelectablesLocals

using namespace DynamicMeshSelectablesLocals;

void FDynamicMeshSelectables::FMeshData::FRenderData::UploadTopology_RenderThread(
	FRDGBuilder& InOutGraphBuilder, TConstArrayView<uint32> InMeshVertexIDs)
{
	check(IsInRenderingThread());
	check(InMeshVertexIDs.Num() % 3 == 0);

	UploadBuffer(InOutGraphBuilder, InMeshVertexIDs, MeshIndexBuffer, TEXT("DynamicMeshSelectables.MeshIndexBuffer"));

	VertexPositionsPerTriangleCorner = MakeShared<FDynamicMeshSelectableDerivedBuffer, ESPMode::ThreadSafe>(
		PositionsPerVertexID, MakeDerivePositionsFunc(MeshIndexBuffer, TEXT("DynamicMeshSelectables.VertexPositionsPerTriangleCorner")));
}

void FDynamicMeshSelectables::FMeshData::FRenderData::UploadPositions_RenderThread(
	FRDGBuilder& InOutGraphBuilder, TConstArrayView<float> InPositions)
{
	check(IsInRenderingThread());

	PositionsPerVertexID->Buffer = InOutGraphBuilder.ConvertToExternalBuffer(
		UploadBuffer(InOutGraphBuilder, InPositions, TEXT("DynamicMeshSelectables.PositionsPerVertexID")));
	++PositionsPerVertexID->Version;
}

const TRefCountPtr<FRDGPooledBuffer>& FDynamicMeshSelectableDerivedBuffer::Derive_RenderThread(FRDGBuilder& InOutGraphBuilder)
{
	check(IsInRenderingThread());

	if (SourceVersion != Source->Version && Source->Buffer.IsValid())
	{
		Buffer = DeriveFunc(InOutGraphBuilder, InOutGraphBuilder.RegisterExternalBuffer(Source->Buffer));
		SourceVersion = Source->Version;
	}

	return Buffer;
}

uint32 FDynamicMeshSelectableModeData::AllocateSerial()
{
	check(IsInGameThread());

	static uint32 NextSerial = 1u;
	return NextSerial++;
}

void FDynamicMeshSelectableModeData::AppendSelectionIDs(int32 InSelectableIndex, TArray<uint64>& InOutSelectionIDs) const
{
	check(SelectionIDPerSelectable.IsValidIndex(InSelectableIndex));
	InOutSelectionIDs.Add(SelectionIDPerSelectable[InSelectableIndex].Encoded());

	if (OtherTriEdgeSelectionIDPerSelectable.IsValidIndex(InSelectableIndex) && OtherTriEdgeSelectionIDPerSelectable[InSelectableIndex].IsSet())
	{
		InOutSelectionIDs.Add(OtherTriEdgeSelectionIDPerSelectable[InSelectableIndex].GetValue().Encoded());
	}
}

FDynamicMeshSelectableBitMaskGPU::FDynamicMeshSelectableBitMaskGPU(const FDynamicMeshSelectableModeData& InModeData)
	: FDynamicMeshSelectableBitMaskGPU(FMath::Max(1, FMath::DivideAndRoundUp(InModeData.NumSelectables, 32)), InModeData.Serial)
{
}

FRDGBufferRef FDynamicMeshSelectableBitMaskGPU::AllocateForFill_RenderThread(FRDGBuilder& InOutGraphBuilder)
{
	check(Buffer.IsValid() == false);

	FRDGBufferDesc Desc = FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), NumWords());
	Desc.Usage |= EBufferUsageFlags::SourceCopy;
	FRDGBufferRef Allocated = InOutGraphBuilder.CreateBuffer(Desc, TEXT("DynamicMeshSelectables.SelectableBitMask"));

	Buffer = InOutGraphBuilder.ConvertToExternalBuffer(Allocated);

	return Allocated;
}

FRDGBufferRef FDynamicMeshSelectableBitMaskGPU::Register_RenderThread(FRDGBuilder& InOutGraphBuilder) const
{
	if (ensure(Buffer.IsValid()) == false)
	{
		return nullptr;
	}

	return InOutGraphBuilder.RegisterExternalBuffer(Buffer);
}

FRDGBufferRef FDynamicMeshSelectableSoftWeightsGPU::AllocateForFill_RenderThread(FRDGBuilder& InOutGraphBuilder)
{
	check(Buffer.IsValid() == false);

	FRDGBufferRef Allocated = InOutGraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateStructuredDesc(sizeof(float), FMath::Max(1, MaxVertexID)),
		TEXT("DynamicMeshSelectables.SoftWeightPerVertexID"));

	Buffer = InOutGraphBuilder.ConvertToExternalBuffer(Allocated);

	return Allocated;
}

FRDGBufferRef FDynamicMeshSelectableSoftWeightsGPU::Register_RenderThread(FRDGBuilder& InOutGraphBuilder) const
{
	if (ensure(Buffer.IsValid()) == false)
	{
		return nullptr;
	}

	return InOutGraphBuilder.RegisterExternalBuffer(Buffer);
}

bool FDynamicMeshSelectables::IsGPUSupported()
{
	return GUsingNullRHI == false && GMaxRHIFeatureLevel >= ERHIFeatureLevel::ES3_1;
}

bool FDynamicMeshSelectables::IsModeSupported(const FSelectionMode& InMode)
{
	return (InMode.TopologyType == EGeometryTopologyType::Triangle || InMode.TopologyType == EGeometryTopologyType::Polygroup)
		&& (InMode.ElementType == EGeometryElementType::Vertex || InMode.ElementType == EGeometryElementType::Edge
			|| InMode.ElementType == EGeometryElementType::Face);
}

bool FDynamicMeshSelectables::IsSelectionSystemRelevantChange(const FDynamicMeshChangeInfo& InChangeInfo)
{
	if (InChangeInfo.Type != EDynamicMeshChangeType::AttributeEdit || InChangeInfo.Flags == EDynamicMeshAttributeChangeFlags::Unknown)
	{
		return true;
	}

	constexpr EDynamicMeshAttributeChangeFlags IrrelevantFlags =
		EDynamicMeshAttributeChangeFlags::NormalsTangents | EDynamicMeshAttributeChangeFlags::VertexColors | EDynamicMeshAttributeChangeFlags::UVs;
	return EnumHasAnyFlags(InChangeInfo.Flags, ~IrrelevantFlags);
}

bool FDynamicMeshSelectables::IsDeformationOnlyChange(const FDynamicMeshChangeInfo& InChangeInfo)
{
	return InChangeInfo.Type == EDynamicMeshChangeType::MeshVertexChange
		|| InChangeInfo.Type == EDynamicMeshChangeType::DeformationEdit;
}

FDynamicMeshSelectables::FDynamicMeshSelectables(
	TUniqueFunction<const FDynamicMesh3*()> InGetMeshFunc,
	TUniqueFunction<const FGroupTopology*()> InGetGroupTopologyFunc)
	: GetMeshFunc(MoveTemp(InGetMeshFunc))
	, GetGroupTopologyFunc(MoveTemp(InGetGroupTopologyFunc))
{
}

void FDynamicMeshSelectables::HandleMeshChanged(const FDynamicMeshChangeInfo& InChangeInfo)
{
	check(IsInGameThread());

	if (IsSelectionSystemRelevantChange(InChangeInfo) == false)
	{
		return;
	}

	if (IsDeformationOnlyChange(InChangeInfo))
	{
		UploadPositions();
	}
	else
	{
		MeshData = FMeshData();
	}

	Changed.Broadcast(InChangeInfo, *this);
}

void FDynamicMeshSelectables::UploadPositions()
{
	check(IsInGameThread());

	if (MeshData.RenderData.IsValid() == false)
	{
		return;
	}

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadPositions)(
		[MeshRenderData = MeshData.RenderData, Positions = BuildPositionPerVertexID()](FRHICommandListImmediate& InOutCommandList)
		{
			FRDGBuilder GraphBuilder(InOutCommandList);
			MeshRenderData->UploadPositions_RenderThread(GraphBuilder, MakeConstArrayView(Positions));
			GraphBuilder.Execute();
		});
}

FDynamicMeshSelectableBitMaskGPURef FDynamicMeshSelectables::MakeMask(const FGeometrySelection& InSelection)
{
	check(IsInGameThread());

	const FSelectionMode Mode(InSelection);
	const FDynamicMeshSelectableModeData& ModeData = GetOrBuildModeData(Mode);
	const FDynamicMesh3* Mesh = GetMeshFunc();

	FDynamicMeshSelectableBitMaskGPURef Mask =
		MakeShared<FDynamicMeshSelectableBitMaskGPU, ESPMode::ThreadSafe>(ModeData);

	TArray<uint32> Words;
	Words.Init(0u, Mask->NumWords());

	for (const uint64 Encoded : InSelection.Selection)
	{
		const int32 SelectableIndex = MeshData.ConvertGeoSelectionIDToSelectable(Mode, FGeoSelectionID(Encoded), Mesh);
		if (SelectableIndex >= 0 && SelectableIndex < ModeData.NumSelectables)
		{
			Words[SelectableIndex >> 5] |= 1u << (SelectableIndex & 31);
		}
	}

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadMask)(
		[Mask, Words = MoveTemp(Words)](FRHICommandListImmediate& InOutRHICmdList)
		{
			FRDGBuilder GraphBuilder(InOutRHICmdList);
			FRDGBufferRef Buffer = Mask->AllocateForFill_RenderThread(GraphBuilder);
			GraphBuilder.QueueBufferUpload(Buffer, MakeConstArrayView(Words));
			GraphBuilder.Execute();
		});

	return Mask;
}

int32 FDynamicMeshSelectables::FindSelectableIndex(const FSelectionMode& InMode, FGeoSelectionID InSelectionID)
{
	check(IsInGameThread());

	GetOrBuildModeData(InMode);
	return MeshData.ConvertGeoSelectionIDToSelectable(InMode, InSelectionID, GetMeshFunc());
}

int32 FDynamicMeshSelectables::FindTriangleID(uint32 InTriangleIndex) const
{
	check(IsInGameThread());

	return MeshData.TriangleIDPerTriangleIndex.IsValidIndex((int32)InTriangleIndex)
		? MeshData.TriangleIDPerTriangleIndex[(int32)InTriangleIndex]
		: INDEX_NONE;
}

FDynamicMeshSelectableSoftWeightsGPURef FDynamicMeshSelectables::MakeSoftWeights(const FGeometrySelection& InSelection)
{
	check(IsInGameThread());

	const FDynamicMesh3* Mesh = GetMeshFunc();
	check(Mesh != nullptr);

	TArray<float> Weights;
	Weights.Init(0.0f, FMath::Max(1, Mesh->MaxVertexID()));

	for (const TPair<uint64, double>& SoftSelectedVertex : InSelection.SoftSelectedVertices)
	{
		const int32 VertexID = static_cast<int32>(FGeoSelectionID(SoftSelectedVertex.Key).GeometryID);
		if (Weights.IsValidIndex(VertexID))
		{
			Weights[VertexID] = static_cast<float>(SoftSelectedVertex.Value);
		}
	}

	auto SetSelectedVertexWeight = [&Weights](uint64 InVertexID, const FVector3d&)
	{
		if (Weights.IsValidIndex(static_cast<int32>(InVertexID)))
		{
			Weights[static_cast<int32>(InVertexID)] = 1.0f;
		}
	};

	if (InSelection.TopologyType == EGeometryTopologyType::Polygroup)
	{
		const FGroupTopology* Topology = GetGroupTopologyFunc();
		check(Topology != nullptr);

		EnumeratePolygroupSelectionVertices(InSelection, *Mesh, Topology, FTransform::Identity, SetSelectedVertexWeight);

		for (const FGroupTopology::FGroupEdge& GroupEdge : Topology->Edges)
		{
			const TArray<int32>& SpanVertices = GroupEdge.Span.Vertices;
			const int32 NumSpanVertices = SpanVertices.Num();
			if (NumSpanVertices < 3
				|| Weights.IsValidIndex(SpanVertices[0]) == false
				|| Weights.IsValidIndex(SpanVertices[NumSpanVertices - 1]) == false)
			{
				continue;
			}

			const float WeightA = Weights[SpanVertices[0]];
			const float WeightB = Weights[SpanVertices[NumSpanVertices - 1]];
			if (WeightA <= 0.0f && WeightB <= 0.0f)
			{
				continue;
			}

			const FSegment3d Chord(Mesh->GetVertex(SpanVertices[0]), Mesh->GetVertex(SpanVertices[NumSpanVertices - 1]));
			const bool bDegenerateChord = Chord.Extent <= UE_DOUBLE_KINDA_SMALL_NUMBER;
			const float DegenerateChordWeight = FMath::Max(WeightA, WeightB);
			for (int32 SpanIndex = 1; SpanIndex < NumSpanVertices - 1; ++SpanIndex)
			{
				const int32 VertexID = SpanVertices[SpanIndex];
				if (Weights.IsValidIndex(VertexID))
				{
					const float SpanWeight = bDegenerateChord
						? DegenerateChordWeight
						: FMath::Lerp(WeightA, WeightB, static_cast<float>(Chord.ProjectUnitRange(Mesh->GetVertex(VertexID))));
					Weights[VertexID] = FMath::Max(Weights[VertexID], SpanWeight);
				}
			}
		}
	}
	else
	{
		EnumerateTriangleSelectionVertices(InSelection, *Mesh, nullptr, SetSelectedVertexWeight);
	}

	FDynamicMeshSelectableSoftWeightsGPURef SoftWeights =
		MakeShared<FDynamicMeshSelectableSoftWeightsGPU, ESPMode::ThreadSafe>(Mesh->MaxVertexID());

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadSoftWeights)(
		[SoftWeights, Weights = MoveTemp(Weights)](FRHICommandListImmediate& InOutRHICmdList)
		{
			FRDGBuilder GraphBuilder(InOutRHICmdList);
			FRDGBufferRef Buffer = SoftWeights->AllocateForFill_RenderThread(GraphBuilder);
			GraphBuilder.QueueBufferUpload(Buffer, MakeConstArrayView(Weights));
			GraphBuilder.Execute();
		});

	return SoftWeights;
}

FDynamicMeshSelectables::FMeshData::FRenderDataRef FDynamicMeshSelectables::GetOrBuildMeshRenderData()
{
	if (MeshData.RenderData.IsValid())
	{
		return MeshData.RenderData.ToSharedRef();
	}

	TArray<uint32> VertexIDs;
	const FDynamicMesh3* Mesh = GetMeshFunc();
	if (Mesh != nullptr)
	{
		VertexIDs.Reserve(Mesh->TriangleCount() * 3);
		MeshData.TriangleIDPerTriangleIndex.Reset(Mesh->TriangleCount());
		for (int32 TriangleID : Mesh->TriangleIndicesItr())
		{
			MeshData.TriangleIDPerTriangleIndex.Add(TriangleID);
			const FIndex3i Triangle = Mesh->GetTriangle(TriangleID);
			VertexIDs.Add((uint32)Triangle.A);
			VertexIDs.Add((uint32)Triangle.B);
			VertexIDs.Add((uint32)Triangle.C);
		}
	}

	FMeshData::FRenderDataRef Created =
		MakeShared<FMeshData::FRenderData, ESPMode::ThreadSafe>();

	MeshData.RenderData = Created;

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadMeshData)(
		[Created, VertexIDs = MoveTemp(VertexIDs), Positions = BuildPositionPerVertexID()](
			FRHICommandListImmediate& InOutCommandList)
		{
			FRDGBuilder GraphBuilder(InOutCommandList);
			Created->UploadTopology_RenderThread(GraphBuilder, MakeConstArrayView(VertexIDs));
			Created->UploadPositions_RenderThread(GraphBuilder, MakeConstArrayView(Positions));
			GraphBuilder.Execute();
		});

	return Created;
}

const FDynamicMeshSelectableModeData& FDynamicMeshSelectables::GetOrBuildModeData(const FSelectionMode& InMode)
{
	check(IsInGameThread());
	checkf(IsModeSupported(InMode), TEXT("Check IsModeSupported before requesting mode data"));

	if (const TUniquePtr<FDynamicMeshSelectableModeData>* Existing = MeshData.ModeDatas.Find(InMode))
	{
		return **Existing;
	}

	const FDynamicMesh3* Mesh = GetMeshFunc();
	check(Mesh != nullptr);

	TUniquePtr<FDynamicMeshSelectableModeData> ModeData;

	if (InMode.TopologyType == EGeometryTopologyType::Triangle)
	{
		switch (InMode.ElementType)
		{
		case EGeometryElementType::Vertex:
			ModeData = BuildTriangleVertexModeData(*Mesh);
			break;
		case EGeometryElementType::Edge:
			ModeData = BuildTriangleEdgeModeData(*Mesh);
			break;
		case EGeometryElementType::Face:
			ModeData = BuildTriangleFaceModeData(*Mesh);
			break;
		default:
			checkNoEntry();
			break;
		}
	}
	else
	{
		const FGroupTopology* Topology = GetGroupTopologyFunc();
		check(Topology != nullptr && Topology->GetMesh() == Mesh);

		switch (InMode.ElementType)
		{
		case EGeometryElementType::Vertex:
			ModeData = BuildPolygroupVertexModeData(*Mesh, *Topology);
			break;
		case EGeometryElementType::Edge:
			ModeData = BuildPolygroupEdgeModeData(*Mesh, *Topology);
			break;
		case EGeometryElementType::Face:
			ModeData = BuildPolygroupFaceModeData(*Mesh, *Topology);
			break;
		default:
			checkNoEntry();
			break;
		}
	}

	return *MeshData.ModeDatas.Add(InMode, MoveTemp(ModeData));
}

TArray<float> FDynamicMeshSelectables::BuildPositionPerVertexID() const
{
	TArray<float> Positions;
	const FDynamicMesh3* Mesh = GetMeshFunc();
	if (Mesh == nullptr)
	{
		Positions.SetNumZeroed(3);

		return Positions;
	}

	Positions.SetNumZeroed(FMath::Max(1, Mesh->MaxVertexID()) * 3);

	for (int32 VertexID : Mesh->VertexIndicesItr())
	{
		const FVector3d Position = Mesh->GetVertex(VertexID);
		Positions[VertexID * 3 + 0] = (float)Position.X;
		Positions[VertexID * 3 + 1] = (float)Position.Y;
		Positions[VertexID * 3 + 2] = (float)Position.Z;
	}

	return Positions;
}

int32 FDynamicMeshSelectables::FMeshData::ConvertGeoSelectionIDToSelectable(
	const FSelectionMode& InMode, FGeoSelectionID InSelectionIdentifier, const FDynamicMesh3* InMesh) const
{
	check(IsInGameThread());

	if (InMode.TopologyType == EGeometryTopologyType::Triangle)
	{
		const int32 GeometryIdentifier = static_cast<int32>(InSelectionIdentifier.GeometryID);
		switch (InMode.ElementType)
		{
		case EGeometryElementType::Vertex:
			return SelectableVertexPerMeshID.IsValidIndex(GeometryIdentifier)
				? SelectableVertexPerMeshID[GeometryIdentifier]
				: INDEX_NONE;
		case EGeometryElementType::Edge:
		{
			const FMeshTriEdgeID TriangleEdgeIdentifier(InSelectionIdentifier.GeometryID);
			if (InMesh == nullptr || InMesh->IsTriangle(TriangleEdgeIdentifier.TriangleID) == false
				|| TriangleEdgeIdentifier.TriEdgeIndex >= 3)
			{
				return INDEX_NONE;
			}

			const int32 MeshEdgeIdentifier = InMesh->GetTriEdge(
				TriangleEdgeIdentifier.TriangleID, TriangleEdgeIdentifier.TriEdgeIndex);
			return SelectableEdgePerMeshID.IsValidIndex(MeshEdgeIdentifier)
				? SelectableEdgePerMeshID[MeshEdgeIdentifier]
				: INDEX_NONE;
		}
		case EGeometryElementType::Face:
			return SelectableFacePerMeshID.IsValidIndex(GeometryIdentifier)
				? SelectableFacePerMeshID[GeometryIdentifier]
				: INDEX_NONE;
		default:
			break;
		}
	}
	else if (InMode.TopologyType == EGeometryTopologyType::Polygroup)
	{
		const int32 TopologyIdentifier = static_cast<int32>(InSelectionIdentifier.TopologyID);
		switch (InMode.ElementType)
		{
		case EGeometryElementType::Vertex:
		case EGeometryElementType::Edge:
		{
			const TUniquePtr<FDynamicMeshSelectableModeData>* ModeData = ModeDatas.Find(InMode);
			const int32 NumSelectables = ModeData != nullptr ? (*ModeData)->NumSelectables : 0;
			return TopologyIdentifier >= 0 && TopologyIdentifier < NumSelectables ? TopologyIdentifier : INDEX_NONE;
		}
		case EGeometryElementType::Face:
		{
			const int32* SelectableIndex = GroupIDToSelectable.Find(TopologyIdentifier);
			return SelectableIndex != nullptr ? *SelectableIndex : INDEX_NONE;
		}
		default:
			break;
		}
	}

	return INDEX_NONE;
}

TUniquePtr<FDynamicMeshSelectableModeData> FDynamicMeshSelectables::BuildTriangleVertexModeData(const FDynamicMesh3& InMesh)
{
	GetOrBuildModeData(FSelectionMode(EGeometryTopologyType::Triangle, EGeometryElementType::Edge));
	FMeshData::FRenderDataRef MeshRenderData = GetOrBuildMeshRenderData();

	TUniquePtr<FDynamicMeshSelectableModeData> ModeData = MakeUnique<FDynamicMeshSelectableModeData>(InMesh.VertexCount());

	TArray<uint32> MeshVertexIDs;
	MeshVertexIDs.Reserve(ModeData->NumSelectables);

	TArray<int32>& SelectablePerMeshID = MeshData.SelectableVertexPerMeshID;
	SelectablePerMeshID.Init(INDEX_NONE, InMesh.MaxVertexID());
	ModeData->SelectionIDPerSelectable.Reserve(ModeData->NumSelectables);

	for (int32 VertexID : InMesh.VertexIndicesItr())
	{
		SelectablePerMeshID[VertexID] = MeshVertexIDs.Num();
		MeshVertexIDs.Add((uint32)VertexID);
		ModeData->SelectionIDPerSelectable.Add(FGeoSelectionID::MeshVertex(VertexID));
	}

	TArray<uint32> SelectableVertexPairPerEdge;
	SelectableVertexPairPerEdge.Reserve(InMesh.EdgeCount() * FDynamicMeshSelectableLineOverlayVS::NumVerticesPerLine);

	for (int32 EdgeID : InMesh.EdgeIndicesItr())
	{
		const FIndex2i EdgeVertices = InMesh.GetEdgeV(EdgeID);
		SelectableVertexPairPerEdge.Add(ToSelectableIndexOrNone(SelectablePerMeshID, EdgeVertices.A));
		SelectableVertexPairPerEdge.Add(ToSelectableIndexOrNone(SelectablePerMeshID, EdgeVertices.B));
	}

	TArray<uint32> SelectableVertexPerTriangleCorner;
	SelectableVertexPerTriangleCorner.Reserve(InMesh.TriangleCount() * NumCornersPerTriangle);

	for (int32 TriangleID : InMesh.TriangleIndicesItr())
	{
		const FIndex3i Triangle = InMesh.GetTriangle(TriangleID);
		SelectableVertexPerTriangleCorner.Add(ToSelectableIndexOrNone(SelectablePerMeshID, Triangle.A));
		SelectableVertexPerTriangleCorner.Add(ToSelectableIndexOrNone(SelectablePerMeshID, Triangle.B));
		SelectableVertexPerTriangleCorner.Add(ToSelectableIndexOrNone(SelectablePerMeshID, Triangle.C));
	}

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadMappings)(
		[MeshRenderData, ModeRenderData = ModeData->RenderData,
			MeshVertexIDs = MoveTemp(MeshVertexIDs),
			SelectableVertexPairPerEdge = MoveTemp(SelectableVertexPairPerEdge),
			SelectableVertexPerTriangleCorner = MoveTemp(SelectableVertexPerTriangleCorner)](FRHICommandListImmediate& InOutCommandList)
		{
			FRDGBuilder GraphBuilder(InOutCommandList);

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(MeshVertexIDs),
				MeshRenderData->VertexIDPerSelectableVertex, TEXT("DynamicMeshSelectables.VertexIDPerSelectableVertex"));

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectableVertexPairPerEdge),
				MeshRenderData->SelectableVertexPairPerSelectableEdge, TEXT("DynamicMeshSelectables.SelectableVertexPairPerSelectableEdge"));

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectableVertexPerTriangleCorner),
				MeshRenderData->SelectableVertexPerTriangleCorner, TEXT("DynamicMeshSelectables.SelectableVertexPerTriangleCorner"));

			GraphBuilder.Execute();

			MeshRenderData->VertexPositionsPerSelectableVertex = MakeShared<FDynamicMeshSelectableDerivedBuffer, ESPMode::ThreadSafe>(
				MeshRenderData->PositionsPerVertexID,
				MakeDerivePositionsFunc(MeshRenderData->VertexIDPerSelectableVertex, TEXT("DynamicMeshSelectables.VertexPositionsPerSelectableVertex")));

			ModeRenderData->DeriveVisibilityPositionsFunc = MakeDeriveVisibilityPositionsFunc(
				MeshRenderData->VertexPositionsPerTriangleCorner.ToSharedRef(),
				MeshRenderData->VertexPositionsPerSelectableVertex, nullptr);

			ModeRenderData->AddFrontFacingPassesFunc = MakeVertexModeFrontFacingPassesFunc(
				ModeRenderData->NumSelectables,
				MeshRenderData->SelectableVertexPerTriangleCorner,
				MeshRenderData->SelectableEdgePerTriangleEdge,
				MeshRenderData->NumSelectableEdges);

			ModeRenderData->AddSelectableRegionTestPassesFunc = MakeVertexModeRegionTestPassesFunc();

			ModeRenderData->AddOverlayPassesFunc = MakeVertexModeOverlayPassesFunc(
				ModeRenderData->NumSelectables,
				MeshRenderData->VertexPositionsPerSelectableVertex.ToSharedRef(),
				MeshRenderData->VertexPositionsPerSelectableEdge,
				MeshRenderData->VertexIDPairPerSelectableEdge,
				MeshRenderData->SelectableVertexPairPerSelectableEdge);
		});

	return ModeData;
}

TUniquePtr<FDynamicMeshSelectableModeData> FDynamicMeshSelectables::BuildTriangleEdgeModeData(const FDynamicMesh3& InMesh)
{
	FMeshData::FRenderDataRef MeshRenderData = GetOrBuildMeshRenderData();

	TUniquePtr<FDynamicMeshSelectableModeData> ModeData = MakeUnique<FDynamicMeshSelectableModeData>(InMesh.EdgeCount());

	TArray<uint32> MeshVertexIDs;
	MeshVertexIDs.Reserve(ModeData->NumSelectables * FDynamicMeshSelectableLineOverlayVS::NumVerticesPerLine);

	TArray<int32>& SelectablePerMeshID = MeshData.SelectableEdgePerMeshID;
	SelectablePerMeshID.Init(INDEX_NONE, InMesh.MaxEdgeID());
	ModeData->SelectionIDPerSelectable.Reserve(ModeData->NumSelectables);
	ModeData->OtherTriEdgeSelectionIDPerSelectable.Reserve(ModeData->NumSelectables);

	int32 NumSelectableEdges = 0;
	for (int32 EdgeID : InMesh.EdgeIndicesItr())
	{
		const FIndex2i EdgeVertices = InMesh.GetEdgeV(EdgeID);
		MeshVertexIDs.Add((uint32)EdgeVertices.A);
		MeshVertexIDs.Add((uint32)EdgeVertices.B);
		SelectablePerMeshID[EdgeID] = NumSelectableEdges++;

		const FMeshTriEdgeID TriEdgeID = InMesh.GetTriEdgeIDFromEdgeID(EdgeID);
		ModeData->SelectionIDPerSelectable.Add(FGeoSelectionID::MeshEdge(TriEdgeID));

		TOptional<FGeoSelectionID> OtherTriEdgeSelectionID;
		InMesh.EnumerateTriEdgeIDsFromEdgeID(EdgeID, [&TriEdgeID, &OtherTriEdgeSelectionID](const FMeshTriEdgeID InOtherTriEdgeID)
		{
			if (InOtherTriEdgeID.TriangleID != TriEdgeID.TriangleID)
			{
				OtherTriEdgeSelectionID = FGeoSelectionID::MeshEdge(InOtherTriEdgeID);
			}
		});
		ModeData->OtherTriEdgeSelectionIDPerSelectable.Add(OtherTriEdgeSelectionID);
	}

	TArray<uint32> SelectableEdgePerTriangleEdge;
	SelectableEdgePerTriangleEdge.Reserve(InMesh.TriangleCount() * NumEdgesPerTriangle);

	for (int32 TriangleID : InMesh.TriangleIndicesItr())
	{
		const FIndex3i TriangleEdges = InMesh.GetTriEdges(TriangleID);
		SelectableEdgePerTriangleEdge.Add(ToSelectableIndexOrNone(SelectablePerMeshID, TriangleEdges.A));
		SelectableEdgePerTriangleEdge.Add(ToSelectableIndexOrNone(SelectablePerMeshID, TriangleEdges.B));
		SelectableEdgePerTriangleEdge.Add(ToSelectableIndexOrNone(SelectablePerMeshID, TriangleEdges.C));
	}

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadMappings)(
		[MeshRenderData, ModeRenderData = ModeData->RenderData, NumSelectableEdges,
			MeshVertexIDs = MoveTemp(MeshVertexIDs),
			SelectableEdgePerTriangleEdge = MoveTemp(SelectableEdgePerTriangleEdge)](FRHICommandListImmediate& InOutCommandList)
		{
			FRDGBuilder GraphBuilder(InOutCommandList);

			MeshRenderData->NumSelectableEdges = (uint32)NumSelectableEdges;
			UploadBuffer(
				GraphBuilder, MakeConstArrayView(MeshVertexIDs),
				MeshRenderData->VertexIDPairPerSelectableEdge, TEXT("DynamicMeshSelectables.VertexIDPairPerSelectableEdge"));

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectableEdgePerTriangleEdge),
				MeshRenderData->SelectableEdgePerTriangleEdge, TEXT("DynamicMeshSelectables.SelectableEdgePerTriangleEdge"));

			GraphBuilder.Execute();

			MeshRenderData->VertexPositionsPerSelectableEdge = MakeShared<FDynamicMeshSelectableDerivedBuffer, ESPMode::ThreadSafe>(
				MeshRenderData->PositionsPerVertexID,
				MakeDerivePositionsFunc(MeshRenderData->VertexIDPairPerSelectableEdge, TEXT("DynamicMeshSelectables.VertexPositionsPerSelectableEdge")));

			ModeRenderData->DeriveVisibilityPositionsFunc = MakeDeriveVisibilityPositionsFunc(
				MeshRenderData->VertexPositionsPerTriangleCorner.ToSharedRef(),
				nullptr, MeshRenderData->VertexPositionsPerSelectableEdge);

			ModeRenderData->AddFrontFacingPassesFunc = MakeEdgeModeFrontFacingPassesFunc(
				MeshRenderData->SelectableEdgePerTriangleEdge, MeshRenderData->NumSelectableEdges);

			constexpr bool bSelectableIndexIsLineIndex = true;
			ModeRenderData->AddSelectableRegionTestPassesFunc = MakeEdgeModeRegionTestPassesFunc(bSelectableIndexIsLineIndex, nullptr);

			ModeRenderData->AddOverlayPassesFunc = MakeEdgeModeOverlayPassesFunc(
				MeshRenderData->VertexPositionsPerSelectableEdge.ToSharedRef(),
				MeshRenderData->VertexIDPairPerSelectableEdge,
				bSelectableIndexIsLineIndex, nullptr);
		});

	return ModeData;
}

TUniquePtr<FDynamicMeshSelectableModeData> FDynamicMeshSelectables::BuildTriangleFaceModeData(const FDynamicMesh3& InMesh)
{
	GetOrBuildModeData(FSelectionMode(EGeometryTopologyType::Triangle, EGeometryElementType::Edge));
	FMeshData::FRenderDataRef MeshRenderData = GetOrBuildMeshRenderData();

	TUniquePtr<FDynamicMeshSelectableModeData> ModeData = MakeUnique<FDynamicMeshSelectableModeData>(InMesh.TriangleCount());

	TArray<int32>& SelectablePerMeshID = MeshData.SelectableFacePerMeshID;
	SelectablePerMeshID.Init(INDEX_NONE, InMesh.MaxTriangleID());
	ModeData->SelectionIDPerSelectable.Reserve(ModeData->NumSelectables);

	int32 NumTriangles = 0;
	for (int32 TriangleID : InMesh.TriangleIndicesItr())
	{
		SelectablePerMeshID[TriangleID] = NumTriangles++;
		ModeData->SelectionIDPerSelectable.Add(FGeoSelectionID::MeshTriangle(TriangleID));
	}

	TArray<uint32> SelectableFacePairPerEdge;
	SelectableFacePairPerEdge.Reserve(InMesh.EdgeCount() * FDynamicMeshSelectableLineOverlayVS::NumVerticesPerLine);

	for (int32 EdgeID : InMesh.EdgeIndicesItr())
	{
		const FIndex2i EdgeTriangles = InMesh.GetEdgeT(EdgeID);
		SelectableFacePairPerEdge.Add(ToSelectableIndexOrNone(SelectablePerMeshID, EdgeTriangles.A));
		SelectableFacePairPerEdge.Add(ToSelectableIndexOrNone(SelectablePerMeshID, EdgeTriangles.B));
	}

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadMappings)(
		[MeshRenderData, ModeRenderData = ModeData->RenderData,
			SelectableFacePairPerEdge = MoveTemp(SelectableFacePairPerEdge)](FRHICommandListImmediate& InOutCommandList)
		{
			FRDGBuilder GraphBuilder(InOutCommandList);

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectableFacePairPerEdge),
				MeshRenderData->SelectableFacePairPerSelectableEdge, TEXT("DynamicMeshSelectables.SelectableFacePairPerSelectableEdge"));

			GraphBuilder.Execute();

			ModeRenderData->DeriveVisibilityPositionsFunc = MakeDeriveVisibilityPositionsFunc(
				MeshRenderData->VertexPositionsPerTriangleCorner.ToSharedRef(), nullptr, nullptr);

			constexpr bool bSelectableFaceIndexIsTriangleIndex = true;
			ModeRenderData->AddFrontFacingPassesFunc = MakeFaceModeFrontFacingPassesFunc(
				ModeRenderData->NumSelectables,
				bSelectableFaceIndexIsTriangleIndex, nullptr,
				MeshRenderData->SelectableEdgePerTriangleEdge,
				MeshRenderData->NumSelectableEdges);

			ModeRenderData->AddSelectableRegionTestPassesFunc = MakeFaceModeRegionTestPassesFunc(bSelectableFaceIndexIsTriangleIndex, nullptr);

			ModeRenderData->AddOverlayPassesFunc = MakeFaceModeOverlayPassesFunc(
				MeshRenderData->VertexPositionsPerTriangleCorner.ToSharedRef(),
				bSelectableFaceIndexIsTriangleIndex, nullptr,
				MeshRenderData->VertexPositionsPerSelectableEdge,
				MeshRenderData->VertexIDPairPerSelectableEdge,
				MeshRenderData->SelectableFacePairPerSelectableEdge);
		});

	return ModeData;
}

TUniquePtr<FDynamicMeshSelectableModeData> FDynamicMeshSelectables::BuildPolygroupVertexModeData(
	const FDynamicMesh3& InMesh, const FGroupTopology& InTopology)
{
	GetOrBuildModeData(FSelectionMode(EGeometryTopologyType::Polygroup, EGeometryElementType::Edge));
	FMeshData::FRenderDataRef MeshRenderData = GetOrBuildMeshRenderData();

	TUniquePtr<FDynamicMeshSelectableModeData> ModeData = MakeUnique<FDynamicMeshSelectableModeData>(InTopology.Corners.Num());

	TArray<uint32> MeshVertexIDs;
	MeshVertexIDs.Reserve(ModeData->NumSelectables);
	ModeData->SelectionIDPerSelectable.Reserve(ModeData->NumSelectables);

	for (int32 CornerID = 0; CornerID < InTopology.Corners.Num(); ++CornerID)
	{
		const int32 VertexID = InTopology.Corners[CornerID].VertexID;
		MeshVertexIDs.Add((uint32)VertexID);
		ModeData->SelectionIDPerSelectable.Add(FGeoSelectionID((uint32)VertexID, (uint32)CornerID));
	}

	TArray<uint32> SelectablePolygroupCornerPairPerSegment;

	for (const FGroupTopology::FGroupEdge& GroupEdge : InTopology.Edges)
	{
		const uint32 SelectableCornerA = ToSelectableIndexOrNone(GroupEdge.EndpointCorners.A, InTopology.Corners.Num());
		const uint32 SelectableCornerB = ToSelectableIndexOrNone(GroupEdge.EndpointCorners.B, InTopology.Corners.Num());
		for (int32 SegmentIndex = 0; SegmentIndex < GroupEdge.Span.Edges.Num(); ++SegmentIndex)
		{
			SelectablePolygroupCornerPairPerSegment.Add(SelectableCornerA);
			SelectablePolygroupCornerPairPerSegment.Add(SelectableCornerB);
		}
	}

	TArray<uint32> SelectablePolygroupCornerPerTriangleCorner;
	SelectablePolygroupCornerPerTriangleCorner.Reserve(InMesh.TriangleCount() * NumCornersPerTriangle);

	for (int32 TriangleID : InMesh.TriangleIndicesItr())
	{
		const FIndex3i Triangle = InMesh.GetTriangle(TriangleID);
		SelectablePolygroupCornerPerTriangleCorner.Add(ToSelectableIndexOrNone(InTopology.GetCornerIDFromVertexID(Triangle.A), InTopology.Corners.Num()));
		SelectablePolygroupCornerPerTriangleCorner.Add(ToSelectableIndexOrNone(InTopology.GetCornerIDFromVertexID(Triangle.B), InTopology.Corners.Num()));
		SelectablePolygroupCornerPerTriangleCorner.Add(ToSelectableIndexOrNone(InTopology.GetCornerIDFromVertexID(Triangle.C), InTopology.Corners.Num()));
	}

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadMappings)(
		[MeshRenderData, ModeRenderData = ModeData->RenderData,
			MeshVertexIDs = MoveTemp(MeshVertexIDs),
			SelectablePolygroupCornerPairPerSegment = MoveTemp(SelectablePolygroupCornerPairPerSegment),
			SelectablePolygroupCornerPerTriangleCorner = MoveTemp(SelectablePolygroupCornerPerTriangleCorner)](FRHICommandListImmediate& InOutCommandList)
		{
			FRDGBuilder GraphBuilder(InOutCommandList);

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(MeshVertexIDs),
				MeshRenderData->VertexIDPerSelectablePolygroupCorner, TEXT("DynamicMeshSelectables.VertexIDPerSelectablePolygroupCorner"));

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectablePolygroupCornerPairPerSegment),
				MeshRenderData->SelectablePolygroupCornerPairPerPolygroupEdgeSegment,
				TEXT("DynamicMeshSelectables.SelectablePolygroupCornerPairPerPolygroupEdgeSegment"));

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectablePolygroupCornerPerTriangleCorner),
				MeshRenderData->SelectablePolygroupCornerPerTriangleCorner,
				TEXT("DynamicMeshSelectables.SelectablePolygroupCornerPerTriangleCorner"));

			GraphBuilder.Execute();

			MeshRenderData->VertexPositionsPerSelectablePolygroupCorner = MakeShared<FDynamicMeshSelectableDerivedBuffer, ESPMode::ThreadSafe>(
				MeshRenderData->PositionsPerVertexID,
				MakeDerivePositionsFunc(MeshRenderData->VertexIDPerSelectablePolygroupCorner, TEXT("DynamicMeshSelectables.VertexPositionsPerSelectablePolygroupCorner")));

			ModeRenderData->DeriveVisibilityPositionsFunc = MakeDeriveVisibilityPositionsFunc(
				MeshRenderData->VertexPositionsPerTriangleCorner.ToSharedRef(),
				MeshRenderData->VertexPositionsPerSelectablePolygroupCorner, nullptr);

			ModeRenderData->AddFrontFacingPassesFunc = MakeVertexModeFrontFacingPassesFunc(
				ModeRenderData->NumSelectables,
				MeshRenderData->SelectablePolygroupCornerPerTriangleCorner,
				MeshRenderData->PolygroupEdgeSegmentPerTriangleEdge,
				MeshRenderData->NumPolygroupEdgeSegments);

			ModeRenderData->AddSelectableRegionTestPassesFunc = MakeVertexModeRegionTestPassesFunc();

			ModeRenderData->AddOverlayPassesFunc = MakeVertexModeOverlayPassesFunc(
				ModeRenderData->NumSelectables,
				MeshRenderData->VertexPositionsPerSelectablePolygroupCorner.ToSharedRef(),
				MeshRenderData->VertexPositionsPerPolygroupEdgeSegment,
				MeshRenderData->VertexIDPairPerPolygroupEdgeSegment,
				MeshRenderData->SelectablePolygroupCornerPairPerPolygroupEdgeSegment);
		});

	return ModeData;
}

TUniquePtr<FDynamicMeshSelectableModeData> FDynamicMeshSelectables::BuildPolygroupEdgeModeData(
	const FDynamicMesh3& InMesh, const FGroupTopology& InTopology)
{
	FMeshData::FRenderDataRef MeshRenderData = GetOrBuildMeshRenderData();

	TUniquePtr<FDynamicMeshSelectableModeData> ModeData = MakeUnique<FDynamicMeshSelectableModeData>(InTopology.Edges.Num());

	TArray<uint32> MeshVertexIDs;

	TArray<uint32> SelectablePolygroupEdgePerSegment;

	TArray<int32> PolygroupEdgeSegmentPerMeshID;
	PolygroupEdgeSegmentPerMeshID.Init(INDEX_NONE, InMesh.MaxEdgeID());

	ModeData->SelectionIDPerSelectable.Reserve(ModeData->NumSelectables);

	for (int32 GroupEdgeIndex = 0; GroupEdgeIndex < InTopology.Edges.Num(); ++GroupEdgeIndex)
	{
		const FMeshTriEdgeID FirstTriEdgeID = InMesh.GetTriEdgeIDFromEdgeID(InTopology.Edges[GroupEdgeIndex].Span.Edges[0]);
		ModeData->SelectionIDPerSelectable.Add(FGeoSelectionID(FirstTriEdgeID.Encoded(), (uint32)GroupEdgeIndex));

		for (int32 MeshEdgeID : InTopology.Edges[GroupEdgeIndex].Span.Edges)
		{
			const FIndex2i EdgeVertices = InMesh.GetEdgeV(MeshEdgeID);
			MeshVertexIDs.Add((uint32)EdgeVertices.A);
			MeshVertexIDs.Add((uint32)EdgeVertices.B);
			PolygroupEdgeSegmentPerMeshID[MeshEdgeID] = SelectablePolygroupEdgePerSegment.Num();
			SelectablePolygroupEdgePerSegment.Add((uint32)GroupEdgeIndex);
		}
	}

	TArray<uint32> PolygroupEdgeSegmentPerTriangleEdge;
	PolygroupEdgeSegmentPerTriangleEdge.Reserve(InMesh.TriangleCount() * NumEdgesPerTriangle);

	for (int32 TriangleID : InMesh.TriangleIndicesItr())
	{
		const FIndex3i TriangleEdges = InMesh.GetTriEdges(TriangleID);
		PolygroupEdgeSegmentPerTriangleEdge.Add(ToSelectableIndexOrNone(PolygroupEdgeSegmentPerMeshID, TriangleEdges.A));
		PolygroupEdgeSegmentPerTriangleEdge.Add(ToSelectableIndexOrNone(PolygroupEdgeSegmentPerMeshID, TriangleEdges.B));
		PolygroupEdgeSegmentPerTriangleEdge.Add(ToSelectableIndexOrNone(PolygroupEdgeSegmentPerMeshID, TriangleEdges.C));
	}

	const uint32 NumPolygroupEdgeSegments = (uint32)SelectablePolygroupEdgePerSegment.Num();

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadMappings)(
		[MeshRenderData, ModeRenderData = ModeData->RenderData, NumPolygroupEdgeSegments,
			MeshVertexIDs = MoveTemp(MeshVertexIDs),
			SelectablePolygroupEdgePerSegment = MoveTemp(SelectablePolygroupEdgePerSegment),
			PolygroupEdgeSegmentPerTriangleEdge = MoveTemp(PolygroupEdgeSegmentPerTriangleEdge)](FRHICommandListImmediate& InOutCommandList)
		{
			FRDGBuilder GraphBuilder(InOutCommandList);

			MeshRenderData->NumPolygroupEdgeSegments = NumPolygroupEdgeSegments;
			UploadBuffer(
				GraphBuilder, MakeConstArrayView(MeshVertexIDs),
				MeshRenderData->VertexIDPairPerPolygroupEdgeSegment, TEXT("DynamicMeshSelectables.VertexIDPairPerPolygroupEdgeSegment"));

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectablePolygroupEdgePerSegment),
				MeshRenderData->SelectablePolygroupEdgePerSegment, TEXT("DynamicMeshSelectables.SelectablePolygroupEdgePerSegment"));

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(PolygroupEdgeSegmentPerTriangleEdge),
				MeshRenderData->PolygroupEdgeSegmentPerTriangleEdge, TEXT("DynamicMeshSelectables.PolygroupEdgeSegmentPerTriangleEdge"));

			GraphBuilder.Execute();

			MeshRenderData->VertexPositionsPerPolygroupEdgeSegment = MakeShared<FDynamicMeshSelectableDerivedBuffer, ESPMode::ThreadSafe>(
				MeshRenderData->PositionsPerVertexID,
				MakeDerivePositionsFunc(MeshRenderData->VertexIDPairPerPolygroupEdgeSegment, TEXT("DynamicMeshSelectables.VertexPositionsPerPolygroupEdgeSegment")));

			ModeRenderData->DeriveVisibilityPositionsFunc = MakeDeriveVisibilityPositionsFunc(
				MeshRenderData->VertexPositionsPerTriangleCorner.ToSharedRef(),
				nullptr, MeshRenderData->VertexPositionsPerPolygroupEdgeSegment);

			ModeRenderData->AddFrontFacingPassesFunc = MakeEdgeModeFrontFacingPassesFunc(
				MeshRenderData->PolygroupEdgeSegmentPerTriangleEdge, MeshRenderData->NumPolygroupEdgeSegments);

			constexpr bool bSelectableIndexIsLineIndex = false;
			ModeRenderData->AddSelectableRegionTestPassesFunc = MakeEdgeModeRegionTestPassesFunc(
				bSelectableIndexIsLineIndex, MeshRenderData->SelectablePolygroupEdgePerSegment);

			ModeRenderData->AddOverlayPassesFunc = MakeEdgeModeOverlayPassesFunc(
				MeshRenderData->VertexPositionsPerPolygroupEdgeSegment.ToSharedRef(),
				MeshRenderData->VertexIDPairPerPolygroupEdgeSegment,
				bSelectableIndexIsLineIndex, MeshRenderData->SelectablePolygroupEdgePerSegment);
		});

	return ModeData;
}

TUniquePtr<FDynamicMeshSelectableModeData> FDynamicMeshSelectables::BuildPolygroupFaceModeData(
	const FDynamicMesh3& InMesh, const FGroupTopology& InTopology)
{
	GetOrBuildModeData(FSelectionMode(EGeometryTopologyType::Polygroup, EGeometryElementType::Edge));
	FMeshData::FRenderDataRef MeshRenderData = GetOrBuildMeshRenderData();

	TUniquePtr<FDynamicMeshSelectableModeData> ModeData = MakeUnique<FDynamicMeshSelectableModeData>(InTopology.Groups.Num());

	ModeData->SelectionIDPerSelectable.Reserve(ModeData->NumSelectables);

	for (int32 GroupIndex = 0; GroupIndex < InTopology.Groups.Num(); ++GroupIndex)
	{
		const FGroupTopology::FGroup& Group = InTopology.Groups[GroupIndex];
		MeshData.GroupIDToSelectable.Add(Group.GroupID, GroupIndex);
		ModeData->SelectionIDPerSelectable.Add(FGeoSelectionID::GroupFace(Group.Triangles[0], Group.GroupID));
	}

	TArray<uint32> SelectablePolygroupFacePerTriangle;
	SelectablePolygroupFacePerTriangle.Reserve(InMesh.TriangleCount());

	for (int32 TriangleID : InMesh.TriangleIndicesItr())
	{
		SelectablePolygroupFacePerTriangle.Add((uint32)MeshData.GroupIDToSelectable.FindChecked(InTopology.GetGroupID(TriangleID)));
	}

	TArray<uint32> SelectablePolygroupFacePairPerSegment;

	for (const FGroupTopology::FGroupEdge& GroupEdge : InTopology.Edges)
	{
		const uint32 SelectableFaceA = ToSelectableIndexOrNone(MeshData.GroupIDToSelectable.Find(GroupEdge.Groups.A));
		const uint32 SelectableFaceB = ToSelectableIndexOrNone(MeshData.GroupIDToSelectable.Find(GroupEdge.Groups.B));
		for (int32 SegmentIndex = 0; SegmentIndex < GroupEdge.Span.Edges.Num(); ++SegmentIndex)
		{
			SelectablePolygroupFacePairPerSegment.Add(SelectableFaceA);
			SelectablePolygroupFacePairPerSegment.Add(SelectableFaceB);
		}
	}

	ENQUEUE_RENDER_COMMAND(DynamicMeshSelectablesUploadMappings)(
		[MeshRenderData, ModeRenderData = ModeData->RenderData,
			SelectablePolygroupFacePerTriangle = MoveTemp(SelectablePolygroupFacePerTriangle),
			SelectablePolygroupFacePairPerSegment = MoveTemp(SelectablePolygroupFacePairPerSegment)](FRHICommandListImmediate& InOutCommandList)
		{
			FRDGBuilder GraphBuilder(InOutCommandList);

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectablePolygroupFacePerTriangle),
				MeshRenderData->SelectablePolygroupFacePerTriangle, TEXT("DynamicMeshSelectables.SelectablePolygroupFacePerTriangle"));

			UploadBuffer(
				GraphBuilder, MakeConstArrayView(SelectablePolygroupFacePairPerSegment),
				MeshRenderData->SelectablePolygroupFacePairPerPolygroupEdgeSegment,
				TEXT("DynamicMeshSelectables.SelectablePolygroupFacePairPerPolygroupEdgeSegment"));

			GraphBuilder.Execute();

			ModeRenderData->DeriveVisibilityPositionsFunc = MakeDeriveVisibilityPositionsFunc(
				MeshRenderData->VertexPositionsPerTriangleCorner.ToSharedRef(), nullptr, nullptr);

			constexpr bool bSelectableFaceIndexIsTriangleIndex = false;
			ModeRenderData->AddFrontFacingPassesFunc = MakeFaceModeFrontFacingPassesFunc(
				ModeRenderData->NumSelectables,
				bSelectableFaceIndexIsTriangleIndex, MeshRenderData->SelectablePolygroupFacePerTriangle,
				MeshRenderData->PolygroupEdgeSegmentPerTriangleEdge,
				MeshRenderData->NumPolygroupEdgeSegments);

			ModeRenderData->AddSelectableRegionTestPassesFunc = MakeFaceModeRegionTestPassesFunc(
				bSelectableFaceIndexIsTriangleIndex, MeshRenderData->SelectablePolygroupFacePerTriangle);

			ModeRenderData->AddOverlayPassesFunc = MakeFaceModeOverlayPassesFunc(
				MeshRenderData->VertexPositionsPerTriangleCorner.ToSharedRef(),
				bSelectableFaceIndexIsTriangleIndex, MeshRenderData->SelectablePolygroupFacePerTriangle,
				MeshRenderData->VertexPositionsPerPolygroupEdgeSegment,
				MeshRenderData->VertexIDPairPerPolygroupEdgeSegment,
				MeshRenderData->SelectablePolygroupFacePairPerPolygroupEdgeSegment);
		});

	return ModeData;
}

} // namespace UE::Geometry
