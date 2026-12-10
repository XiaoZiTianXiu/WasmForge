// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Math/MathFwd.h"
#include "Templates/SharedPointer.h"

class FSlateRect;
class SGraphEditor;
class UEdGraph;
class UEdGraphNode;
class UObject;
class UUAFAnimTreeEdGraph;
class UUAFAnimTreeEdGraphNode;

#define UE_API UAFANIMNODEEDITOR_API

/**
 * Utility functions for editing UAFAnimTree assets
 */
namespace UE::UAF::AnimNodeEditor::AnimTreeGraph
{
	using FGraphBuildResult = UncookedOnly::AnimTreeGraph::FGraphBuildResult;

	/**
	 * Assign an Asset to a Node, keeping whatever settings survive the change of descriptor type.
	 * Returns false and leaves the node unchanged when the asset has no registered factory, or when the factory refuses
	 * it. An asset of a registered class that the factory refuses also shows a notification.
	 */
	UE_API bool SetNodeAsset(UUAFAnimTreeEdGraphNode& Node, UObject* Asset);

	/**
	 * Serialises the anim tree nodes and comments in Selection, connections between them included, ready for the
	 * clipboard. Returns an empty string when the selection holds nothing that can be copied.
	 */
	UE_API FString ExportNodesToText(const TSet<UObject*>& Selection);

	/**
	 * Whether PastedText is something this graph can turn into nodes.
	 * including: Nodes copied from a graph, an FUAFAnimNodeDesc(or Ex) copied from a details panel, or a reference to an asset that has a registered factory.
	 */
	UE_API bool CanPasteText(const UUAFAnimTreeEdGraph& Graph, const FString& PastedText);

	/**
	 * Creates nodes from PastedText near Location. Returns what was created, empty if nothing was understood.
	 * With bRelayoutOnceMeasured, a built subtree is laid out again on later frames, once its nodes have been measured.
	 */
	UE_API FGraphBuildResult PasteText(UUAFAnimTreeEdGraph& Graph, const FVector2f& Location, const FString& PastedText, bool bRelayoutOnceMeasured = true);

	/**
	 * Makes the compiler message badge on node widgets get updated as messages are added and removed.
	 * Compiles reach this from UAFAnimNodeUncookedOnly through FUAFAnimTreeGraphEditorHooks::OnCompilerMessagesChanged.
	 */
	UE_API void RefreshNodeCompilerMessageWidgets(const UUAFAnimTreeEdGraph& Graph);

	/**
	 * Arranges every node reachable from the output node, leaves on the left and the output on the right.
	 * Nodes it covers are moved and comment boxes refitted, as for LayoutSubtreeInPlace.
	 */
	UE_API void LayoutGraph(UUAFAnimTreeEdGraph& Graph);

	/**
	 * Moves Root's top left corner to RootTopLeft, then arranges its subtree out to the left of it.
	 * For nodes that were just built and put where the user asked: they belong to no comment, so comment boxes are
	 * left alone, and nodes they land on stay where they are.
	 */
	UE_API void LayoutSubtree(UUAFAnimTreeEdGraphNode& Root, const FVector2f& RootTopLeft);

	/**
	 * Arranges everything feeding Root, leaving Root itself where the user put it.
	 * Other nodes the arranged ones end up covering, such as a disconnected node, are moved straight up until they
	 * overlap nothing. They move in groups - nodes linked together, or in the same comment - so a group keeps its shape,
	 * and a group linked to the arranged nodes, or sharing a comment with them, stays where it is. Every comment box holding a node that moved is then refitted around the nodes it held before,
	 * keeping the margins it had around them.
	 */
	UE_API void LayoutSubtreeInPlace(UEdGraphNode& Root);

	/**
	 * Node's size as its widget draws it. False when the node has no widget yet, or one that has not been measured, such
	 * as when the graph is not open in a panel.
	 */
	bool GetMeasuredNodeSize(const UEdGraphNode& Node, FVector2f& OutSize);

	/**
	 * Records Selection as what is selected in the panel showing Graph, for GetSelectionBounds. Called from the graph
	 * document's selection changed event, empty selections included, since that event comes from the panel in use.
	 */
	UE_API void RecordSelection(const UEdGraph& Graph, const TSet<UObject*>& Selection);

	/** Forgets Graph's recorded selection, for a new panel showing it, which starts with nothing selected. */
	UE_API void ClearRecordedSelection(const UEdGraph& Graph);

	/**
	 * The bounds of the nodes last recorded as selected in Graph, padded for a comment box to go around them.
	 * False when nothing is selected.
	 */
	UE_API bool GetSelectionBounds(const UEdGraph& Graph, FSlateRect& OutBounds);

	/**
	 * Records Panel as a workspace panel showing Graph, for FocusNodes and GetRecordedSelection.
	 * Called when the workspace makes the graph document's widget.
	 * Other graph editors, such as a diff view, are never recorded.
	 */
	UE_API void RecordGraphPanel(const UEdGraph& Graph, const TSharedRef<SGraphEditor>& Panel);

	/**
	 * The nodes last recorded as selected in Graph that are still in it.
	 * False when no recorded panel still shows Graph, or none has reported a selection since it opened.
	 */
	bool GetRecordedSelection(const UEdGraph& Graph, TArray<UEdGraphNode*>& OutNodes);

	/**
	 * Selects Nodes in every recorded panel showing Graph, replacing the selection, and frames them.
	 * False when no recorded panel shows Graph.
	 */
	bool FocusNodes(const UEdGraph& Graph, TConstArrayView<UEdGraphNode*> Nodes);
}

#undef UE_API
