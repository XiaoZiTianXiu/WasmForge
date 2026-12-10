// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "MovieEdGraph.generated.h"

class UEdGraphNode_Comment;
class UMoviePipelineEdGraphNodeBase;
class UMovieGraphNode;
class UMovieGraphConfig;

/**
* This is the editor-only graph representation of the UMovieGraphConfig. This contains
* editor only nodes (which have information about their X/Y position graphs, their widgets, etc.)
* where each node in this ed graph is tied to a node in the runtime UMovieGraphConfig.
*/
UCLASS()
class UMoviePipelineEdGraph : public UEdGraph
{
	GENERATED_BODY()

public:
	/**
	 * Gets the editor graph of InGraph, creating it first if it doesn't exist yet, then initializes it from InGraph (see InitFromRuntimeGraph())
	 * so it's in sync with the runtime graph.
	 */
	static UMoviePipelineEdGraph* GetOrCreateEditorGraph(UMovieGraphConfig* InGraph);

	/**
	 * Adds a new comment node to the graph, as a copy of InCommentTemplate placed at InLocation (snapped to the editor's grid). Comment nodes are
	 * editor-only; they have no runtime node equivalent. Returns the new comment node.
	 *
	 * With bSelectNewNode, the node is added as a user action, the same as the graph editor's Create Comment command: an open graph editor
	 * selects it and starts renaming it. Without it, an open graph editor shows the node but leaves the selection alone.
	 */
	UEdGraphNode_Comment* AddCommentNode(UEdGraphNode_Comment* InCommentTemplate, const FVector2f& InLocation, bool bSelectNewNode = false);

	/**
	 * Initialize this Editor Graph from a Runtime Graph.
	 *
	 * This is typically called when the editor representation of the runtime graph is initially created (in order to ensure there are editor
	 * equivalents of all runtime nodes, connections, etc). However, it can also be called to ensure that all runtime objects have editor
	 * equivalents even after initial editor graph creation. This can be useful when, for example, nodes are created via the Python API (which
	 * creates runtime nodes), and editor nodes need to be created afterwards.
	 **/
	void InitFromRuntimeGraph(UMovieGraphConfig* InGraph);

	/** Register delegates that relate to the runtime graph. */
	void RegisterDelegates(UMovieGraphConfig* InGraph);

	/** Returns the runtime UMovieGraphConfig that contains this editor graph */
	class UMovieGraphConfig* GetPipelineGraph() const;

	/** Creates the links/edges between nodes in the graph */
	void CreateLinks(UMoviePipelineEdGraphNodeBase* InGraphNode, bool bCreateInboundLinks, bool bCreateOutboundLinks);

	/** Completely reconstruct the graph. This is a big hammer and should be used sparingly. */
	void ReconstructGraph();

protected:
	void CreateLinks(UMoviePipelineEdGraphNodeBase* InGraphNode, bool bCreateInboundLinks, bool bCreateOutboundLinks,
		const TMap<UMovieGraphNode*, UMoviePipelineEdGraphNodeBase*>& RuntimeNodeToEdNodeMap);

	/**
	 * Handler which deals with changes made to the runtime graph. This will most likely be replaced with more specific
	 * handlers in the future when the graph is more fully-featured.
	 */
	void OnGraphConfigChanged();

	/** Handler which deals with deleted nodes in the runtime graph. The GUIDs provided are those of the deleted runtime nodes. */
	void OnGraphNodesDeleted(TArray<UMovieGraphNode*> DeletedNodes);

protected:
	bool bInitialized = false;

private:
	/** Create a new editor node of type T from the given runtime node. */
	template <typename T>
	UMoviePipelineEdGraphNodeBase* CreateNodeFromRuntimeNode(UMovieGraphNode* InRuntimeNode);
};