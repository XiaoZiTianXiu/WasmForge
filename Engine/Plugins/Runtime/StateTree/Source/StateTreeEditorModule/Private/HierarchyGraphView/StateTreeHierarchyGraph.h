// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "StateTreeHierarchyGraph.generated.h"

class FStateTreeViewModel;
class UStateTreeState;

namespace UE::StateTree::Editor::GraphView
{
class UHierarchyGraphNode_State;

/** A single state transition resolved to its concrete target state, used to build the transition pin links. */
struct FResolvedTransition
{
	/** ID of the state that owns the transition. */
	FGuid SourceStateID;

	/** Unique ID of the transition (FStateTreeTransition::ID), used to identify the source output pin. */
	FGuid TransitionID;

	/** ID of the resolved target state. Invalid for terminal transitions (None/Succeeded/Failed) or when resolution fails. */
	FGuid TargetStateID;

	/** True when the target state is an ancestor of the source state, i.e. the transition points back up the hierarchy. */
	bool bParentTransition = false;

	/** Returns true when the transition targets its own source state (a loop back into the same state). */
	bool SelfTransition() const
	{
		return TargetStateID == SourceStateID;
	}

	/** Returns true when the target state is an ancestor of the source state. */
	bool ParentTransition() const
	{
		return bParentTransition;
	}
};

/**
	* Editor graph that mirrors a StateTree's state hierarchy as nested graph nodes, one UHierarchyGraphNode_State per state.
	* Owns the node lookup, the resolved transition list used to build pin links, and the layout of the nodes.
	*/
UCLASS(Within = StateTreeEditorData)
class UHierarchyGraph : public UEdGraph
{
	GENERATED_BODY()

public:
	UHierarchyGraph();

	/** Returns the graph node representing the given state, or nullptr if there is none. */
	UHierarchyGraphNode_State* GetNode(const FGuid& StateID) const;

	/** Returns the editor state matching the given ID (resolved through the view model), or nullptr if there is none. */
	UStateTreeState* GetState(const FGuid& StateID) const;

	/** Returns the view model for the StateTree this graph belongs to, or invalid if it cannot be resolved. */
	TSharedPtr<FStateTreeViewModel> GetViewModel() const;

	/** Returns the top-level nodes, i.e. the graph nodes for states that have no parent. */
	TConstArrayView<TObjectPtr<UHierarchyGraphNode_State>> GetRootNodes() const
	{
		return MakeArrayView(RootNodes);
	}

	/** Returns the transitions resolved to their target states during the last RebuildNodes(), used to build pin links. */
	TConstArrayView<FResolvedTransition> GetResolvedTransitions() const
	{
		return ResolvedTransitions;
	}

	/** Rebuilds the graph nodes from the current StateTree states, recomputing the node map, transitions and layout. */
	void RebuildNodes();

	/** Called when a node moves. Recalculates parent bounds and child nodes. */
	void OnNodeMoved(TNotNull<UHierarchyGraphNode_State*> Node, FVector2f PreviousPosition, FVector2f NewPosition);

private:
	/** Compute the edge location of every transition pin from the node positions. */
	void UpdateTransitionPinLocations();

	/** Compute and update layout for all new nodes. */
	void ComputeLayout(TConstArrayView<UEdGraphNode*> NewNodes);

	/** Recursively position the given node and its children, sizing the node to fit its children. */
	void ComputeNodeLayout(TConstArrayView<UEdGraphNode*> NewNodes, TNotNull<UHierarchyGraphNode_State*> Node, FIntPoint ParentPosition) const;

	/** Offset all descendants of the given node by the delta, keeping children visually attached to a moved parent. */
	void UpdateChildPositions(TNotNull<UHierarchyGraphNode_State*> Node, const FVector2f DeltaPosition);

	/** Grow the ancestors of the given child node so their bounds keep enclosing it after it moved or resized. */
	void UpdateParentBounds(TNotNull<UHierarchyGraphNode_State*> ChildNode);

	/** Top-level nodes (states with no parent), in display order. */
	UPROPERTY()
	TArray<TObjectPtr<UHierarchyGraphNode_State>> RootNodes;

	/** Lookup from state ID to its graph node, covering every node in the graph. */
	UPROPERTY()
	TMap<FGuid, TObjectPtr<UHierarchyGraphNode_State>> StateIDToNode;

	/** Transient list of transitions resolved to their target states. */
	TArray<FResolvedTransition> ResolvedTransitions;
};

} //namespace UE::StateTree::Editor::GraphView
