// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "Layout/Margin.h"
#include "Math/Vector2D.h"
#include "Templates/Function.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FSlateRect;
class UEdGraph;
class UEdGraphNode;
class UEdGraphNode_Comment;

#define UE_API UAFANIMNODEUNCOOKEDONLY_API

/**
 * Auto layout for anim tree graphs, working on model data only.
 *
 * Node sizes come from a callback, so the same layout serves the graph editor, which measures node widgets, and
 * scripts, which may run with no graph open and have only an estimate to go on. Only GatherChildren knows about anim
 * tree nodes; the rest works on any UEdGraph, so it can move to a shared module if another graph type wants it.
 */
namespace UE::UAF::UncookedOnly::AnimTreeGraph::Layout
{
	// Clearance left between neighbouring nodes
	inline constexpr float ColumnGap = 60.0f;
	inline constexpr float RowGap = 40.0f;

	// Fallback node size, used when nothing better is known about a node
	inline constexpr float EstimatedNodeWidth = 320.0f;
	inline constexpr float EstimatedNodeHeight = 120.0f;

	/**
	 * A node's size as drawn. Sets bOutMeasured to false when the size is only an estimate, which tells the caller the
	 * layout may be worth running again once the node has been drawn.
	 */
	using FGetNodeSize = TFunction<FVector2f(const UEdGraphNode& Node, bool& bOutMeasured)>;

	/**
	 * A size for Node worked out from its data: its title, its pins and the properties it shows inline. For when no
	 * widget has measured the node, such as a graph that is not open.
	 */
	UE_API FVector2f EstimateNodeSize(const UEdGraphNode& Node);

	/** A size provider that always estimates. */
	UE_API FGetNodeSize MakeEstimatingSizeProvider();

	/** Where Node sits in graph space. A comment uses its own size, since the user sizes it rather than what it shows. */
	UE_API FSlateRect GetNodeBounds(const UEdGraphNode& Node, const FGetNodeSize& GetNodeSize);

	/** Bounds around every node in Nodes that still exists, or false when none of them does. */
	UE_API bool GetNodesBounds(TConstArrayView<TWeakObjectPtr<UEdGraphNode>> Nodes, const FGetNodeSize& GetNodeSize, FSlateRect& OutBounds);

	/** What a comment box held before a layout ran, which is enough to fit it back around the same nodes afterwards. */
	struct FCommentFit
	{
		TWeakObjectPtr<UEdGraphNode_Comment> Comment;

		/** The nodes inside the comment, which can include smaller comments nested in it. */
		TArray<TWeakObjectPtr<UEdGraphNode>> Contents;

		/** The space the comment left around its contents on each side. The top one is what keeps the title clear. */
		FMargin Margins;
	};

	/**
	 * Records what each comment in Graph contains, by the rule SGraphNodeComment uses to pick the nodes that move with
	 * it: a node is inside when its whole rectangle is. Comments that contain nothing are left out.
	 */
	UE_API TArray<FCommentFit> GatherCommentFits(const UEdGraph& Graph, const FGetNodeSize& GetNodeSize);

	/** What one layout pass does besides placing the subtree. */
	struct FLayoutRequest
	{
		/** Node sizes. Estimated when unset. */
		FGetNodeSize GetNodeSize;

		/** What the comments held before the first pass, so they can be refitted around the nodes they held. */
		TArray<FCommentFit> CommentFits;

		/** Whether to move nodes outside the subtree out from under it. */
		bool bMoveCoveredNodes = false;
	};

	/**
	 * Arranges everything feeding Root, leaving Root itself where it is, then moves any nodes it covered and refits
	 * the comments, as Request asks. Leaves are on the left and Root on the right.
	 *
	 * Calls Modify on what it moves, so a caller wanting undo opens a transaction around it.
	 *
	 * @return true if every node placed could be measured, false if any of them had to be estimated.
	 */
	UE_API bool LayoutFrom(UEdGraphNode& Root, const FLayoutRequest& Request);
}

#undef UE_API
