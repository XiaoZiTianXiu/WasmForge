// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of GraphDslLayeredLayout.h from the GraphDsl plugin.
// Renamed to avoid symbol and reflection collisions when both
// copies link into one editor. Expected to be dropped for the original once
// that lands, so upstream differences are tracked deliberately.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
#pragma once

#include "CoreMinimal.h"
#include "Math/IntPoint.h"

namespace UE::EditorToolset
{
	/**
	 * Deterministic left-to-right layout shared by graph domains. Document order breaks ties,
	 * and positions depend only on the supplied nodes, edges, sizes, clusters, and pins.
	 *
	 * Comment boxes are recursive rigid cells. Pure single-consumer sources may be absorbed
	 * beside their consumer; other cells are layered through an SCC condensation, stacked by
	 * source barycenter, and relaxed without reversing flow. Reserved edge lanes and obstacle
	 * checks keep nodes clear of wires and pinned geometry. Slack cells pull toward consumers,
	 * while anchored cells compact toward producers.
	 *
	 * Pinned nodes never move. The first pinned member anchors a boxed subtree; additional pins
	 * retain their authored positions. Node sizes must be derived deterministically from text,
	 * never live widget measurements, so identical input always produces identical output.
	 */
	namespace LayeredLayout
	{
		inline constexpr int32 NodeWidth = 250;
		inline constexpr int32 NodeHeight = 200;

		// Horizontal gap between columns; 100 is required for box inflation.
		inline constexpr int32 HorizontalGap = 100;

		inline constexpr int32 VerticalGap = 50;

		// Stride for default-width and extrapolated obstacle columns.
		inline constexpr int32 ColumnStride = NodeWidth + HorizontalGap;

		inline constexpr int32 RowStride = NodeHeight + VerticalGap;

		// Box clearance, including title space and containment margin.
		inline constexpr int32 BandGap = 400;

		// Maximum stack height before cells spill into the next column.
		inline constexpr int32 ColumnHeightBudget = 2000;

		// Horizontal comment-box inflation beyond member bounds.
		inline constexpr int32 BoxSideInflation = 50;

		// Per-dialect calibration for the deterministic node-size estimate.
		struct FDslSizeModel
		{
			int32 TitleCharW = 8;
			int32 PinCharW = 7;
			int32 NodeBaseW = 70;
			int32 PinPairBaseW = 70;
			int32 NodeMinW = 140;
			int32 NodeMaxW = 600;
			int32 HeaderH = 48;
			int32 PinRowH = 28;
			int32 NodeMinH = 80;
		};

		// Estimate a footprint from title and pin text only.
		BLUEPRINTTOOLSETS_API FIntPoint EstimateNodeSize(const FString& Title, int32 InputPinCount,
			int32 OutputPinCount, int32 MaxInputNameLen, int32 MaxOutputNameLen,
			const FDslSizeModel& Model = FDslSizeModel());

		BLUEPRINTTOOLSETS_API int32 EstimatedPinRowOffset(int32 RowIndex,
			const FDslSizeModel& Model = FDslSizeModel());

		/**
		 * Place a newly created node beside its deepest upstream neighbor, or in a new bottom
		 * band when it has none. Only origins in the candidate column are collision-tested, so
		 * wide nodes in adjacent columns may overlap until the next full layout.
		 */
		BLUEPRINTTOOLSETS_API FIntPoint PlaceCreatedNode(const TOptional<FIntPoint>& DeepestUpstream,
			int32 AnchorWidth, TConstArrayView<FIntPoint> Occupied);

		/** Return the nearest ancestor with a layout cluster, skipping memberless boxes.
		 *  MaxHops bounds malformed parent cycles. */
		BLUEPRINTTOOLSETS_API int32 NearestClusterAncestor(int32 Start, int32 MaxHops,
			TFunctionRef<int32(int32)> GetParent, TFunctionRef<int32(int32)> GetCluster);
	}

	// One node to lay out; array order breaks placement ties.
	struct FLayeredLayoutNode
	{
		// INDEX_NONE is invalid; every node belongs to a cluster.
		int32 Cluster = 0;

		// A boxed cluster is laid out recursively and moves as one rigid cell.
		bool bBoxedCluster = false;

		// Pinned nodes keep Position and act as obstacles; the first pin anchors its box.
		bool bPinned = false;

		FIntPoint Position = FIntPoint::ZeroValue;

		// True when the node has no connections on the full graph, including omitted boundary nodes.
		bool bLonely = false;

		// Deterministic top-left footprint; components are clamped to at least one.
		FIntPoint Size = FIntPoint(LayeredLayout::NodeWidth, LayeredLayout::NodeHeight);
	};

	struct FLayeredLayoutEdge
	{
		int32 Src = INDEX_NONE;
		int32 Dst = INDEX_NONE;

		// Row-steering weight; non-positive values affect layering only.
		int32 RowWeight = 1;

		// Source-pin Y relative to the node origin.
		int32 SrcAnchorOffsetY = 0;

		int32 DstAnchorOffsetY = 0;
	};

	/** Lay out Nodes deterministically. OutPositions is parallel to Nodes and preserves pinned
	 *  positions. */
	BLUEPRINTTOOLSETS_API void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<FLayeredLayoutEdge>& Edges,
		TArray<FIntPoint>& OutPositions);

	/** Nested-box variant. ClusterParents maps each cluster to its enclosing box; an empty table
	 *  selects flat layout. The first pinned descendant anchors the outermost containing box. */
	BLUEPRINTTOOLSETS_API void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<FLayeredLayoutEdge>& Edges,
		const TArray<int32>* ClusterParents,
		TArray<FIntPoint>& OutPositions);

	BLUEPRINTTOOLSETS_API void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<TPair<int32, int32>>& Edges,
		TArray<FIntPoint>& OutPositions);
}
