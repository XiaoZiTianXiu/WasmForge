// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/IntPoint.h"

namespace UE::GraphDsl
{
	/**
	 * Deterministic left-to-right layout shared by graph domains. Document order breaks ties,
	 * and positions depend only on the supplied nodes, edges, sizes, clusters, and pins.
	 *
	 * Comment boxes form nested groups that move as rigid cells. The cluster graph is condensed into
	 * strongly connected components so cycles cannot stall layering. Cells stack by the weighted
	 * center of their sources, then adjust without reversing flow. Cells without a fixed upstream
	 * anchor pull toward their consumers, while anchored cells compact toward their producers.
	 * Reserved wire lanes and obstacle checks keep nodes clear of wires and pinned geometry.
	 *
	 * Pinned nodes never move. The first pinned member anchors a boxed subtree; additional pins
	 * retain their authored positions. Node sizes must be derived deterministically from text,
	 * never live widget measurements, so identical input always produces identical output.
	 */
	namespace LayeredLayout
	{
		inline constexpr int32 NodeWidth = 250;
		inline constexpr int32 NodeHeight = 200;

		// Horizontal gap that keeps neighboring boxes separate after side inflation.
		inline constexpr int32 HorizontalGap = 100;

		inline constexpr int32 VerticalGap = 50;

		// Default distance between adjacent columns.
		inline constexpr int32 ColumnStride = NodeWidth + HorizontalGap;

		inline constexpr int32 RowStride = NodeHeight + VerticalGap;

		// Box clearance, including title space and containment margin.
		inline constexpr int32 BandGap = 400;

		// Maximum stack height before cells spill into the next column.
		inline constexpr int32 ColumnHeightBudget = 2000;

		// Horizontal comment-box inflation beyond member bounds.
		inline constexpr int32 BoxSideInflation = 50;

		// Per-dialect calibration for the deterministic node-size estimate.
		struct FGraphDslSizeModel
		{
			// Estimated character widths for titles and pin labels.
			int32 TitleCharW = 8;
			int32 PinCharW = 7;

			// Fixed width added around titles and paired pin labels.
			int32 NodeBaseW = 70;
			int32 PinPairBaseW = 70;

			// Allowed node-width range.
			int32 NodeMinW = 140;
			int32 NodeMaxW = 600;

			// Estimated title and pin-row heights.
			int32 HeaderH = 48;
			int32 PinRowH = 28;

			// Minimum estimated node height.
			int32 NodeMinH = 80;
		};

		// Estimate a footprint from title and pin text only.
		GRAPHDSL_API FIntPoint EstimateNodeSize(const FString& Title, int32 InputPinCount,
			int32 OutputPinCount, int32 MaxInputNameLen, int32 MaxOutputNameLen,
			const FGraphDslSizeModel& Model = FGraphDslSizeModel());

		// Returns the estimated Y offset of a pin row from the node origin.
		GRAPHDSL_API int32 EstimatedPinRowOffset(int32 RowIndex,
			const FGraphDslSizeModel& Model = FGraphDslSizeModel());

		/**
		 * Place a newly created node beside its deepest upstream neighbor, or in a new bottom
		 * band when it has none. Only origins in the candidate column are collision-tested, so
		 * wide nodes in adjacent columns may overlap until the next full layout.
		 */
		GRAPHDSL_API FIntPoint PlaceCreatedNode(const TOptional<FIntPoint>& DeepestUpstream,
			int32 AnchorWidth, TConstArrayView<FIntPoint> Occupied);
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

		// Authored position retained when pinned.
		FIntPoint Position = FIntPoint::ZeroValue;

		// True when the node has no connections on the full graph, including omitted boundary nodes.
		bool bLonely = false;

		// Deterministic top-left footprint; components are clamped to at least one.
		FIntPoint Size = FIntPoint(LayeredLayout::NodeWidth, LayeredLayout::NodeHeight);
	};

	// Directed edge between node indices.
	struct FLayeredLayoutEdge
	{
		int32 Src = INDEX_NONE;
		int32 Dst = INDEX_NONE;

		// Row-steering weight; non-positive values affect layering only.
		int32 RowWeight = 1;

		// Pin Y offsets relative to the source and destination node origins.
		int32 SrcAnchorOffsetY = 0;
		int32 DstAnchorOffsetY = 0;
	};

	/** Lay out Nodes deterministically. OutPositions is parallel to Nodes and preserves pinned
	 *  positions. */
	GRAPHDSL_API void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<FLayeredLayoutEdge>& Edges,
		TArray<FIntPoint>& OutPositions);

	/** Nested-box variant. ClusterParents maps each cluster to its enclosing box; an empty table
	 *  selects flat layout. The first pinned descendant anchors the outermost containing box. */
	GRAPHDSL_API void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<FLayeredLayoutEdge>& Edges,
		const TArray<int32>* ClusterParents,
		TArray<FIntPoint>& OutPositions);

	// Convenience overload for unweighted edges without pin offsets.
	GRAPHDSL_API void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<TPair<int32, int32>>& Edges,
		TArray<FIntPoint>& OutPositions);
}
