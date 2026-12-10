// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "CoreTypes.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"

struct FMetaSoundFrontendDocumentBuilder;
struct FMetasoundFrontendClass;
struct FMetasoundFrontendNode;

/**
 * LayoutPage's placement, split from the document so it can be tested on plain data.
 *
 * Columns come from connection depth, walked back from the outputs; each column is as wide as its widest
 * node and stacks its nodes by height, each lined up with the pin it feeds. A comment box is laid out as
 * one block: its members are arranged on their own first, then the block takes their place in the
 * enclosing layout, and the box is refit around them.
 */
namespace Metasound::Editor::GraphLayout
{
	/** One document node, as the layout sees it. */
	struct FLayoutNode
	{
		// Drawn footprint in graph units.
		FIntPoint Size = FIntPoint(280, 110);

		// Unset when the document stores no location for the node.
		TOptional<FIntPoint> Location;

		// Breaks ties between outputs fed by nothing.
		FName Name;

		// False for Variable-class nodes and for Input-class nodes that only feed input templates: the editor
		// draws no node for them, so they take part in the column walk but are never placed or moved.
		bool bDrawn = true;

		// Input-class nodes align with the leftmost column.
		bool bInput = false;

		// Output-class nodes seed the walk, ordered by the pin that feeds them, and take the rightmost column.
		bool bOutput = false;
	};

	/** One document edge, by node index and vertex index. */
	struct FLayoutEdge
	{
		int32 FromNode = INDEX_NONE;
		int32 FromPin = INDEX_NONE;
		int32 ToNode = INDEX_NONE;
		int32 ToPin = INDEX_NONE;
	};

	/** A comment box. MetaSound comments store geometry only, so membership is derived from rectangles. */
	struct FLayoutComment
	{
		FIntPoint Position = FIntPoint::ZeroValue;
		FIntPoint Size = FIntPoint::ZeroValue;
	};

	struct FLayoutInput
	{
		TArray<FLayoutNode> Nodes;
		TArray<FLayoutEdge> Edges;
		TArray<FLayoutComment> Comments;
	};

	struct FLayoutResult
	{
		// New location per drawn node index. Hidden nodes are never present.
		TMap<int32, FIntPoint> NodeLocations;

		// New rectangle per comment index, for every box holding at least one drawn node and every empty box
		// nested in one. Other boxes that frame nothing keep their geometry and are absent.
		TMap<int32, FIntRect> CommentRects;
	};

	/**
	 * Computes a full layout of every drawn node. Deterministic, and independent of where nodes stood
	 * except for which comment box holds them, so laying out its own result again changes nothing. A layout
	 * that would reach a box framing nothing moves down below every such box, so the box gains no members.
	 */
	[[nodiscard]] FLayoutResult ComputeLayout(const FLayoutInput& Input);

	/**
	 * Places only the drawn nodes with no location; nodes and comment boxes that have one never move. The
	 * unplaced nodes are laid out among themselves, as ComputeLayout would, then go below everything placed,
	 * so none lands in a comment box and joins it. With no drawn node placed, this is ComputeLayout.
	 */
	[[nodiscard]] FLayoutResult ComputePlacement(const FLayoutInput& Input);

	/**
	 * Footprint the editor draws for a node, estimated from the document alone: title, visible pin rows
	 * and their labels, and the literal widget an unconnected input shows. Advanced inputs are collapsed
	 * unless connected. An Input-class node gets the size of the input template that stands in for it.
	 * Input templates, output nodes and variable get and set nodes widen to fit the graph member name they show.
	 * Estimated rather than measured so a graph lays out the same whether or not its asset editor is open.
	 *
	 * @param DocBuilder        The document holding Node, for the graph input, output and variable names member nodes show.
	 * @param PageID            The page whose graph holds Node.
	 * @param ConnectedVertices This node's vertices that carry an edge. Vertex IDs are only unique per node:
	 *                          instances of one class share them.
	 */
	[[nodiscard]] FIntPoint EstimateNodeSize(const FMetaSoundFrontendDocumentBuilder& DocBuilder, const FMetasoundFrontendNode& Node,
		const FMetasoundFrontendClass* Class, const FGuid& PageID, const TSet<FGuid>& ConnectedVertices);
}
