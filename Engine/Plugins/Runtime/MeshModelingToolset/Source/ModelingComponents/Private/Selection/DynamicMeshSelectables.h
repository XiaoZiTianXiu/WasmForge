// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Containers/Map.h"
#include "Delegates/Delegate.h"
#include "Misc/Optional.h"
#include "Misc/TVariant.h"
#include "RenderGraphFwd.h"
#include "RenderGraphResources.h"
#include "Selections/GeometrySelection.h"
#include "Templates/Function.h"
#include "Templates/RefCounting.h"
#include "Templates/SharedPointer.h"
#include "Templates/TypeHash.h"
#include "Templates/UniquePtr.h"

class FRDGBuilder;
class FSceneView;
struct FDynamicMeshChangeInfo;

PREDECLARE_GEOMETRY(class FDynamicMesh3);
PREDECLARE_GEOMETRY(class FGroupTopology);

namespace UE::Geometry
{

class FDynamicMeshSelectables;
struct FDynamicMeshSelectableOverlayInputs;
struct FDynamicMeshSelectableRegionTestInputs;
struct FDynamicMeshSelectableCollectInRegionOperation;
struct FDynamicMeshSelectablePickOperation;
struct FDynamicMeshSelectionVisibilityBuffer;

using FDynamicMeshSelectableRegionTestOperation = TVariant<FDynamicMeshSelectableCollectInRegionOperation, FDynamicMeshSelectablePickOperation>;

using FDynamicMeshSelectableOverlayLayers = TArray<FRDGTextureRef, TInlineAllocator<2>>;

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnDynamicMeshSelectablesChanged,
	const FDynamicMeshChangeInfo&, FDynamicMeshSelectables&);

struct FDynamicMeshSelectableVersionedBuffer
{
	TRefCountPtr<FRDGPooledBuffer> Buffer;
	uint32 Version = 0;
};

using FDynamicMeshSelectableVersionedBufferRef = TSharedRef<FDynamicMeshSelectableVersionedBuffer, ESPMode::ThreadSafe>;

class FDynamicMeshSelectableDerivedBuffer
{
public:
	using FDeriveFunc = TFunction<TRefCountPtr<FRDGPooledBuffer>(FRDGBuilder&, FRDGBufferRef)>;

	FDynamicMeshSelectableDerivedBuffer(
		const TSharedRef<const FDynamicMeshSelectableVersionedBuffer, ESPMode::ThreadSafe>& InSource,
		FDeriveFunc InDeriveFunc)
		: Source(InSource)
		, DeriveFunc(MoveTemp(InDeriveFunc))
	{
	}

	const TRefCountPtr<FRDGPooledBuffer>& Derive_RenderThread(FRDGBuilder& InOutGraphBuilder);

private:
	const TSharedRef<const FDynamicMeshSelectableVersionedBuffer, ESPMode::ThreadSafe> Source;
	const FDeriveFunc DeriveFunc;

	TRefCountPtr<FRDGPooledBuffer> Buffer;
	uint32 SourceVersion = 0;
};

using FDynamicMeshSelectableDerivedBufferRef = TSharedRef<FDynamicMeshSelectableDerivedBuffer, ESPMode::ThreadSafe>;
using FDynamicMeshSelectableDerivedBufferPtr = TSharedPtr<FDynamicMeshSelectableDerivedBuffer, ESPMode::ThreadSafe>;

struct FDynamicMeshSelectableVisibilityPositions
{
	FRDGBufferRef VertexPositionsPerTriangleCorner = nullptr;
	FRDGBufferRef VertexPositionPerPoint = nullptr;
	FRDGBufferRef VertexPositionPairPerLine = nullptr;
};

struct FDynamicMeshSelectableModeData
{
	struct FRenderData
	{
		FRenderData(int32 InNumSelectables, uint32 InModeSerial)
			: NumSelectables(InNumSelectables)
			, Serial(InModeSerial)
		{
		}

		const int32 NumSelectables;
		const uint32 Serial;

		TFunction<FDynamicMeshSelectableVisibilityPositions(FRDGBuilder&)> DeriveVisibilityPositionsFunc;

		TFunction<void(FRDGBuilder&, FDynamicMeshSelectionVisibilityBuffer&)> AddFrontFacingPassesFunc;

		TFunction<void(
			FRDGBuilder&, const FDynamicMeshSelectableRegionTestInputs&, const FDynamicMeshSelectableRegionTestOperation&,
			const FDynamicMeshSelectionVisibilityBuffer&)> AddSelectableRegionTestPassesFunc;
		TFunction<FDynamicMeshSelectableOverlayLayers(
			FRDGBuilder&, const FSceneView&, const FDynamicMeshSelectableOverlayInputs&)> AddOverlayPassesFunc;
	};

	using FRenderDataRef = TSharedRef<FRenderData, ESPMode::ThreadSafe>;
	using FRenderDataPtr = TSharedPtr<FRenderData, ESPMode::ThreadSafe>;

	explicit FDynamicMeshSelectableModeData(int32 InNumSelectables)
		: NumSelectables(InNumSelectables)
		, Serial(AllocateSerial())
		, RenderData(MakeShared<FRenderData, ESPMode::ThreadSafe>(InNumSelectables, Serial))
	{
	}

	const int32 NumSelectables;
	const uint32 Serial;

	const FRenderDataRef RenderData;

	void AppendSelectionIDs(int32 InSelectableIndex, TArray<uint64>& InOutSelectionIDs) const;

	TArray<FGeoSelectionID> SelectionIDPerSelectable;
	TArray<TOptional<FGeoSelectionID>> OtherTriEdgeSelectionIDPerSelectable;

private:
	static uint32 AllocateSerial();
};

struct FDynamicMeshSelectableBitMaskGPU
{
	explicit FDynamicMeshSelectableBitMaskGPU(const FDynamicMeshSelectableModeData& InModeData);

	FDynamicMeshSelectableBitMaskGPU(int32 InWordCount, uint32 InModeSerial)
		: WordCount(InWordCount)
		, ModeSerial(InModeSerial)
	{
	}

	int32 NumWords() const
	{
		return WordCount;
	}

	uint32 GetModeSerial() const
	{
		return ModeSerial;
	}

	bool IsFor(const FDynamicMeshSelectableModeData::FRenderData& InModeRenderData) const
	{
		return ModeSerial == InModeRenderData.Serial;
	}

	FRDGBufferRef AllocateForFill_RenderThread(FRDGBuilder& InOutGraphBuilder);

	FRDGBufferRef Register_RenderThread(FRDGBuilder& InOutGraphBuilder) const;

private:
	const int32 WordCount;
	const uint32 ModeSerial;

	TRefCountPtr<FRDGPooledBuffer> Buffer;
};

using FDynamicMeshSelectableBitMaskGPURef = TSharedRef<FDynamicMeshSelectableBitMaskGPU, ESPMode::ThreadSafe>;
using FDynamicMeshSelectableBitMaskGPUPtr = TSharedPtr<FDynamicMeshSelectableBitMaskGPU, ESPMode::ThreadSafe>;

struct FDynamicMeshSelectableSoftWeightsGPU
{
	explicit FDynamicMeshSelectableSoftWeightsGPU(int32 InMaxVertexID)
		: MaxVertexID(InMaxVertexID)
	{
	}

	int32 GetMaxVertexID() const
	{
		return MaxVertexID;
	}

	FRDGBufferRef AllocateForFill_RenderThread(FRDGBuilder& InOutGraphBuilder);

	FRDGBufferRef Register_RenderThread(FRDGBuilder& InOutGraphBuilder) const;

private:
	const int32 MaxVertexID;

	TRefCountPtr<FRDGPooledBuffer> Buffer;
};

using FDynamicMeshSelectableSoftWeightsGPURef = TSharedRef<FDynamicMeshSelectableSoftWeightsGPU, ESPMode::ThreadSafe>;
using FDynamicMeshSelectableSoftWeightsGPUPtr = TSharedPtr<FDynamicMeshSelectableSoftWeightsGPU, ESPMode::ThreadSafe>;

class FDynamicMeshSelectables
{
public:
	struct FSelectionMode
	{
		EGeometryTopologyType TopologyType = EGeometryTopologyType::Triangle;
		EGeometryElementType ElementType = EGeometryElementType::Vertex;

		FSelectionMode() = default;

		FSelectionMode(EGeometryTopologyType InTopologyType, EGeometryElementType InElementType)
			: TopologyType(InTopologyType)
			, ElementType(InElementType)
		{
		}

		explicit FSelectionMode(const FGeometrySelection& InSelection)
			: TopologyType(InSelection.TopologyType)
			, ElementType(InSelection.ElementType)
		{
		}

		bool operator==(const FSelectionMode& InOther) const
		{
			return TopologyType == InOther.TopologyType && ElementType == InOther.ElementType;
		}

		bool operator!=(const FSelectionMode& InOther) const
		{
			return (*this == InOther) == false;
		}

		friend uint32 GetTypeHash(const FSelectionMode& InMode)
		{
			return HashCombine(::GetTypeHash((uint8)InMode.TopologyType), ::GetTypeHash((uint8)InMode.ElementType));
		}
	};

	static bool IsGPUSupported();
	static bool IsModeSupported(const FSelectionMode& InMode);
	static bool IsSelectionSystemRelevantChange(const FDynamicMeshChangeInfo& InChangeInfo);
	static bool IsDeformationOnlyChange(const FDynamicMeshChangeInfo& InChangeInfo);

	FDynamicMeshSelectables(
		TUniqueFunction<const FDynamicMesh3*()> InGetMeshFunc,
		TUniqueFunction<const FGroupTopology*()> InGetGroupTopologyFunc);
	FDynamicMeshSelectables(const FDynamicMeshSelectables&) = delete;
	FDynamicMeshSelectables& operator=(const FDynamicMeshSelectables&) = delete;

	void HandleMeshChanged(const FDynamicMeshChangeInfo& InChangeInfo);

	FOnDynamicMeshSelectablesChanged& OnChanged()
	{
		return Changed;
	}

	const FDynamicMeshSelectableModeData& GetOrBuildModeData(const FSelectionMode& InMode);

	FDynamicMeshSelectableBitMaskGPURef MakeMask(const FGeometrySelection& InSelection);

	int32 FindSelectableIndex(const FSelectionMode& InMode, FGeoSelectionID InSelectionID);

	int32 FindTriangleID(uint32 InTriangleIndex) const;

	FDynamicMeshSelectableSoftWeightsGPURef MakeSoftWeights(const FGeometrySelection& InSelection);

private:
	struct FMeshData
	{
		class FRenderData
		{
		public:
			void UploadTopology_RenderThread(FRDGBuilder& InOutGraphBuilder, TConstArrayView<uint32> InMeshVertexIDs);
			void UploadPositions_RenderThread(FRDGBuilder& InOutGraphBuilder, TConstArrayView<float> InPositions);

			const FDynamicMeshSelectableVersionedBufferRef PositionsPerVertexID =
				MakeShared<FDynamicMeshSelectableVersionedBuffer, ESPMode::ThreadSafe>();

			TRefCountPtr<FRDGPooledBuffer> MeshIndexBuffer;
			FDynamicMeshSelectableDerivedBufferPtr VertexPositionsPerTriangleCorner;

			TRefCountPtr<FRDGPooledBuffer> VertexIDPerSelectableVertex;
			FDynamicMeshSelectableDerivedBufferPtr VertexPositionsPerSelectableVertex;

			uint32 NumSelectableEdges = 0;
			TRefCountPtr<FRDGPooledBuffer> VertexIDPairPerSelectableEdge;
			FDynamicMeshSelectableDerivedBufferPtr VertexPositionsPerSelectableEdge;

			TRefCountPtr<FRDGPooledBuffer> VertexIDPerSelectablePolygroupCorner;
			FDynamicMeshSelectableDerivedBufferPtr VertexPositionsPerSelectablePolygroupCorner;

			uint32 NumPolygroupEdgeSegments = 0;
			TRefCountPtr<FRDGPooledBuffer> VertexIDPairPerPolygroupEdgeSegment;
			FDynamicMeshSelectableDerivedBufferPtr VertexPositionsPerPolygroupEdgeSegment;

			TRefCountPtr<FRDGPooledBuffer> SelectableVertexPairPerSelectableEdge;
			TRefCountPtr<FRDGPooledBuffer> SelectableFacePairPerSelectableEdge;
			TRefCountPtr<FRDGPooledBuffer> SelectableVertexPerTriangleCorner;
			TRefCountPtr<FRDGPooledBuffer> SelectableEdgePerTriangleEdge;

			TRefCountPtr<FRDGPooledBuffer> SelectablePolygroupCornerPairPerPolygroupEdgeSegment;
			TRefCountPtr<FRDGPooledBuffer> SelectablePolygroupEdgePerSegment;
			TRefCountPtr<FRDGPooledBuffer> SelectablePolygroupFacePerTriangle;
			TRefCountPtr<FRDGPooledBuffer> SelectablePolygroupFacePairPerPolygroupEdgeSegment;
			TRefCountPtr<FRDGPooledBuffer> SelectablePolygroupCornerPerTriangleCorner;
			TRefCountPtr<FRDGPooledBuffer> PolygroupEdgeSegmentPerTriangleEdge;
		};

		using FRenderDataRef = TSharedRef<FRenderData, ESPMode::ThreadSafe>;
		using FRenderDataPtr = TSharedPtr<FRenderData, ESPMode::ThreadSafe>;

		TArray<int32> TriangleIDPerTriangleIndex;
		TArray<int32> SelectableVertexPerMeshID;
		TArray<int32> SelectableEdgePerMeshID;
		TArray<int32> SelectableFacePerMeshID;

		TMap<int32, int32> GroupIDToSelectable;

		TMap<FSelectionMode, TUniquePtr<FDynamicMeshSelectableModeData>> ModeDatas;

		FRenderDataPtr RenderData;

		int32 ConvertGeoSelectionIDToSelectable(
			const FSelectionMode& InMode, FGeoSelectionID InSelectionIdentifier, const FDynamicMesh3* InMesh) const;
	};

	TUniquePtr<FDynamicMeshSelectableModeData> BuildTriangleVertexModeData(const FDynamicMesh3& InMesh);
	TUniquePtr<FDynamicMeshSelectableModeData> BuildTriangleEdgeModeData(const FDynamicMesh3& InMesh);
	TUniquePtr<FDynamicMeshSelectableModeData> BuildTriangleFaceModeData(const FDynamicMesh3& InMesh);

	TUniquePtr<FDynamicMeshSelectableModeData> BuildPolygroupVertexModeData(const FDynamicMesh3& InMesh, const FGroupTopology& InTopology);
	TUniquePtr<FDynamicMeshSelectableModeData> BuildPolygroupEdgeModeData(const FDynamicMesh3& InMesh, const FGroupTopology& InTopology);
	TUniquePtr<FDynamicMeshSelectableModeData> BuildPolygroupFaceModeData(const FDynamicMesh3& InMesh, const FGroupTopology& InTopology);

	void UploadPositions();

	FMeshData::FRenderDataRef GetOrBuildMeshRenderData();

	TArray<float> BuildPositionPerVertexID() const;

	TUniqueFunction<const FDynamicMesh3*()> GetMeshFunc;
	TUniqueFunction<const FGroupTopology*()> GetGroupTopologyFunc;

	FMeshData MeshData;

	FOnDynamicMeshSelectablesChanged Changed;
};

} // namespace UE::Geometry
