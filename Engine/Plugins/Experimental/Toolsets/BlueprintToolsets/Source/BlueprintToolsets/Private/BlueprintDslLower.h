// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BlueprintDslGraphExpression.h"
#include "CoreMinimal.h"
#include "BlueprintDslOps.h"
#include "GraphDsl/DslCommentHeader.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/GraphDslLowerKit.h"

class UEdGraph;
class UEdGraphNode;

namespace UE::GraphDsl::BlueprintDsl
{
	enum class EBpAnchorKind : uint8; // BlueprintDslShared.h

	/** Lower decoded forms into a Blueprint graph. The first failure stops mutation and rolls
	 *  back the graph; comments in unsupported positions produce warnings. */
	class FBlueprintDslLower
	{
	public:
		struct FSetup
		{
			FBlueprintDslOps* Ops = nullptr;
			UEdGraph* Graph = nullptr;
			bool bWithDeleteNode = false;
			bool bWithCommentBoxes = false;
			bool bWithNotes = false;
			bool bWithPurity = false;
			bool bWithGrowPin = false;
			bool bWithCreateDelegate = false;
			/** A statement-aligned rewrite of one entry: the held nodes each top-level body statement
			 *  takes back instead of creating fresh ones, keyed by the statement's index among the entry
			 *  form's items. Null for an ordinary write. */
			const TMap<int32, TArray<UEdGraphNode*>>* StatementClaims = nullptr;
			/** Find or create the entries and apply their signature sections, then stop before any body
			 *  lowers, so a later pass over other graphs can call what this one declares. */
			bool bDeclareOnly = false;
			/** Object paths of the graphs the current mutation writes entries into. A (`Collapsed|Name` :!delete)
			 *  refuses to remove a graph listed here, since that would discard what the write put there. */
			const TSet<FString>* WrittenGraphPaths = nullptr;
		};

		explicit FBlueprintDslLower(const FSetup& InSetup);

		// Implements LowerExpressionInputs in BlueprintDslGraphExpression.h.
		// Run it on a Lower that has lowered nothing else, because it does not reset the state of an earlier run.
		bool LowerExpressionInputs(const TArray<FBlueprintDslExpressionInput>& ExpressionInputs, const TArray<FDslForm>& Binds,
			TArray<FString>& OutWarnings, FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters);

		// Forms must contain decoded symbols. Failure rolls back when snapshots are enabled.
		bool LowerForms(const TArray<FDslForm>& Forms, const FString& EntryName, FGraphDslError& OutError);

		/** (entry node, position) for each entry this lower touched, so the caller can
		 *  restore positions after compiling. */
		TArray<TPair<UEdGraphNode*, FIntPoint>> PlacedEntries;

		/** The free-standing comment boxes this lower created, each with the entry whose body spelled it, in text
		 *  order; the caller places them beside their entries once the layout has run. */
		TArray<TPair<UEdGraphNode*, UEdGraphNode*>> FreeBoxes;

		// A scoped write needs whole-document lowering because it overlaps another entry.
		bool bScopedEntryOverlap = false;

		// Object paths of nodes with an authored :!pos (the layout pass leaves these in place).
		TSet<FString> AuthoredPosPaths;

		/** Object paths of nodes that were in the graph before this lower and that no read shows, because no entry reaches
		 *  them. The lower never deletes them, and the layout pass leaves them in place. */
		TSet<FString> UnreadPaths;

		// Non-fatal metadata and dropped-comment warnings from a successful lower.
		TArray<FString> Warnings;

	private:
		// The nodes that feed Sources through data inputs alone.
		// A node with an execution pin is not part of an expression, so the walk stops at it and leaves it out.
		// The walk follows a node of Existing only when it is a pure K2 node.
		// It follows every node outside Existing, because the text made it.
		TSet<UEdGraphNode*> DataTreeBehind(const TArray<FBlueprintDslPinRef>& Sources, const TSet<UEdGraphNode*>& Existing);

		// Lays the nodes of Placed out in columns left of InputNode, by the longest data path to it.
		// The other nodes of Tree keep their place and still count for the depth of the nodes behind them.
		void PlaceLeftOf(UEdGraphNode& InputNode, const TArray<FBlueprintDslPinRef>& Sources, const TSet<UEdGraphNode*>& Placed,
			const TSet<UEdGraphNode*>& Tree, int32& InOutUsedHeight);

		using FBindings = TMap<FDslName, FBlueprintDslPinRef>;

		struct FLowerCtx
		{
			TArray<FBlueprintDslPinRef> PendingExec;
			TOptional<FBlueprintDslPinRef> BreakPin;
			// The innermost loop is a while, whose macro has no Break input.
			bool bInWhile = false;
		};

		struct FStmtItem
		{
			// The statement's index in the list PrepareStmtItems was given; INDEX_NONE for a header.
			int32 SourceIndex = INDEX_NONE;
			bool bHeader = false;
			// A header over the empty statement _, which makes a free-standing box in an entry's own body.
			bool bOverEmpty = false;
			FDslCommentHeader Header;
			FDslForm Stmt;
			FString Note;
		};

		// A comment header whose box is still collecting the nodes created after it.
		struct FOpenGroup
		{
			FDslCommentHeader Header;
			TSet<FString> PrePaths;
			TSet<UEdGraphNode*> PreOwned;
		};

		// State needed for rollback and stale-node cleanup.
		struct FGraphSnapshot
		{
			TSet<FString> PreExistingPaths;
			struct FStablePinRef
			{
				FString NodePath;
				int32 IndexId = 0;
				bool bIsInput = true;
			};
			struct FExecConnection
			{
				FString SrcNodePath;
				FString SrcPinName;
				TArray<FStablePinRef> Targets;
			};
			TArray<FExecConnection> Connections;
			struct FAnchorPinValue
			{
				FString NodePath;
				int32 IndexId = 0;
				FString Value;
				// A string-table entry the pin held, which Value alone would restore as text the pin owns.
				FString StringTableId;
				FString StringTableKey;
			};
			// Every node's input values: anchors are rewritten in place, and a node a form takes over is reset.
			TArray<FAnchorPinValue> AnchorPinValues;
			struct FNodeNote
			{
				FString Text;
				bool bPinned = false;
			};
			TMap<FString, FNodeNote> NodeNotes;
			struct FEnabledState
			{
				ENodeEnabledState State = ENodeEnabledState::Enabled;
				bool bUserSet = false;
			};
			TMap<FString, FEnabledState> EnabledStates;
			TSet<FString> PreExistingCommentPaths;
			// Nodes and comment boxes no read shows: no entry reaches the nodes, nor any member of the boxes.
			TSet<FString> UnreadPaths;
			TSet<FString> UnreadCommentPaths;
			// Each free-standing box the read prints, by path, with the entry whose body prints it.
			TMap<FString, UEdGraphNode*> FreeBoxOwners;
		};

		void Fail(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, int32 Line = 0);
		/** A Schema-kind Fail carrying the offending node's schema block (rendered from its
		 *  live info via NodeSchemaText) so the model can correct the call. */
		void FailSchema(FName ErrorCode, const FString& Message, const FBlueprintDslNodeInfo& Info, int32 Line = 0);
		bool Failed() const { return bFailed; }
		/** The per-statement wrap: '\n  in: <form>' once, and the statement's line stamped
		 *  onto the failure when it has none. */
		void WrapStmtContext(const FDslForm& Stmt);
		void WrapEntryContext(const FString& Head, const FString& Name);
		// Ends the first error with palette references like the head whose creation caused it, once the write is rolled back.
		void AppendRefusalHint();

		UEdGraphNode* OpCreateNode(const FString& TypeId, FIntPoint Position);
		void OpConnect(const FBlueprintDslPinRef& OutPin, const FBlueprintDslPinRef& InPin);
		void OpDisconnect(const FBlueprintDslPinRef& OutPin, const FBlueprintDslPinRef& InPin);
		void OpSetPinValue(const FBlueprintDslPinRef& Pin, const FString& Value);
		void OpSetPinStringTableText(const FBlueprintDslPinRef& Pin, const FString& TableId, const FString& Key);
		// True when the pin was retyped to hold Value, which reshapes the owning node.
		bool OpRetypePinForValue(const FBlueprintDslPinRef& Pin, const FString& Value, const UScriptStruct* Struct = nullptr);
		// True when a variable accessor's target pin is now visible, which reshapes the node.
		bool OpExposeAccessorTarget(UEdGraphNode* Node);
		// Re-check a node's pin defaults against the types its pins ended up with.
		void OpRevalidateNodeDefaults(UEdGraphNode* Node);
		FBlueprintDslNodeInfo OpNodeInfo(UEdGraphNode* Node);
		TArray<UEdGraphNode*> OpGetNodes();
		void OpDeleteNode(UEdGraphNode* Node);
		bool OpSetPurity(UEdGraphNode* Node, bool bPure);

		/** Parses positional or member-qualified bind targets. OutMembers is empty for a positional
		 *  target; malformed targets record a failure and return false. */
		bool ParseBindTargets(const FDslForm& Target, TArray<FString>& OutNames, TArray<FString>& OutMembers);

		// Reshapes the node to show exactly the named members and returns its updated pin info.
		FBlueprintDslNodeInfo ApplyBoundMembers(const FBlueprintDslNodeInfo& Info, const TArray<FString>& Members);

		// Binds each local name to its named member output, independent of pin order.
		void BindTargetsByMember(const FBlueprintDslNodeInfo& Info, const TArray<FString>& Names,
			const TArray<FString>& Members, FBindings& Bindings);

		// True when the node has that member; a change to its visibility reshapes the node.
		bool OpSetOptionalPinShown(UEdGraphNode* Node, const FString& MemberName, bool bShown);
		// Every member the node can show a pin for, in declaration order.
		TArray<FString> OpOptionalPinNames(UEdGraphNode* Node);
		bool OpGrowNodePin(UEdGraphNode* Node);
		// True when the node took an input pin with this name, which reshapes it.
		bool OpAddNamedArgumentPin(UEdGraphNode* Node, const FString& PinName);
		void OpAddSwitchPin(UEdGraphNode* Node);
		// True when the node's cases were named; false means grow anonymous pins instead.
		bool OpSetSwitchCaseNames(UEdGraphNode* Node, const TArray<FString>& CaseNames);
		void OpSetNodeNote(UEdGraphNode* Node, const FString& Text);
		void OpSetNodeNotePinned(UEdGraphNode* Node, bool bPinned);
		UEdGraphNode* OpAddCommentBox(const FString& Text, const TArray<UEdGraphNode*>& Nodes);
		void OpRemoveCommentBox(UEdGraphNode* Box);
		TArray<UEdGraphNode*> OpListCommentBoxes();
		void OpSetCommentColor(UEdGraphNode* Box, const FLinearColor& Color);
		void OpSetCommentFontSize(UEdGraphNode* Box, int32 FontSize);
		void OpSetCreateDelegateEvent(UEdGraphNode* Node, const FString& FunctionName);
		TArray<UEdGraphNode*> OpNodesInCommentBox(UEdGraphNode* Box);

		UEdGraphNode* Create(const FString& TypeId, EBpMemberOpKind MemberKind = EBpMemberOpKind::CallOrGet);
		TOptional<FBlueprintDslPinRef> MakeLiteralPin(const FDslForm& Value, FLowerCtx& Ctx);
		/** A literal that waits for the node's other wiring: a wildcard pin has no type until a
		 *  connection gives it one, and splitting a by-ref pin would shift the indices of the
		 *  pins after it. */
		struct FDeferredLiteral
		{
			UEdGraphNode* Node = nullptr;
			FString PinName;
			FDslForm Value;
		};
		void DrainDeferredLiterals(bool bForce);

		/** After wiring completes, revalidate defaults against final pin types and remove custom
		 *  events the engine generated implicitly. Neither can be identified safely during creation. */
		void ReconcileAfterLower();

		// True for a Kismet custom-event node, judged by node class rather than type id.
		bool IsCustomEventNode(UEdGraphNode* Node);

		// Nodes explicitly created by this run, excluding engine-generated side effects.
		TSet<TObjectPtr<UEdGraphNode>> RunCreatedNodes;

		// Custom events present before the run; these are never this run's to remove.
		TSet<TObjectPtr<UEdGraphNode>> PreexistingCustomEvents;

		/** Nodes this run wrote a pin default on. Nodes, not pin references: a reference's index
		 *  drifts exactly when a node reshapes, which is the case this exists to catch. */
		TSet<TObjectPtr<UEdGraphNode>> RunValuedNodes;
		static TOptional<FBlueprintDslPinRef> ExecOut(const FBlueprintDslNodeInfo& Info, const FString& Name);
		/** Connect the pending exec sources to the node's exec input: its first one, or the one
		 *  ':!via' names. A named input the node lacks fails. */
		bool WireExec(const FBlueprintDslNodeInfo& Info, FLowerCtx& Ctx, const FString& ViaPin = FString());
		TOptional<FBlueprintDslPinRef> GrowExecOut(UEdGraphNode* Node, FBlueprintDslNodeInfo& Info, const FString& PinName);


		/**
		 * Resolve an anchored head to a timeline or add-component node with the same
		 * case-sensitive AnchorNodeName. Anchors must already exist. Timeline arrivals may
		 * share one node, while each add-component statement claims a different node. The
		 * first configured claim removes existing links but preserves links created earlier
		 * in this lowering run.
		 */
		UEdGraphNode* ClaimAnchorNode(EBpAnchorKind Kind, const FString& AnchorName, const FString& TypeId);
		void SeverAnchorLinks(UEdGraphNode* Node);

		/**
		 * The node a form takes over when the editor refuses to place that form's node fresh: the first node the graph held before this
		 * write whose reference is the form's, that no earlier form took, in the footprint of the entry the form is in. Its old links
		 * are severed and it is reset as a fresh node would be. Null when no held node matches, so the refusal stands.
		 */
		UEdGraphNode* AdoptPreexisting(const FString& TypeId, EBpMemberOpKind Kind);
		/** The held node the current statement takes back under Setup.StatementClaims: the first unclaimed one
		 *  with the form's reference, or its type id when the form has no reference. Null when none matches. */
		UEdGraphNode* TakeStatementClaim(const FString& TypeId, EBpMemberOpKind Kind);
		// Takes a held node over for a form: severs its old links and resets it as a fresh node.
		UEdGraphNode* TakeOver(UEdGraphNode* Node);
		// Records each held knot's links, so RestoreKnots can route kept wires back through it.
		void RecordKnots();
		/** Routes a wire the write made directly between two ends a held knot used to join back through
		 *  that knot, so a statement-aligned rewrite keeps hand-placed knots between kept nodes. */
		void RestoreKnots();
		// Nodes reached from Root the way DeleteStale walks: exec outputs forward, data inputs back to their producers.
		TSet<UEdGraphNode*> DirectedFootprint(UEdGraphNode* Root);
		// A node where execution starts, as DeleteStale counts roots: exec outputs and no exec input.
		bool IsRootNode(UEdGraphNode* Node);
		// Indexes the held nodes of Entry's Footprint by reference for AdoptPreexisting; entries and anchors are never taken over.
		void CollectReusableNodes(UEdGraphNode* Entry, const TSet<UEdGraphNode*>& Footprint);
		/** Evaluates an argument ahead of its consumer node, so the nodes it makes come first. An
		 *  expression form returns its output; a (links ...) form evaluates each expression source
		 *  and keeps the outputs for WireLinks, returning none. Any other form returns none. */
		TOptional<FBlueprintDslPinRef> PreEvalArg(const FDslForm& Arg, FBindings& Bindings, FLowerCtx& Ctx);
		void WireWithPre(const FDslForm& Expr, const FBlueprintDslPinInfo& Pin, const TOptional<FBlueprintDslPinRef>& PreOut, FBindings& Bindings, FLowerCtx& Ctx);
		// Wires every source of a (links ...) form into Pin, refusing a pin that holds one link.
		void WireLinks(const FDslForm& Links, const FBlueprintDslPinInfo& Pin, FBindings& Bindings, FLowerCtx& Ctx);
		void WireCondition(const FBlueprintDslNodeInfo& Info, const FDslForm& Cond, FBindings& Bindings, const TOptional<FBlueprintDslPinRef>& PreOut);


		// Consumer pins are resolved by name because reshaping can change their indices.
		struct FPendingStaleWire
		{
			UEdGraphNode* DstNode = nullptr;
			FString DstPinName;
			FString Qualifier;
			FString Name;
			FString OwnerEntryKey;
			int32 Line = 0;
		};
		struct FStaleSource
		{
			UEdGraphNode* Node = nullptr;
			FString PinName;
			bool bAmbiguous = false;
		};

		// Register a local binding and retain it for later (stale ...) references.
		void RegisterBinding(FBindings& Bindings, const FString& Name, const FBlueprintDslPinRef& Pin);
		/** Validate a (stale ...) reference's shape and queue it against the destination pin.
		 *  Owns the reference's dropped-comment warnings. */
		void RecordStaleWire(const FDslForm& Form, const FBlueprintDslPinInfo& DstPin);
		/** The pin a (stale ...) reference will wire from, when it is already known; unset for a read of a
		 *  binding made later in the document. */
		FBlueprintDslPinRef StaleSourceRef(const FDslForm& Form);
		/** Resolve deferred cross-scope wires. A scoped write requests whole-document lowering
		 *  when its target cannot be resolved locally. */
		void ResolveStaleWires(bool bScopedWrite);
		// Put each (links ...) pin with a source wired late back in the text's source order; see FPendingLinksOrder.
		void RestoreLinksOrder();


		// A (goto ...) whose sources and target resolve after every statement has lowered.
		struct FPendingGotoWire
		{
			struct FSrc
			{
				UEdGraphNode* Node = nullptr;
				// Pin names survive reshaping; indices do not.
				FString PinName;
			};
			TArray<FSrc> Sources;
			FString Label;
			// The ':!via' exec-input name on the target; empty selects its first exec input.
			FString PinName;
			int32 Line = 0;
		};

		// Record a ':!label' against the statement's node. Labels are unique within the graph.
		void RegisterLabel(UEdGraphNode* Node, const FString& Name, int32 Line);
		/** Strip the ':!label' and ':!via' pairs off a control statement into PendingStmtLabel and
		 *  PendingStmtVia; the statement handler consumes them once its node exists. */
		FDslForm StripStmtMeta(const FDslForm& Form);
		// Registers the pending label against the node and returns the pending ':!via' pin.
		FString ConsumeStmtMeta(UEdGraphNode* Node);
		// Queue a (goto Label) statement; it drains the pending execution sources.
		void ProcessGoto(const FDslForm& Form, FLowerCtx& Ctx);
		// True when a (Head :!delete) statement's head is one of the anchored node families; otherwise refuses it, naming the head.
		bool CheckAnchorDeleteHead(const FDslForm& Form);
		// (`Timeline|Name` :!delete) and its add-component and collapsed kinds: claims the node for DeleteAnchors.
		void ProcessAnchorDelete(const FDslForm& Form, const FString* StmtNote);
		/** Refuses a (Head :!delete) statement anywhere but directly in an entry's body or one of its section bodies: inside a
		 *  control-flow body or as a value. The core lets the form through at any depth, so the dialect keeps the contract. */
		void RefuseNestedAnchorDelete(const FDslForm& Form);
		/** The first other entry whose footprint holds Node when the current entry's does not; null when Node is in the
		 *  current entry's footprint or in none, which a delete from this entry may then take. */
		UEdGraphNode* OtherEntryHolding(UEdGraphNode* Node) const;
		// Removes the nodes ProcessAnchorDelete claimed, with what each owns: a timeline's template, a collapsed node's graph.
		void DeleteAnchors();
		// Creates the free-standing box a one-semicolon header over _ spells in an entry's own body.
		void CreateFreeCommentBox(const FDslCommentHeader& Header);
		// The entries free-standing boxes belong to, the set Read measures against too; see FreeCommentBoxEntries.
		TArray<UEdGraphNode*> StatementBodyEntries();
		// The graph's free-standing boxes that belong to Entry; see FreeCommentBoxEntry.
		TArray<UEdGraphNode*> FreeCommentBoxesOf(const UEdGraphNode* Entry);
		// Wire queued gotos once every labeled statement's node exists.
		void ResolveGotoWires();

		// Where an entry's signature sections sit among its form's items; INDEX_NONE for one it omits.
		struct FSignatureSections
		{
			int32 Params = INDEX_NONE;
			int32 Returns = INDEX_NONE;
			int32 Locals = INDEX_NONE;
		};

		// Checks each (Name :type T :default V) declaration of a header section; false once one fails.
		bool ValidateSectionDecls(const FDslForm& Section);

		/** Applies the sections an entry's header carries, before any body lowers. A signature the entry
		 *  declares itself is written; an inherited or borrowed one is only verified. Locals are always the
		 *  function's own. True when anything changed. */
		bool DeclareSignature(UEdGraphNode* EntryNode, const FDslForm& Form, const FString& EntryHead,
			const FString& EntryName, const FString& SignatureSpelling, const FSignatureSections& Sections);

		// Makes one section of an editable signature exactly the declared set, then sets declared defaults.
		bool ApplySection(UEdGraphNode* EntryNode, const FDslForm& Section, EBpSignatureSection Kind,
			const FString& EntryHead, const FString& EntryName);

		/** Verifies a section of a signature text cannot edit: a name it lacks fails, and a type or
		 *  default that differs warns, since the graph wins. */
		void VerifySection(UEdGraphNode* EntryNode, const FDslForm& Section, EBpSignatureSection Kind, const FString& EntryHead,
			const FString& EntryName, const FString& InheritedFrom, const TArray<FBlueprintDslPinInfo>& Items);

		/** The split pin of the section whose member Name is, or empty when Name is an item or no member. Text
		 *  from before signature sections listed a split pin by its members, which therefore stand for it. */
		FString SplitParentOf(UEdGraphNode* EntryNode, EBpSignatureSection Kind, const TArray<FBlueprintDslPinInfo>& Items,
			const FString& Name);

		// Warns once per split pin that a section listed by its members.
		void WarnSplitMembers(const TMap<FString, TArray<FString>>& SplitMembers, EBpSignatureSection Kind,
			const FString& EntryHead, const FString& EntryName);

		// Warns about each declaration keyword and flag other than :type and :default.
		void WarnUnknownDeclKeys(const FString& Context, const TMap<FDslName, const FDslForm*>& Spec, const TSet<FDslName>& Flags);

		/** The entry node Name labels, or null. Occurrence picks among the nodes a repeatable label
		 *  names (IsRepeatableEntryLabel), counted in read order. */
		UEdGraphNode* FindEntryNode(const FString& Name, int32 Occurrence = 0);
		// The entry nodes Name labels, in read order.
		TArray<UEdGraphNode*> FindEntryNodes(const FString& Name);
		TSet<FString> ReachableNodePaths(UEdGraphNode* StartNode);
		bool OtherEntryIn(const TSet<FString>& SubgraphPaths, UEdGraphNode* Target);
		TSet<FString> OwnedBoxPaths(const TSet<FString>& NodePaths);
		TArray<UEdGraphNode*> CommentBoxMembers(UEdGraphNode* Box);
		UEdGraphNode* FindReturnNode();

		// Only the outer statement receives StmtNote.
		void WireArg(const FDslForm& Src, const FBlueprintDslPinInfo& Pin, FBindings& Bindings, FLowerCtx& Ctx);
		// A value form on a by-ref struct pin: split the pin and write its members.
		void WireByRefStruct(const FDslForm& Src, const FBlueprintDslPinInfo& Pin, FLowerCtx& Ctx);
		// A literal on a by-ref pin: a MakeLiteral node supplies the wire K2 requires.
		void WireByRefLiteral(const FDslForm& Src, const FBlueprintDslPinInfo& Pin, FLowerCtx& Ctx);
		// Applies a (loctable ...) form as a typed pin's default, refusing it on any pin but by-value Text.
		void SetStringTableText(const FDslForm& Src, const FBlueprintDslPinInfo& Pin);
		/** SelectedOutput names the one output a (.Name ...) selector will read. A cast takes the
		 *  form :!pure states before its exec pins would be wired. bAsValue refuses a node with
		 *  execution outputs and no value before it joins the enclosing flow. */
		FBlueprintDslNodeInfo CreateCallNode(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const TArray<FString>* BindNames = nullptr, const FString* StmtNote = nullptr, EBpMemberOpKind MemberKind = EBpMemberOpKind::CallOrGet, const FString* SelectedOutput = nullptr, bool bAsValue = false);
		TOptional<FBlueprintDslPinRef> EvalExpr(const FDslForm& Expr, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote = nullptr);
		// bAsValue: the call sits where a value is read, not as a statement.
		TOptional<FBlueprintDslPinRef> EvalNodeCall(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote = nullptr, bool bAsValue = false);
		static void SplitMetaArgs(const FDslForm& Form, FDslForm& OutClean, TMap<FDslName, FDslForm>& OutMeta);
		/** Takes the annotations wiring consumes off the call's metadata (:!via and the container
		 *  terminal types), so they never reach ApplyMetaArgs. False on a malformed or repeated value. */
		bool TakeWiringMeta(TMap<FDslName, FDslForm>& MetaArgs, const FString& TypeId, TOptional<FString>& OutVia,
			TOptional<FString>& OutElementType, TOptional<FString>& OutValueType);
		/** Removes one metadata keyword from MetaArgs and coerces its value. OutValue.Keyword stays
		 *  null when the call does not carry it. False on a malformed or repeated value. */
		bool TakeMeta(TMap<FDslName, FDslForm>& MetaArgs, const FString& TypeId, const TCHAR* MetaName,
			UE::GraphDsl::Meta::FDslMetaValue& OutValue);
		/** Types a wildcard terminal half from its operands when they are all literals of one
		 *  kind, the type a literal spells. True when the node was retyped. */
		bool RetypeFromLiterals(UEdGraphNode* Node, const TArray<const FDslForm*>& Forms, bool bValueHalf);
		/** bAllowEvent is true only for node calls that can create a delegate. bOwnsNode is false for a form that
		 *  describes a node another form created, which applies only a state it spells. */
		void ApplyMetaArgs(UEdGraphNode* Node, const TMap<FDslName, FDslForm>& MetaArgs, const FString& ContextTypeId, bool bAllowEvent, bool bOwnsNode = true);
		void ApplyStmtNote(UEdGraphNode* Node, const FString* StmtNote);
		/** Applies a spelled enabled state. A text that spells none leaves a node whose state a read would
		 *  not print as it is, and returns any other to the state a fresh node has, so a node the write
		 *  takes over never keeps a state the text doesn't carry. */
		static void ApplyEnabledState(UEdGraphNode* Node, const TOptional<ENodeEnabledState>& Spelled);
		/** Notes that the write takes the placeholder event Entry over, as placing the event from the palette does.
		 *  Nothing changes until CommitGhostClaims, so a write that fails leaves the placeholder as it was. */
		void PlanGhostClaim(UEdGraphNode* Entry, const TOptional<ENodeEnabledState>& Spelled);
		/** Deletes the placeholder nodes linked to each planned entry, enables it and clears its placeholder note. */
		void CommitGhostClaims();
		TOptional<FBlueprintDslPinRef> EvalBinop(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote = nullptr);
		// The scalar category an operand brings to an operator; Unknown for a neutral int literal.
		EBpPinCategory OperandCategory(const FDslForm& Arg, const FBlueprintDslPinRef& Source);
		// The live pin a source reference names, or null when the node cannot be read.
		const FBlueprintDslPinInfo* SourcePinInfo(const FBlueprintDslPinRef& Src, FBlueprintDslNodeInfo& OutInfo);
		TOptional<FBlueprintDslPinRef> EvalComponentAccess(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote = nullptr);
		/** '(.Name expr)' outside the component table: select the named output pin of the
		 *  operand's node. No node is created. */
		TOptional<FBlueprintDslPinRef> EvalPinSelect(const FString& Attr, const FDslForm& Clean, const TMap<FDslName, FDslForm>& MetaArgs, FBindings& Bindings, FLowerCtx& Ctx);
		TOptional<FBlueprintDslPinRef> EvalSelect(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote = nullptr);
		TOptional<FBlueprintDslPinRef> EvalNot(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote = nullptr);
		/** (delegate EntryName): the named entry's OutputDelegate pin. No node is created; the
		 *  reference resolves through FindEntryNode (pass 1 created every written entry, and
		 *  an entry kept from before the write is already live in the graph). */
		TOptional<FBlueprintDslPinRef> EvalDelegateRef(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx);

		void ExtractStmtNote(FStmtItem& Item);
		/** Warn once per comment attached to Form. Used where a comment has no meaning
		 *  (expression positions, top-level entry forms) so the author learns why it is
		 *  missing from the next read. Reason completes "comment "; ..." <Reason>". */
		void WarnDroppedComments(const FDslForm& Form, const TCHAR* Reason);
		TArray<FStmtItem> PrepareStmtItems(const TArray<FDslForm>& Stmts);
		/** Anchors a run has taken ownership of: a timeline once an arrival configures it, an
		 *  add-component node once any statement claims it (each claims exactly one), and a held node
		 *  once a form takes it over. */
		TSet<UEdGraphNode*> OwnedAnchors();
		// Boxes the nodes a run created since PrePaths plus the anchors it has owned since PreOwned.
		void FinishCommentBox(const FString& Label, const TOptional<FLinearColor>& Color, int32 FontSize,
			const TSet<FString>& PrePaths, const TSet<UEdGraphNode*>& PreOwned);
		void ProcessStmts(const TArray<FDslForm>& Stmts, FBindings& Bindings, FLowerCtx& Ctx);
		void ProcessBind(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote = nullptr);
		void ProcessReturn(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx);
		// (exit `Pin` :`Output` value ...): wires the flow and the output values into the exit tunnel of a macro or collapsed graph.
		void ProcessExit(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx);
		void ProcessIf(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx);
		void ProcessFor(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx);
		void ProcessLoopBody(const TOptional<FBlueprintDslPinRef>& BodyOut, const TOptional<FBlueprintDslPinRef>& DoneOut,
			const FString& VarName, const TOptional<FBlueprintDslPinRef>& VarPin,
			const FString& IdxName, const TOptional<FBlueprintDslPinRef>& IdxPin, const FBlueprintDslNodeInfo& Info,
			const TArray<FDslForm>& BodyStmts, FBindings& Bindings, bool bHasBreak, FLowerCtx& Ctx);
		void ProcessForRange(const FString& VarName, const FDslForm& RangeForm, const TArray<FDslForm>& BodyStmts, FBindings& Bindings, FLowerCtx& Ctx);
		void ProcessForEach(const FString& VarName, const FString& IdxName, const FDslForm& IterExpr, const TArray<FDslForm>& BodyStmts, FBindings& Bindings, FLowerCtx& Ctx);
		void ProcessWhile(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx);
		void ProcessSwitch(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx);

		/** Lowers a then-less entry's body: leading (:`Pin` ...) sections wire the entry's
		 *  exec outputs, and trailing statements join the sections' dangling ends. */
		void ProcessSectionedEntryBody(const TArray<FDslForm>& BodyStmts,
			const FBlueprintDslNodeInfo& EventInfo, FBindings& Bindings, FLowerCtx& Ctx);

		void BuildSnapshot(FGraphSnapshot& OutSnapshot);
		void RollbackSnapshot(const FGraphSnapshot& Snapshot);
		void DeleteStale(const FGraphSnapshot& Snapshot, const TSet<FString>* RestrictPaths);
		// WrittenEntries are the entries the document holds; a free-standing box of any other entry stays with it.
		void DeleteStaleComments(const FGraphSnapshot& Snapshot, const TSet<FString>* RestrictBoxPaths, const TSet<UEdGraphNode*>& WrittenEntries);

		FSetup Setup;
		bool bFailed = false;
		// Structured first failure; Diags also writes non-fatal messages to Warnings.
		FGraphDslError FirstError;
		FLowerDiagnostics Diags{ FirstError, Warnings };
		// The node head the first error refused to create, for AppendRefusalHint.
		FString RefusedHead;
		// True while a call head the agent wrote is being created, as opposed to a node the lowerer picked itself.
		bool bCreatingWrittenHead = false;
		bool bRefusedHeadWasWritten = false;
		TArray<TPair<UEdGraphNode*, FString>> DeferredCreateDelegate;
		TArray<FDeferredLiteral> DeferredLiterals;
		bool bDraining = false;
		TSet<UEdGraphNode*> ClaimedAnchors;
		// Set by LowerExpressionInputs and never cleared.
		// ClaimAnchorNode then refuses every anchor, so the text cannot take over a node already in the graph.
		bool bExpressionInput = false;
		TSet<UEdGraphNode*> SeveredAnchors;
		// Anchored nodes a (Head :!delete) statement removes once the bodies have lowered, in document order.
		TArray<UEdGraphNode*> DeletedAnchors;
		// The value this write gives each output of the graph's exit tunnel, by output name, from the first (exit ...) that names it.
		TMap<FString, FDslForm> ExitOutputValues;
		// The graph's nodes when the write began, in graph order.
		TArray<UEdGraphNode*> PreexistingNodes;
		struct FGhostClaim
		{
			UEdGraphNode* Entry = nullptr;
			TOptional<ENodeEnabledState> Spelled;
			TSet<UEdGraphNode*> Ghosts;
		};
		TArray<FGhostClaim> GhostClaims;
		// The outputs PreEvalArg made for each (links ...) form's sources, by form, until WireLinks wires them.
		TMap<const FDslForm*, TArray<TOptional<FBlueprintDslPinRef>>> PreLinkSources;
		// Per entry of the document, its held nodes by reference, each list in node path order.
		TMap<UEdGraphNode*, TMap<FString, TArray<UEdGraphNode*>>> ReusableByEntry;
		// Each root the graph held before the bodies lowered, in graph order, with the nodes it reached then.
		TArray<TPair<UEdGraphNode*, TSet<UEdGraphNode*>>> EntryFootprints;
		// The entry whose body is being lowered; forms take over only its held nodes.
		UEdGraphNode* CurrentEntryNode = nullptr;
		// Held nodes a form has taken over; each satisfies one form.
		TSet<UEdGraphNode*> AdoptedNodes;
		// The held nodes the top-level statement being lowered takes back; see FSetup::StatementClaims.
		const TArray<UEdGraphNode*>* ActiveClaims = nullptr;
		// How deep ProcessStmts is nested; claims apply to the entry body's own statements.
		int32 StmtDepth = 0;
		// The item index of the current entry's first body statement, and whether its body takes claims.
		int32 CurrentBodyStart = 0;
		bool bCurrentBodyClaims = false;
		// Whether the body being lowered is an entry's own statement list, where a header over _ is a free-standing box.
		bool bCurrentBodyTakesFreeBoxes = false;
		// The free-standing boxes each entry held when the write began, in text order, which a restating header takes back.
		TMap<UEdGraphNode*, TArray<UEdGraphNode*>> HeldFreeBoxes;
		// Held free-standing boxes a header took back; stale comment cleanup keeps them.
		TSet<UEdGraphNode*> ReusedFreeBoxes;
		// A held knot's links by node and pin name, which survive the pin reallocation a reconnect can cause.
		struct FKnotEnd
		{
			UEdGraphNode* Node = nullptr;
			FName PinName;
		};
		struct FHeldKnot
		{
			UEdGraphNode* Knot = nullptr;
			TArray<FKnotEnd> Sources;
			TArray<FKnotEnd> Targets;
		};
		TArray<FHeldKnot> HeldKnots;
		// Shared by nested statement lists so a header inside a body can close an outer box.
		TArray<FOpenGroup> OpenGroups;
		/** Every connection OpConnect made this run ("src-path|src-idx|dst-path|dst-idx"):
		 *  SeverAnchorLinks must not undo a sibling statement's fresh wiring. */
		TSet<FString> RunMadeLinks;
		TMap<FString, TMap<FDslName, FStaleSource>> StaleLedgers;
		FString CurrentLedgerKey;
		TArray<FPendingStaleWire> PendingStaleWires;
		/** A (links ...) pin with a (stale ...) source, which wires after the rest. Link order is the order a call with
		 *  several targets runs them in, so once every source is wired the pin takes the text's order again. */
		struct FPendingLinksOrder
		{
			UEdGraphNode* DstNode = nullptr;
			FString DstPinName;
			// Per source in text order: the output a source wired at once connected; unset for a stale source.
			TArray<TOptional<FBlueprintDslPinRef>> Sources;
		};
		TArray<FPendingLinksOrder> PendingLinksOrders;
		// Label name -> the labeled statement's node.
		TMap<FDslName, UEdGraphNode*> Labels;
		TArray<FPendingGotoWire> PendingGotoWires;
		/** Labels some (goto ...) enters through a loop's Break input: the loop needs its
		 *  break-capable node even when its own body never breaks. */
		TSet<FDslName> LabelsEnteredViaBreak;
		// Stripped control-statement ':!label' and ':!via' values awaiting the statement's node.
		FString PendingStmtLabel;
		FString PendingStmtVia;
		int32 PendingStmtLabelLine = 0;
	};

	/**
	 * Slice Form.Items[Start:] as a statement body, folding a trailing comment on the last
	 * signature item (the entry name, a signature section, a loop head, a case keyword)
	 * into the first statement's leading comment lines. That way a signature-trailing
	 * comment can still open the body's first comment-box header.
	 */
	TArray<FDslForm> SliceBody(const FDslForm& Form, int32 Start);

	bool IsExecContForm(const FDslForm& Item);

	// True if a (break) appears at any depth, without crossing a nested loop boundary.
	bool ContainsBreak(const TArray<FDslForm>& Forms);

	// The labels that (goto label :!via `Break`) forms anywhere in the document target.
	void CollectBreakGotoLabels(const TArray<FDslForm>& Forms, TSet<FDslName>& OutLabels);

	bool UsesSymbol(const TArray<FDslForm>& Forms, const TCHAR* Name);

	// Expression heads handled by dialect-specific wiring instead of node creation.
	bool IsSugarCallHead(const FString& Head);
}
