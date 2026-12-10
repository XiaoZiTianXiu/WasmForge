// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BlueprintDslOps.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/GraphDslDomain.h"

class UEdGraph;
class UEdGraphNode;

namespace UE::GraphDsl::BlueprintDsl
{
	/** Immutable typed graph data for one raise. It resolves reroutes, tunnels, composite
	 *  regions, split pins, and comment membership before emission. Execution reroutes remain
	 *  CFG nodes because they can be joins; nodes outside the initial scan are read on demand. */

	// Class-name checks for special node kinds precede case-sensitive type-ID checks.
	enum class EBlueprintDslNodeKind : uint8
	{
		Plain,
		// Retained in statement flow but resolved away from data flow.
		Knot,
		Timeline,
		Composite,
		// Pure composite dissolved through data redirects.
		MathExpression,
		Tunnel,
		AddComponent,
		Return,
		// The exit tunnel of the macro or collapsed graph being read; its flows end in (exit ...).
		Exit,
		Branch,
		Sequence,
		While,
		MultiGate,
		ForLoop,
		ForLoopBreak,
		ForEach,
		ForEachBreak,
		Switch,
	};

	// One level of a split-pin tree; leaves identify an input pin or output index.
	struct FBlueprintDslSplitPin
	{
		FString PinName;
		FString MemberName;
		// The pin's type as pin types read, which the hidden parent of a split no longer shows.
		FString TypeId;
		// A by-ref parent refuses to be left unwired, so its split is kept even at its defaults.
		bool bIsReference = false;
		// StructName identifies Make and Break nodes; Struct spells collapsed literal members.
		FString StructName;
		/** The struct's type reference (native short name or /Package/Asset path), which the
		 *  make and break verbs synthesize their calls over when no native function fits. */
		FString StructSpelling;
		const UScriptStruct* Struct = nullptr;
		TArray<TUniquePtr<FBlueprintDslSplitPin>> Children;
		const FBlueprintDslPinInfo* SeamPin = nullptr;
		int32 SeamIdx = INDEX_NONE;
	};

	// Resolved producer, literal fallback, or malformed redirect cycle behind a data pin.
	struct FBlueprintDslDataSource
	{
		enum class EKind : uint8 { Producer, Literal, KnotCycle, TunnelCycle };
		EKind Kind = EKind::Producer;
		const UEdGraphNode* Node = nullptr;
		int32 OutputIdx = INDEX_NONE;
		// The unconnected pin whose stored default stands in for the value.
		const FBlueprintDslPinInfo* LiteralPin = nullptr;
	};

	// A validated collapsed graph and its execution boundaries.
	struct FBlueprintDslCompositeRegion
	{
		const UEdGraphNode* EntryTunnel = nullptr;
		const UEdGraphNode* ExitTunnel = nullptr;
		const UEdGraphNode* InnerStart = nullptr;
		const UEdGraphNode* ThenTarget = nullptr;
	};

	// A comment box with resolved membership and DSL nesting depth.
	struct FBlueprintDslCommentBox
	{
		FBlueprintDslCommentInfo Info;
		TArray<const UEdGraphNode*> Members;
		int32 Depth = 1;
	};

	/** A node snapshot. Info owns the interface summary, whose pin addresses remain
	 *  stable for the snapshot's lifetime (the resolution and split maps key on them). */
	struct FBlueprintDslSnapNode
	{
		const UEdGraphNode* Node = nullptr;
		EBlueprintDslNodeKind Kind = EBlueprintDslNodeKind::Plain;
		bool bHasExecIn = false;
		bool bHasExecOut = false;
		// The exec-in, then/else, and data-out shape used by validated gets and latent calls.
		bool bIsValidatedGet = false;
		// Split inputs require generic call emission.
		bool bHasSplitInputs = false;
		/** For reroute nodes, the final exec destination. A dead-end or cycle resolves to its
		 *  last reroute. Other node kinds leave this null. */
		const UEdGraphNode* KnotExecDest = nullptr;
		FBlueprintDslNodeInfo Info;
		// Split roots per direction (hidden native parents), tree-flattened.
		TArray<TUniquePtr<FBlueprintDslSplitPin>> InputSplitRoots;
		TArray<TUniquePtr<FBlueprintDslSplitPin>> OutputSplitRoots;
		// Interface input pin to its top-level split root; contains only split leaves.
		TMap<const FBlueprintDslPinInfo*, const FBlueprintDslSplitPin*> InputLeafRoot;
		// Interface output index to its top-level split root; contains only split leaves.
		TMap<int32, const FBlueprintDslSplitPin*> OutputLeafRoot;
	};

	class FBlueprintDslRaiseSnapshot
	{
	public:
		// A producer output identified by node and interface output index.
		using FOutKey = TPair<const UEdGraphNode*, int32>;
		// Reports failed node reads during the initial build and on-demand lookup.
		using FFailSink = TFunction<void(FName, EGraphDslErrorKind, const FString&)>;

		/** Build the snapshot, including composite graphs up to 32 levels. Failed main-graph batch
		 *  items are retried individually for precise errors. */
		void Build(FBlueprintDslOps& Ops, UEdGraph* Graph, bool bWithCommentBoxes, FFailSink InFailSink);

		// The main graph's nodes in interface order, used for entry discovery and box geometry.
		const TArray<UEdGraphNode*>& MainNodes() const { return MainGraphNodes; }
		// The nodes inside collapsed graphs, outermost first; an event among them is an entry too.
		const TArray<UEdGraphNode*>& InnerNodes() const { return InnerGraphNodes; }

		// Return the record, reading unknown nodes on demand.
		const FBlueprintDslSnapNode& NodeFor(const UEdGraphNode* Node);

		// The node's kind, including nodes read on demand.
		EBlueprintDslNodeKind KindOf(const UEdGraphNode* Node) { return NodeFor(Node).Kind; }

		/** The resolved source behind a connected data input pin's first link. Null for pins with
		 *  no connection. The pin must belong to a snapshot-owned info. */
		const FBlueprintDslDataSource* DataSourceFor(const FBlueprintDslPinInfo& Pin) const
		{
			const TArray<FBlueprintDslDataSource>* Sources = DataSources.Find(&Pin);
			return Sources && !Sources->IsEmpty() ? &(*Sources)[0] : nullptr;
		}

		/** The resolved sources behind every link of a connected data input pin, in link order.
		 *  More than one only on a pin that accepts several links, such as a call's target. */
		TConstArrayView<FBlueprintDslDataSource> DataSourcesFor(const FBlueprintDslPinInfo& Pin) const
		{
			const TArray<FBlueprintDslDataSource>* Sources = DataSources.Find(&Pin);
			return Sources ? TConstArrayView<FBlueprintDslDataSource>(*Sources) : TConstArrayView<FBlueprintDslDataSource>();
		}

		/** The resolved source behind (node, output index) when the output sits on a
		 *  collapsed-graph boundary (a composite's output resolves to the inner producer
		 *  behind its exit tunnel, or that feed's literal default). Null = identity: the
		 *  output IS its own fixed point. */
		const FBlueprintDslDataSource* OutKeyRedirectFor(const UEdGraphNode* Node, int32 OutputIdx) const
		{
			return OutKeyRedirects.Find(FOutKey(Node, OutputIdx));
		}

		// The composite's splice record, null when refused or unscanned.
		const FBlueprintDslCompositeRegion* RegionFor(const UEdGraphNode* Node) const
		{
			return CompositeRegions.Find(Node);
		}

		// The composite's refusal message, reported only if emission reaches it.
		const FString* RefusalFor(const UEdGraphNode* Node) const
		{
			return CompositeRefusals.Find(Node);
		}

		/** The exec destination behind a chain of reroute knots: the precomputed fixed point
		 *  for a knot, the node itself otherwise. Never null for a non-null input. */
		const UEdGraphNode* ChasedExecDestFor(const UEdGraphNode* Node)
		{
			if (!Node)
			{
				return nullptr;
			}
			const FBlueprintDslSnapNode& Record = NodeFor(Node);
			return Record.Kind == EBlueprintDslNodeKind::Knot && Record.KnotExecDest ? Record.KnotExecDest : Node;
		}

		// The comment boxes containing a node, outermost-first; null when none.
		const TArray<const UEdGraphNode*>* BoxesFor(const UEdGraphNode* Node) const
		{
			return NodeToBoxes.Find(Node);
		}

		// A comment box's record; null for nodes not returned by ListCommentBoxes.
		const FBlueprintDslCommentBox* BoxFor(const UEdGraphNode* Box) const
		{
			return CommentBoxes.Find(Box);
		}

	private:
		FBlueprintDslSnapNode& Admit(const UEdGraphNode* Node, FBlueprintDslNodeInfo&& Info);
		void ClassifyNode(FBlueprintDslSnapNode& Record) const;
		void FlattenSplitPins(FBlueprintDslSnapNode& Record) const;
		void ResolveNodePins(FBlueprintDslSnapNode& Record);
		FBlueprintDslDataSource ResolveSource(FBlueprintDslPinRef Start);
		const UEdGraphNode* ChaseExecKnots(const UEdGraphNode* Node);
		void PrescanComposites(UEdGraph* Graph, int32 Depth);
		void BuildCommentBoxes();

		FBlueprintDslOps* Ops = nullptr;
		UEdGraph* MainGraph = nullptr;
		FFailSink FailSink;
		// On-demand nodes resolve immediately because no later build pass will visit them.
		bool bBuildComplete = false;
		TArray<UEdGraphNode*> MainGraphNodes;
		TArray<UEdGraphNode*> InnerGraphNodes;
		TMap<const UEdGraphNode*, TUniquePtr<FBlueprintDslSnapNode>> Nodes;
		// Connected data input pin -> resolved source of each of its links.
		TMap<const FBlueprintDslPinInfo*, TArray<FBlueprintDslDataSource>> DataSources;
		// Composite data outputs' resolved feeds (identity entries omitted).
		TMap<FOutKey, FBlueprintDslDataSource> OutKeyRedirects;
		TMap<const UEdGraphNode*, FBlueprintDslCompositeRegion> CompositeRegions;
		TMap<const UEdGraphNode*, FString> CompositeRefusals;
		// Tunnel output redirects used by both initial and on-demand node resolution.
		TMap<FOutKey, FOutKey> TunnelRedirects;
		TMap<FOutKey, const FBlueprintDslPinInfo*> TunnelLiterals;
		// Composite to bound-graph path; shared bound graphs are unsupported.
		TMap<const UEdGraphNode*, FString> BoundGraphOwners;
		TMap<const UEdGraphNode*, FBlueprintDslCommentBox> CommentBoxes;
		TMap<const UEdGraphNode*, TArray<const UEdGraphNode*>> NodeToBoxes;
	};
}
