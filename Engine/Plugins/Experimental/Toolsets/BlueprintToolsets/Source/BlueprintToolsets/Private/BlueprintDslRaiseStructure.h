// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BlueprintDslRaiseSnapshot.h"
#include "CoreMinimal.h"

class UEdGraphNode;

namespace UE::GraphDsl::BlueprintDsl
{
	/** Builds a CFG and region tree before emission. A CFG node is a graph node plus the exec
	 *  input the flow enters; the default input is the plain node. One CFG node per graph node
	 *  owns the statement: the default-input arrival when any flow enters it, otherwise the
	 *  first arrival discovered, entries in order. Every other arrival, in this entry or a later
	 *  one, is a (goto ...) leaf naming that statement's ':!label' and, for a non-default input,
	 *  its ':!via'; a wire into the enclosing loop's Break input is (break). Joins use the first
	 *  common reachable node of the first meeting pair of live arms; dead-end and returning arms
	 *  do not participate, and folded elif chains use their leaf arms. Re-entries with no
	 *  labelable target still refuse. */

	// A structured branch, continuation, loop body, or composite splice.
	struct FBlueprintDslArm
	{
		// Continuation pin name; unused by branch and loop arms.
		FString PinName;
		// The pin has a wire; an unwired continuation prints bare.
		bool bWired = false;
		// Emit '_' when a wired continuation falls through without a body.
		bool bPlaceholder = false;
		/** The wire lands exactly on the arm's boundary. A boundary-wired terminal else is
		 *  omitted, while a dead-end wire still emits '(else _)'. */
		bool bToBoundary = false;
		// The wire lands on this statement's own join rather than an outer boundary.
		bool bToJoin = false;
		/** Execution leaves this arm alive on the write side (it fell through to the boundary
		 *  or ended dangling). Arms ending in goto/return/break leaves are dead; joins whose
		 *  arms are all dead must not continue, or the trailing statement would be unreachable
		 *  in the lowered text. Unwired arms stay false; branch arms handle their raw-pin
		 *  liveness at the join site. */
		bool bAlive = false;
		TArray<struct FBlueprintDslRegionStmt> Body;
	};

	// A branch folded into the preceding if as an elif.
	struct FBlueprintDslElif
	{
		const UEdGraphNode* Node = nullptr;
		FBlueprintDslArm Then;
	};

	// One statement in the structured region tree.
	struct FBlueprintDslRegionStmt
	{
		enum class EKind : uint8
		{
			// Single-exec statement followed by sibling statements.
			Call,
			// Statement whose execution continuations are nested in its form.
			MultiCont,
			Switch,
			// if/elif/else. Arms[0] = then, Arms[1] = the terminal else.
			Branch,
			// For/ForEach/While (variant from the snapshot kind). Arms[0] = body.
			Loop,
			// Collapsed-graph body spliced inline under a composite header.
			Composite,
			// First emission of a return node (terminal).
			Return,
			// A separate return form for another flow into an already claimed return.
			ReturnCopy,
			// (break): the wire enters the enclosing loop's Break input (terminal).
			Break,
			/** (goto label [:!via pin]): the wire enters a node whose statement is owned
			 *  elsewhere (a shared tail, a cycle back-edge, another entry, or another exec
			 *  input). Node is the target; ArrivalIdx its exec input. */
			Goto,
		};

		EKind Kind = EKind::Call;
		const UEdGraphNode* Node = nullptr;
		// The exec input the flow enters; INDEX_NONE for the node's first one.
		int32 ArrivalIdx = INDEX_NONE;
		// Comment boxes encountered on incoming reroutes, in hop order.
		TArray<const UEdGraphNode*> PreBoxOpens;
		// Branch with an empty then arm: print '(if (not cond) <else-body>)'.
		bool bFlip = false;
		// Arms are shape-specific and remain in execution-pin order.
		TArray<FBlueprintDslArm> Arms;
		// Branch only: folded elif links, outermost first.
		TArray<FBlueprintDslElif> Elifs;
	};

	// Builds one region tree per entry while retaining cross-entry statement ownership.
	class FBlueprintDslRaiseStructure
	{
	public:
		// Reports structural validation failures.
		using FFailSink = TFunction<void(FName, EGraphDslErrorKind, const FString&)>;

		/** Build and validate one entry's region tree before statement printing. InOutClaimed
		 *  holds the nodes whose statement an earlier entry owns and gains this entry's.
		 *  OutGotoTargets lists the nodes (goto ...) leaves enter, in first-goto order; the
		 *  printer stamps ':!label' on each. */
		bool Build(FBlueprintDslRaiseSnapshot& InSnapshot, const UEdGraphNode* EntryNode,
			TSet<const UEdGraphNode*>& InOutClaimed, FFailSink InFailSink,
			TArray<FBlueprintDslRegionStmt>& OutBody, TArray<const UEdGraphNode*>& OutGotoTargets);

	private:
		// CFG identity: a graph node plus a non-default exec-input index or a virtual-node discriminator.
		struct FCfgKey
		{
			const UEdGraphNode* Node = nullptr;
			int32 Sub = INDEX_NONE;

			bool operator==(const FCfgKey& Other) const
			{
				return Node == Other.Node && Sub == Other.Sub;
			}
			friend uint32 GetTypeHash(const FCfgKey& Key)
			{
				return HashCombine(GetTypeHash(Key.Node), ::GetTypeHash(Key.Sub));
			}
		};
		// FCfgKey::Sub values below INDEX_NONE identify virtual nodes.
		enum ESub : int32
		{
			// The virtual exit (Node null).
			SubExit = -2,
			// Composite-local splice boundary.
			SubLocalExit = -4,
			// A dead-end reroute chain (Node = the last reroute).
			SubDeadEnd = -5,
		};

		// One resolved execution edge with reroutes followed.
		struct FCfgEdge
		{
			int32 Target = INDEX_NONE;
			TArray<const UEdGraphNode*> KnotBoxOpens;
		};

		// One outgoing arm: continuation pin name and its resolved edge.
		struct FCfgArm
		{
			FString PinName;
			bool bWired = false;
			FCfgEdge Edge;
		};

		struct FCfgNode
		{
			FCfgKey Key;
			// Outgoing arms in dispatch order; composite inner edges are stored separately.
			TArray<FCfgArm> Arms;
			bool bClaimed = false;
			// Owns the graph node's statement and continuation edges.
			bool bOwner = false;
			// Depth-first search state: 0 = undiscovered, 1 = active, 2 = finished.
			uint8 Color = 0;
		};

		// The statement shape selected from a node's classified kind.
		enum class EShape : uint8
		{
			Call,
			MultiCont,
			ValidatedGet,
			Switch,
			Branch,
			Loop,
			Composite,
			Return,
			// An out-of-order boundary tunnel; rejected when reached.
			Refusal,
		};

		int32 IdFor(const FCfgKey& Key);
		EShape ShapeOf(const FBlueprintDslSnapNode& Record) const;
		// The named execution output's raw wire (null when unwired).
		const FBlueprintDslPinRef* WireOf(const FBlueprintDslNodeInfo& Info, const TCHAR* PinName) const;
		// Resolve a wire through reroutes and map structural boundaries to virtual nodes.
		FCfgEdge ResolveEdge(const FBlueprintDslPinRef* Wire);
		// The arm wires through which a statement fans out, in dispatch order.
		TArray<TPair<FString, const FBlueprintDslPinRef*>> ArmWires(int32 Id);
		// Discover a node and push its DFS frame.
		void PushDiscover(int32 Id, TArray<struct FDiscoverFrame>& Stack);
		// Build nodes and edges from the entry edge; reject cycles.
		void Discover(const FCfgEdge& EntryEdge);
		// The first node in Y's breadth-first traversal that X can also reach.
		int32 ReachMeet(int32 X, int32 Y) const;
		// Apply the class join rule: choose the first meeting live pair in order.
		int32 JoinFor(const TArray<int32>& ArmTargets) const;
		// A real arrival whose statement another CFG node owns: it structures as a leaf.
		bool IsLeaf(int32 Id) const;
		// Exec wires entering the node in the graph, counted through reroutes.
		int32 ExecArrivals(const UEdGraphNode* Node) const;
		/** A claimed statement that a re-entering wire spells as (goto ...): emission ends there,
		 *  so meet scans may land on it but never traverse past it. Claimed returns keep their
		 *  own re-entry spelling and their existing join participation. */
		bool IsGotoTerminal(int32 Id) const;
		// Whether the target statement can carry a ':!label' for a (goto ...) re-entry.
		bool CanGotoTarget(const UEdGraphNode* Target) const;
		// An edge lands on this boundary as plain fall-through.
		bool FallsThroughAt(const FCfgEdge& Edge, int32 BoundaryId) const;

		/** Structure a chain and pass boundary-reroute boxes to the following statement.
		 *  Returns whether execution leaves the chain alive: it fell through to the boundary or
		 *  ended dangling (which pends on the write side), as opposed to ending at a terminal
		 *  leaf (goto/return/break) that consumes the flow. */
		bool StructureChain(FCfgEdge Edge, int32 BoundaryId, TArray<FBlueprintDslRegionStmt>& Out,
			TArray<const UEdGraphNode*>* OutBoundaryBoxOpens = nullptr);
		// Structure one arm, including placeholder or bare resolution and the body chain.
		FBlueprintDslArm StructureArm(const FString& PinName, const FCfgEdge& Edge, int32 ArmBoundary, int32 JoinId,
			TArray<const UEdGraphNode*>* OutBoundaryBoxOpens = nullptr);
		void FailStructure(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message);
		// Reject re-entry and name the resolved destination.
		void FailReentry(const UEdGraphNode* Target);

		FBlueprintDslRaiseSnapshot* Snapshot = nullptr;
		// Nodes whose statement an earlier entry owns; this entry's owners join it as they claim.
		TSet<const UEdGraphNode*>* Claimed = nullptr;
		FFailSink FailSink;
		const UEdGraphNode* EntryNode = nullptr;
		// Statements (goto ...) leaves target, in first-goto order.
		TArray<const UEdGraphNode*>* GotoTargets = nullptr;
		// Branch nodes folded into an (elif ...); they have no own statement to label.
		TSet<const UEdGraphNode*> ElifFolded;
		bool bRefused = false;
		TArray<FCfgNode> Cfg;
		TMap<FCfgKey, int32> KeyToId;
		int32 ExitId = INDEX_NONE;
		// Composite -> its inner splice edge, resolved when the composite is discovered.
		TMap<const UEdGraphNode*, FCfgEdge> CompositeInnerEdges;
		// Exit tunnel to owning composite.
		TMap<const UEdGraphNode*, const UEdGraphNode*> ExitTunnelOwners;
		// The Break-input CFG nodes of enclosing break-capable loops, with the innermost last.
		TArray<int32> BreakStack;
	};
}
