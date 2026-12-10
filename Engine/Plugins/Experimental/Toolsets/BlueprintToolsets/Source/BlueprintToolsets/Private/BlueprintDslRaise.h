// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BlueprintDslGraphExpression.h"
#include "BlueprintDslRaiseSnapshot.h"
#include "BlueprintDslRaiseStructure.h"
#include "CoreMinimal.h"
#include "BlueprintDslOps.h"
#include "GraphDsl/DslAtomClassify.h"
#include "GraphDsl/DslCommentRuns.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslValueForms.h"
#include "GraphDsl/GraphDslDomain.h"

class UEdGraph;
class UEdGraphNode;

namespace UE::GraphDsl::BlueprintDsl
{
	// Emission helpers shared by the Raise, RaiseExprs, and RaiseStmts translation units.

	using Values::LocalName;
	using Values::GraphName;
	using Values::KeywordName;

	inline FDslForm Placeholder()
	{
		return FDslForm::MakeSymbol(TEXT("_"));
	}

	// Add position metadata only where the diff planner can edit the bind precisely.
	void StampBindIdentity(FDslForm& Bind, const UEdGraphNode* Node);

	/** Fails with LevelActorReference when the graphs, or collapsed graphs inside them, hold actor
	 *  literals or actor-bound events. ScopeNodes, when set, limits the graphs' own nodes. */
	bool CheckNoLevelActorReferences(TConstArrayView<const UEdGraph*> Graphs, const TSet<const UEdGraphNode*>* ScopeNodes, FGraphDslError& OutError);

	// Entry parameters omit empty, zero, false, null-object, and empty-container defaults.
	bool ShouldEmitParamDefault(const FBlueprintDslPinInfo& Pin);

	/** A split Make or Break spelling: a native make/break function's member reference from
	 *  the dialect table, or the struct-verb form over the pin's struct type reference. */
	struct FBlueprintDslSplitCallId
	{
		FString Id;
		bool bStructVerb = false;
	};

	/** Raises a Blueprint graph into core forms. The formatter owns each symbol's textual
	 * spelling; bind forms carry node identity, and comment boxes attach to statement forms.
	 * A failed entry stops locally so independent entry errors can be reported together. */
	class FBlueprintDslRaise
	{
	public:
		/** Maps top-level body forms to the graph nodes they represent. Each node belongs to
		 *  its first form; entry and reroute nodes are excluded. */
		struct FFormNodeRecord
		{
			FString EntryLabel;
			int32 BodyStartIndex = 0;
			TArray<TSet<const UEdGraphNode*>> FormNodes;
		};

		struct FSetup
		{
			FBlueprintDslOps* Ops = nullptr;
			UEdGraph* Graph = nullptr;
			bool bWithTypePins = false;
			bool bWithCommentBoxes = false;
			/** Print free-standing boxes, which hold no node, as headers over _ even without bWithCommentBoxes, so a
			 *  statement-aligned edit sees the same body items as the read it aligns against. */
			bool bWithFreeCommentBoxes = false;
			bool bWithCreateDelegate = false;
			TArray<FFormNodeRecord>* OutFormNodes = nullptr;
		};

		explicit FBlueprintDslRaise(const FSetup& InSetup);

		/**
		 * Raise the graph (or one entry of it) into OutForms: one top-level (event ...)/
		 * (fn ...) form per entry, position order. False on failure with the structured
		 * error in OutError.
		 */
		bool Raise(const FString& EntryName, bool bAllowUnresolved, TArray<FDslForm>& OutForms, FGraphDslError& OutError);

		// Raise and format, separating entries with a blank line.
		bool RaiseText(const FString& EntryName, bool bAllowUnresolved, FString& OutText, FString& OutError);

		// Implements RaiseExpressionInputs in BlueprintDslGraphExpression.h.
		bool RaiseExpressionInputs(TArray<FBlueprintDslExpressionInput>& Inputs, TArray<FDslForm>& OutBinds,
			FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters);

		// Public for the dialect tests; not a stable API beyond that.

		// The type ids of the last Raise that no write can create, each a bare-| marker.
		const TArray<FString>& UnresolvedTypeIds() const { return Unresolved; }

		// The emitted head of a node, its type id without the verb, recording an id the library could not name.
		FString ResolveEmitTypeId(const FBlueprintDslNodeInfo& Info);

		// The verb printed before the emitted head, or null for a node whose reference has none.
		static const TCHAR* EmitVerbFor(const FBlueprintDslNodeInfo& Info);

	private:
		using FNodeKey = const UEdGraphNode*;
		using FOutKey = TPair<FNodeKey, int32>;
		using FBindings = TMap<FOutKey, FString>;

		struct FDecompileCtx
		{
			const TSet<FOutKey>* NeededOutputs = nullptr;
			TSet<FNodeKey> EmittedSections;
			// Split reads deferred to the first statement where their dependencies are in scope.
			TSet<FOutKey> DeferredSplitKeys;
			// A split root whose containing statement has no slot for immediate Break binds.
			struct FDeferredStmtChain
			{
				FNodeKey Node = nullptr;
				const FBlueprintDslSplitPin* RootPin = nullptr;
				FString RootName;
				TArray<FOutKey> LeafKeys;
			};
			TArray<FDeferredStmtChain> DeferredStmtChains;
			TSet<FOutKey> DeferredStmtChainKeys;
			/** Shared pure outputs that read an execution result, so they cannot bind at the top of
			 *  the entry. One binds before the first statement that reads it once its execution
			 *  sources are bound, when the rest of the run reads it at least twice. */
			struct FLateHoist
			{
				TSet<FOutKey> Keys;
				bool bGrouped = false;
			};
			TMap<FNodeKey, FLateHoist> LateHoists;
		};

		/** A statement and the run after it that a bind before it serves: the rest of its list,
		 *  then the rest of each enclosing collapsed graph's list, which print into the same scope. */
		struct FStmtRun
		{
			const TArray<FBlueprintDslRegionStmt>* Stmts = nullptr;
			int32 Index = 0;
			const FStmtRun* Outer = nullptr;
		};

		// Emission scope. Child scopes copy bindings and share the pending comment headers.
		struct FEmitState
		{
			FBindings Bindings;
			TArray<FDslForm> Lines;
			CommentRuns::FDslRunEmitter Headers;
			FDecompileCtx* Ctx = nullptr;
			// Set only on the root state; nested touches roll up to its next emitted form.
			FBlueprintDslRaise* Recorder = nullptr;

			FEmitState Child() const;
			void Emit(FDslForm&& Form);
		};

		// Infrastructure.
		void Fail(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message);
		// The node's snapshot record; nodes outside the initial scan are added on demand.
		const FBlueprintDslSnapNode& SnapFor(FNodeKey Node) { return Snapshot.NodeFor(Node); }
		const FBlueprintDslNodeInfo& InfoFor(FNodeKey Node) { return SnapFor(Node).Info; }
		FString EntryLabel(FNodeKey Node);
		TArray<FNodeKey> FindEntryNodes();
		TSet<FOutKey> CollectNeededOutputs(const TArray<FNodeKey>& EntryNodes);
		// Temporary names are unique across the entry because continuation scopes merge.
		FString AllocTmp(const FBlueprintDslPinInfo& Pin, const FBindings& Bindings);
		FString AllocTmpNamed(const FString& PinName, const FBindings& Bindings);
		/** Lowering names every data output of a call that carries exec continuations "_<pin>",
		 *  visible only inside those continuations. Reserving those spellings keeps a bind emitted
		 *  inside an arm from rebinding one. Reserve reports the names it added so the caller can
		 *  release them once the arms are printed. Reservation walks this node's top slots while
		 *  lowering names the fresh node's outputs; supported impure continuation nodes do not hide
		 *  optional outputs, so those orders agree. */
		TArray<FDslName> ReserveContNames(FNodeKey Node, const FBlueprintDslNodeInfo& Info);
		void ReleaseContNames(const TArray<FDslName>& Reserved);
		// Whether hoisting would require duplicating an unnamed execution-dependent source.
		bool PureClosureReadsUnboundExec(FNodeKey Node, const FBindings& Bindings);
		const TMap<FDslName, FString>& GetSchemaDefaults(const FString& TypeId,
			EBpMemberOpKind Kind = EBpMemberOpKind::CallOrGet);

		// Expression emission.
		FDslForm EmitExpr(const FBlueprintDslPinInfo& PinInfo, FBindings& Bindings, TSet<FOutKey>* Visiting = nullptr);
		// The form for one resolved source of PinInfo; Source is null when the snapshot has none.
		FDslForm EmitResolvedSource(const FBlueprintDslPinInfo& PinInfo, const FBlueprintDslDataSource* Source, FBindings& Bindings, TSet<FOutKey>* Visiting);
		// A pin's stored default as a form; an unreadable struct default fails the read.
		FDslForm DefaultForm(const FBlueprintDslPinInfo& Pin);
		FDslForm EmitBinopExpr(const FString& Op, const FBlueprintDslNodeInfo& SrcInfo, FBindings& Bindings, TSet<FOutKey>& Visiting);
		FDslForm EmitNotExpr(const FBlueprintDslNodeInfo& SrcInfo, FBindings& Bindings, TSet<FOutKey>& Visiting);
		FDslForm EmitSelectExpr(const FBlueprintDslNodeInfo& SrcInfo, FBindings& Bindings, TSet<FOutKey>& Visiting);
		FDslForm EmitComponentExpr(const FString& Attr, const FBlueprintDslNodeInfo& SrcInfo, FBindings& Bindings, TSet<FOutKey>& Visiting);
		/** Emit a resolved producer output. bAsSplitSource allows a representative split
		 *  output while constructing its Break chain. */
		/** bReadsSingleOutput marks a position where the form stands for one output and naming it is
		 *  meaningful: an expression, or a bind whose target is a single name. A tuple or
		 *  member-named bind target names the outputs itself, so a selector there is a
		 *  contradiction. */
		FDslForm EmitSourceExprResolved(FNodeKey SrcNode, const FBlueprintDslNodeInfo& SrcInfo, int32 OutputIdx, FBindings& Bindings, TSet<FOutKey>* Visiting = nullptr, bool bAsSplitSource = false, bool bReadsSingleOutput = false);
		void AppendCreateDelegateMeta(const FBlueprintDslNodeInfo& Info, FDslForm& CallForm);
		/** Add :!type (and :!valuetype for a map) when a Make container node's element type does
		 *  not follow from replaying its connections in text order. */
		void AppendTerminalTypeMeta(const FBlueprintDslNodeInfo& Info, FDslForm& CallForm, const FBindings& Bindings);
		// Add :!pure true for a pure object or class cast; the write builds the exec cast without it.
		void AppendPureMeta(const FBlueprintDslNodeInfo& Info, FDslForm& CallForm);
		// Add :!enabledstate for a node that is not enabled.
		void AppendEnabledStateMeta(const FBlueprintDslNodeInfo& Info, FDslForm& Form);
		/** Whether reading this output prints a stale read: an unbound output of an impure node,
		 *  which the write wires only once its producer has run. */
		bool ReadsStale(const FOutKey& Key, const FBindings& Bindings);
		FDslForm UnwrapDec(const FBlueprintDslPinInfo& LastPin, FBindings& Bindings, bool& bOutUnwrapped);
		/** Build the arguments shared by statement and inline calls. Implicit self and trailing
		 *  schema defaults are omitted. Split children collapse into one value at the hidden
		 *  parent's position. An empty struct or container pin switches the remaining arguments
		 *  to keywords so later values cannot shift into the wrong positional slots. */
		TArray<FDslForm> BuildArgForms(const FBlueprintDslNodeInfo& Info, FBindings& Bindings, TSet<FOutKey>* Visiting);
		// One input position: an unsplit pin, or a split group at its hidden parent's position.
		struct FInputSlot
		{
			const FBlueprintDslPinInfo* Pin = nullptr;
			const FBlueprintDslSplitPin* SplitParent = nullptr;
		};
		TArray<FInputSlot> InputSlots(const FBlueprintDslNodeInfo& Info, const TArray<const FBlueprintDslPinInfo*>& Ins);
		FDslForm SlotForm(const FBlueprintDslNodeInfo& Info, const FInputSlot& Slot, FBindings& Bindings, TSet<FOutKey>* Visiting);
		/** Collapse a hidden split parent from its flattened child tree. Literal children form
		 *  a tuple or struct value, with nested splits handled recursively. A connected child
		 *  requires an explicit Make call, which lowering recreates as an ordinary Make node. */
		FDslForm CollapseSplitPin(const FBlueprintDslNodeInfo& Info, const FBlueprintDslSplitPin& ParentPin, FBindings& Bindings, TSet<FOutKey>* Visiting, bool* bOutHasConnections = nullptr);
		/** The cached unsplit pin template for a type ID, or null when unavailable. Split
		 *  emitters validate Make and Break spellings against this template. Kind selects the
		 *  node a verb head would create over the same reference. */
		const FBlueprintDslNodeInfo* FreshTypeInfoFor(const FString& TypeId,
			EBpMemberOpKind Kind = EBpMemberOpKind::CallOrGet);
		// Resolve a split Make or Break template through its reference spelling.
		const FBlueprintDslNodeInfo* FreshSplitCallInfo(const FBlueprintDslSplitCallId& Id, EBpMemberOpKind Kind);
		// One slot per unsplit output or split root, in template order.
		struct FTopSlot
		{
			const FBlueprintDslPinInfo* SeamPin = nullptr;
			int32 SeamIdx = INDEX_NONE;
			const FBlueprintDslSplitPin* SplitRoot = nullptr;
		};
		TArray<FTopSlot> CollectTopDataOutputs(FNodeKey Node, const FBlueprintDslNodeInfo& Info);
		// Whether the node's interface output at this index is a leaf of a split group.
		bool IsSplitLeafOutput(FNodeKey Node, int32 SeamIdx);
		// Whether any split leaf under this root satisfies the need predicate.
		bool AnySplitLeafNeeded(const FBlueprintDslSplitPin& RootPin, TFunctionRef<bool(int32)> IsNeededSeamIdx);
		// Emit one Break binding per split level and register the needed leaf names.
		bool AppendBreakChain(FNodeKey Node, const FBlueprintDslNodeInfo& Info, const FBlueprintDslSplitPin& RootPin,
			FDslForm RootSrc, TFunctionRef<bool(int32)> IsNeededSeamIdx, FBindings& Bindings,
			TArray<FDslForm>& OutBinds);

		// Cross-scope pin reads.

		// Emit a fixup for an execution-dependent output not bound in the current scope.
		FDslForm EmitStaleRead(const FOutKey& Key, const FString& PinName, const FString& TypeId);
		// Record the first entry and bound name assigned to an output.
		void RecordStaleName(const FOutKey& Key, const FString& Name);
		// Replace deferred placeholders with local or entry-qualified stale references.
		void ResolveStaleFixups(TArray<FDslForm>& Forms);

		// Pure-expression hoisting.

		// Collect pure dependencies, optionally recording execution-dependent boundary reads.
		void WalkPureInputsOf(const FBlueprintDslPinInfo& Pin, TSet<FOutKey>& Seen, TSet<FOutKey>* OutExecReads = nullptr,
			const FBindings* Printed = nullptr);
		// Add a node whose inputs the text spells, with the pure nodes under it that Printed has not bound.
		void AddConsumer(FNodeKey Node, TSet<FNodeKey>& Consumers, const FBindings* Printed = nullptr);
		// Add every node a statement and its nested bodies spell; goto, break, and return copies add none.
		void AddStmtConsumers(const FBlueprintDslRegionStmt& Stmt, TSet<FNodeKey>& Consumers, const FBindings* Printed = nullptr);
		/** A pure output prints once per consuming pin, inline or inside the consumer's own
		 *  hoisted bind, so that is the count that decides whether it must hoist. */
		TMap<FOutKey, int32> CountPureReads(const TSet<FNodeKey>& Consumers);
		TMap<FOutKey, int32> CollectPureOutputUses(FNodeKey Entry);
		TArray<int32> DataOutputIndices(const FBlueprintDslNodeInfo& Info) const;
		void PlanPureHoists(const TMap<FOutKey, int32>& UseCounts, TSet<FOutKey>& OutGrouped, TSet<FOutKey>& OutSingle);
		TArray<FOutKey> TopoSortHoisted(const TSet<FOutKey>& SharedKeys, const FBindings* Named = nullptr);
		/** The node's hoist bind, plus its Break-chain binds when the node has split
		 *  outputs (the chain follows immediately; leaf bindings register through it). */
		TArray<FDslForm> EmitGroupedHoist(FNodeKey Node, const TSet<FOutKey>& GroupedKeys, FBindings& Bindings);
		// One output's hoist bind; false after recording a failure.
		bool EmitSingleHoist(const FOutKey& Key, FBindings& Bindings, FDslForm& OutBind);

		// Statement printing.

		// FBlueprintDslRaiseStructure owns control-flow decisions; printers preserve its order.
		TArray<FString> CommentHeaderLines(FNodeKey Box);
		// Appends ':!label' for incoming gotos and ':!via' for a non-default exec input.
		void AppendStmtMeta(const FBlueprintDslRegionStmt& Stmt, FDslForm& Form);
		// Queue reroute-carried and node-owned box headers for the next statement.
		void QueueBoxHeaders(const FBlueprintDslRegionStmt& Stmt, FEmitState& State);
		// Outer continues the run when Stmts is a collapsed graph's body.
		void PrintStmts(const TArray<FBlueprintDslRegionStmt>& Stmts, FEmitState& State, const FStmtRun* Outer = nullptr);
		void PrintStmt(const FStmtRun& Run, FEmitState& State);
		// Continuation bindings remain visible after the arm.
		TArray<FDslForm> PrintContForms(const TArray<FBlueprintDslArm>& Arms, FEmitState& State);
		/** A statement whose continuations ride in its own form. PrebuiltCall replaces
		 *  BuildCallForm's call form (anchored statements build their own head + args). */
		void PrintMultiExecCall(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State, const FDslForm* PrebuiltCall = nullptr);

		// A sectioned entry's arms print as the entry's leading body forms; the entry names itself.
		void PrintEntrySections(const FBlueprintDslRegionStmt& Stmt, FEmitState& State);
		/** Binds needed outputs; split outputs append Break bindings to OutFollowUps. Each result
		 *  carries its optional member-qualified target. */
		struct FAssignedOutput
		{
			FString Name;
			// Empty for positional targets.
			FString Member;
		};
		TArray<FAssignedOutput> CollectAssignedOutputs(FNodeKey Node, const FBlueprintDslNodeInfo& Info, FEmitState& State, TArray<FDslForm>* OutFollowUps);

		/** Builds a positional target, or member-qualified targets when recreating the node can
		 *  change its output positions. */
		FDslForm BuildBindTargetForm(const TArray<FAssignedOutput>& Assigned);

		/** Reports whether the node hides optional pins on Side and returns all members it could
		 *  show. Nodes showing every member there keep the simpler positional spelling. */
		bool HidesOptionalPins(const FBlueprintDslNodeInfo& Info, EEdGraphPinDirection Side, TArray<FString>& OutMembers);
		FDslForm BuildCallForm(const FBlueprintDslNodeInfo& Info, FBindings& Bindings);
		void PrintCallStmt(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State, const FDslForm* PrebuiltCall = nullptr);
		// Emit deferred Break chains immediately before their first reader.
		void EmitDeferredSplitChains(FNodeKey StmtNode, FEmitState& State);
		/** Bind the late hoists the run's statement reads, whose execution sources and Break chains
		 *  are bound, and that the run reads at least twice. A collapsed graph binds inside its body. */
		void EmitLateHoists(const FStmtRun& Run, FEmitState& State);
		// The first timeline arrival carries configuration; later arrivals contain only the pin.
		// Anchors use keyword arguments because their existing pin shape is authoritative.
		void AppendAnchorKeywordArgs(const FBlueprintDslNodeInfo& Info, FDslForm& Call, FBindings& Bindings);
		void EmitReturn(const FBlueprintDslNodeInfo& Info, FEmitState& State);
		// (exit `Pin` :`Output` value ...) for a flow into the exit tunnel through ArrivalIdx.
		void EmitExit(const FBlueprintDslNodeInfo& Info, int32 ArrivalIdx, FEmitState& State);
		void PrintBranch(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State);
		// Recursively emit an elif chain; the last link owns the terminal else.
		FDslForm PrintElifForm(const FBlueprintDslRegionStmt& Stmt, int32 ElifIdx, FEmitState& State);
		/** Splice a collapsed graph's statements in place of the composite node, under a
		 *  comment-box header carrying its name (statements print INLINE into State). */
		void PrintComposite(const FStmtRun& Run, const FBlueprintDslNodeInfo& Info, FEmitState& State);
		TArray<FDslForm> PrintLoopBodyLines(const FBlueprintDslArm& BodyArm, FEmitState& State);
		void PrintFor(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State);
		void PrintForEach(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State);
		void PrintSwitch(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State);
		void PrintWhile(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State);

		FSetup Setup;
		bool bFailed = false;

		// Optional form-to-node attribution.

		// Assign a node to the first top-level form that touches it.
		void Touch(FNodeKey Node);
		/** After a root-level form emits, assign pending node touches to the current
		 *  entry record's set for body item RecordBodyBase + LineIndex. */
		void RecordRootFormEmitted(int32 LineIndex);
		TSet<FNodeKey> RecordPending;
		TSet<FNodeKey> RecordSeen;
		FFormNodeRecord* RecordEntry = nullptr;
		int32 RecordBodyBase = 0;
		TSet<FNodeKey> RecordEntryNodes;
		/** Distinct failures in first-hit order. Independent entries continue after a failure
		 *  so one raise can report multiple problems. Messages are deduplicated exactly;
		 *  failures beyond MaxFailItems increment SuppressedFails. The reported error uses
		 *  the first failure's kind. */
		struct FRaiseFailItem
		{
			FName ErrorCode;
			EGraphDslErrorKind Kind = EGraphDslErrorKind::Internal;
			FString Message;
		};
		TArray<FRaiseFailItem> FailItems;
		int32 SuppressedFails = 0;
		static constexpr int32 MaxFailItems = 20;

		// Clears the failures and the claim, label and stale-read state that one raise leaves.
		// It keeps Snapshot, so several raises of one graph can share it.
		void ResetRunState();

		// Fills OutError from the failures and the unresolved types of the last raise.
		// Returns false and leaves OutError untouched when there were none.
		bool CollectRunError(FGraphDslError& OutError) const;

		// Counts how many times each pure output is read by the expressions behind Pins and by the Pins themselves.
		TMap<FOutKey, int32> CountExpressionInputReads(const TArray<const FBlueprintDslPinInfo*>& Pins, const FBindings& Named);

		FBlueprintDslRaiseSnapshot Snapshot;
		FBlueprintDslRaiseStructure Structure;
		TMap<FDslName, TMap<FDslName, FString>> TypeDefaults;
		TMap<FDslName, TSharedPtr<FBlueprintDslNodeInfo>> FreshTypeInfos;
		TMap<FDslName, FString> EntryLabelByFunc;
		// The free-standing comment boxes of each statement-body entry, in text order; see FreeCommentBoxEntry.
		TMap<FNodeKey, TArray<UEdGraphNode*>> FreeBoxesByEntry;
		TArray<FString> Unresolved;
		TSet<FOutKey> NeededOutputs;
		TSet<FDslName> AllocatedTmpNames;
		struct FStaleFixup
		{
			FOutKey Key = FOutKey(nullptr, INDEX_NONE);
			FString ReaderEntryLabel;
			FName FailCode;
			FString FailMessage;
		};
		TArray<FStaleFixup> StaleFixups;
		TMap<FOutKey, TPair<FString, FString>> StaleLedger;
		FString CurrentEntryLabel;
		/** Goto-targeted statement -> its label name (AllocTmp namespace, base "_label"), unique
		 *  within the graph and assigned in first-goto order once every entry's region tree builds. */
		TMap<FNodeKey, FString> GotoLabels;
		/** Nodes whose statement an entry owns. A node several entries reach prints once; the
		 *  other entries enter it with (goto ...). */
		TSet<FNodeKey> ClaimedNodes;
		/** Depth of the innermost open composite header, or zero outside a composite. Nested
		 * composites add a semicolon and inherit the enclosing comment box's depth. */
		int32 CompositeDepthBase = 0;
	};
}
