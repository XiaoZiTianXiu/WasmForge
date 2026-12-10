// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslRaise.h"

#include "BlueprintDslGraphForms.h"
#include "BlueprintDslShared.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "GraphDsl/DslCommentHeader.h"
#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/GraphDslPropertyCodec.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslRefs.h"

// Statement printing: control-flow regions, call statements, anchors, and comment headers.

namespace UE::GraphDsl::BlueprintDsl
{
	// Entry parameters omit empty, zero, false, null-object, and empty-container defaults.
	bool ShouldEmitParamDefault(const FBlueprintDslPinInfo& Pin)
	{
		if (!Pin.HasValue())
		{
			return false;
		}
		if (!Pin.StringTableId.IsEmpty())
		{
			return true;
		}
		const FString& Value = Pin.Value;
		const bool bStringLike = Pin.Facts.Category == EBpPinCategory::String
			|| Pin.Facts.Category == EBpPinCategory::Text || Pin.Facts.Category == EBpPinCategory::Name;
		if (!bStringLike && (Value.Equals(TEXT("None"), ESearchCase::CaseSensitive)
			|| Value.Equals(TEXT("()"), ESearchCase::CaseSensitive)))
		{
			return false;
		}
		const FDslForm Rendered = PinDefaultForm(Value, Pin.TypeId, Pin.Facts);
		if (Pin.Facts.Struct && !Pin.Facts.IsContainer())
		{
			// A struct's zero is its constructed value, the same one K2 autogenerates for the pin.
			Props::FStructScratch Zero(*Pin.Facts.Struct);
			FDslForm ZeroForm;
			return Props::ReadStructValue(Pin.Facts.Struct, Zero.Get(), ZeroForm) != Props::EReadResult::Value
				|| !Rendered.Equals(ZeroForm);
		}
		switch (Rendered.Kind)
		{
		case EDslFormKind::Bool:
			return Rendered.bBoolValue;
		case EDslFormKind::Int:
			return Rendered.IntValue != 0;
		case EDslFormKind::Float:
			return Rendered.FloatValue != 0.0;
		default:
			return true;
		}
	}

	void FBlueprintDslRaise::EmitDeferredSplitChains(FNodeKey StmtNode, FEmitState& State)
	{
		if (State.Ctx->DeferredSplitKeys.IsEmpty() && State.Ctx->DeferredStmtChainKeys.IsEmpty())
		{
			return;
		}
		TSet<FOutKey> Closure;
		TSet<FOutKey> ExecReads;
		for (const FBlueprintDslPinInfo* Pin : DataIns(InfoFor(StmtNode)))
		{
			WalkPureInputsOf(*Pin, Closure, &ExecReads);
		}
		// Emit statement-bound Break chains before deferred producers that may read their leaves.
		if (!State.Ctx->DeferredStmtChainKeys.IsEmpty())
		{
			const TSet<FOutKey> StmtHits = ExecReads.Intersect(State.Ctx->DeferredStmtChainKeys);
			for (int32 ChainIdx = 0; !StmtHits.IsEmpty() && ChainIdx < State.Ctx->DeferredStmtChains.Num();)
			{
				const FDecompileCtx::FDeferredStmtChain& Chain = State.Ctx->DeferredStmtChains[ChainIdx];
				const bool bHit = Chain.LeafKeys.ContainsByPredicate(
					[&StmtHits](const FOutKey& Key) { return StmtHits.Contains(Key); });
				if (!bHit)
				{
					++ChainIdx;
					continue;
				}
				const FNodeKey ChainNode = Chain.Node;
				auto IsNeeded = [&State, ChainNode](int32 SeamIdx)
				{
					return State.Ctx->NeededOutputs && State.Ctx->NeededOutputs->Contains(FOutKey(ChainNode, SeamIdx));
				};
				TArray<FDslForm> ChainBinds;
				if (!AppendBreakChain(ChainNode, InfoFor(ChainNode), *Chain.RootPin,
					LocalName(Chain.RootName), IsNeeded, State.Bindings, ChainBinds))
				{
					return; // AppendBreakChain recorded the failure.
				}
				for (FDslForm& Bind : ChainBinds)
				{
					State.Emit(MoveTemp(Bind));
				}
				for (const FOutKey& Key : Chain.LeafKeys)
				{
					State.Ctx->DeferredStmtChainKeys.Remove(Key);
				}
				State.Ctx->DeferredStmtChains.RemoveAt(ChainIdx);
			}
		}
		if (State.Ctx->DeferredSplitKeys.IsEmpty())
		{
			return;
		}
		const TSet<FOutKey> Hits = Closure.Intersect(State.Ctx->DeferredSplitKeys);
		if (Hits.IsEmpty())
		{
			return;
		}
		// Emit deferred producers where all required loop values are in scope.
		for (const FOutKey& Key : TopoSortHoisted(Hits))
		{
			if (!State.Ctx->DeferredSplitKeys.Contains(Key))
			{
				continue; // Another output key already emitted this node.
			}
			TSet<FOutKey> NodeKeys;
			for (const FOutKey& Deferred : State.Ctx->DeferredSplitKeys)
			{
				if (Deferred.Key == Key.Key)
				{
					NodeKeys.Add(Deferred);
				}
			}
			for (FDslForm& Bind : EmitGroupedHoist(Key.Key, NodeKeys, State.Bindings))
			{
				State.Emit(MoveTemp(Bind));
			}
			if (bFailed)
			{
				return;
			}
			for (const FOutKey& Emitted : NodeKeys)
			{
				State.Ctx->DeferredSplitKeys.Remove(Emitted);
			}
		}
	}

	TArray<FString> FBlueprintDslRaise::CommentHeaderLines(FNodeKey Box)
	{
		const FBlueprintDslCommentBox* Record = Snapshot.BoxFor(Box);
		if (!Record)
		{
			return {};
		}
		if (!Record->Info.bSuccess)
		{
			// Ignore unreadable boxes unless execution reaches one of their members.
			Fail(ErrorCodes::CommentBoxFailed, EGraphDslErrorKind::Internal, Record->Info.Error);
			return {};
		}
		return BuildCommentHeaderLines(Record->Info.Text, Record->Info.Color, Record->Info.FontSize,
			BpDefaultCommentColor, Record->Depth);
	}

	void FBlueprintDslRaise::QueueBoxHeaders(const FBlueprintDslRegionStmt& Stmt, FEmitState& State)
	{
		// Queue reroute boxes first, then the statement's boxes from outermost to innermost.
		auto QueueBox = [this, &State](const FNodeKey Box)
		{
			if (!State.Ctx->EmittedSections.Contains(Box))
			{
				State.Ctx->EmittedSections.Add(Box);
				State.Headers.Queue(CommentHeaderLines(Box));
			}
		};
		for (const FNodeKey Box : Stmt.PreBoxOpens)
		{
			QueueBox(Box);
		}
		if (const TArray<FNodeKey>* Boxes = Snapshot.BoxesFor(Stmt.Node))
		{
			for (const FNodeKey Box : *Boxes)
			{
				QueueBox(Box);
			}
		}
	}

	void FBlueprintDslRaise::AppendStmtMeta(const FBlueprintDslRegionStmt& Stmt, FDslForm& Form)
	{
		/** Call-shaped statements carry these on the call form beside other call metadata;
		 *  control statements carry them at the end of their own form. */
		if (const FString* Label = GotoLabels.Find(Stmt.Node))
		{
			Meta::AppendLabel(Form.Items, *Label);
		}
		if (Stmt.ArrivalIdx != INDEX_NONE)
		{
			Meta::AppendVia(Form.Items, InfoFor(Stmt.Node).InputPins[Stmt.ArrivalIdx].Name);
		}
	}

	void FBlueprintDslRaise::PrintStmts(const TArray<FBlueprintDslRegionStmt>& Stmts, FEmitState& State, const FStmtRun* Outer)
	{
		for (int32 Index = 0; Index < Stmts.Num(); ++Index)
		{
			if (bFailed)
			{
				return;
			}
			PrintStmt(FStmtRun{ &Stmts, Index, Outer }, State);
		}
	}

	void FBlueprintDslRaise::PrintStmt(const FStmtRun& Run, FEmitState& State)
	{
		const FBlueprintDslRegionStmt& Stmt = (*Run.Stmts)[Run.Index];
		// Re-entry leaves carry only headers encountered on their incoming wire.
		if (Stmt.Kind == FBlueprintDslRegionStmt::EKind::Break)
		{
			for (const FNodeKey Box : Stmt.PreBoxOpens)
			{
				if (!State.Ctx->EmittedSections.Contains(Box))
				{
					State.Ctx->EmittedSections.Add(Box);
					State.Headers.Queue(CommentHeaderLines(Box));
				}
			}
			State.Emit(FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("break")) }));
			return;
		}
		if (Stmt.Kind == FBlueprintDslRegionStmt::EKind::ReturnCopy)
		{
			for (const FNodeKey Box : Stmt.PreBoxOpens)
			{
				if (!State.Ctx->EmittedSections.Contains(Box))
				{
					State.Ctx->EmittedSections.Add(Box);
					State.Headers.Queue(CommentHeaderLines(Box));
				}
			}
			if (SnapFor(Stmt.Node).Kind == EBlueprintDslNodeKind::Exit)
			{
				EmitExit(InfoFor(Stmt.Node), Stmt.ArrivalIdx, State);
				return;
			}
			EmitReturn(InfoFor(Stmt.Node), State);
			return;
		}
		if (Stmt.Kind == FBlueprintDslRegionStmt::EKind::Goto)
		{
			for (const FNodeKey Box : Stmt.PreBoxOpens)
			{
				if (!State.Ctx->EmittedSections.Contains(Box))
				{
					State.Ctx->EmittedSections.Add(Box);
					State.Headers.Queue(CommentHeaderLines(Box));
				}
			}
			const FString* Label = GotoLabels.Find(Stmt.Node);
			if (!Label)
			{
				Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal,
					TEXT("A goto leaf targets a statement with no allocated label - raise bookkeeping bug."));
				return;
			}
			FDslForm Form = FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("goto")), LocalName(*Label) });
			if (Stmt.ArrivalIdx != INDEX_NONE)
			{
				Meta::AppendVia(Form.Items, InfoFor(Stmt.Node).InputPins[Stmt.ArrivalIdx].Name);
			}
			State.Emit(MoveTemp(Form));
			return;
		}

		QueueBoxHeaders(Stmt, State);
		// Emit statement-scoped Break chains before expressions that read their leaves.
		EmitDeferredSplitChains(Stmt.Node, State);
		EmitLateHoists(Run, State);
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslSnapNode& Record = SnapFor(Stmt.Node);
		const FBlueprintDslNodeInfo& Info = Record.Info;
		// Touch after deferred binds so this node belongs to its own statement form.
		Touch(Stmt.Node);

		/** Anchored nodes (timelines, add-component calls) address an existing node by name and
		 *  take named live-pin arguments; the call form is built here and printed by kind below. */
		const EBpAnchorKind Anchor = Record.Kind == EBlueprintDslNodeKind::Timeline ? EBpAnchorKind::Timeline
			: Record.Kind == EBlueprintDslNodeKind::AddComponent ? EBpAnchorKind::AddComponent
			: IsCollapsedAnchor(Stmt.Node) ? EBpAnchorKind::Collapsed
			: EBpAnchorKind::None;
		TOptional<FDslForm> AnchorCall;
		if (Anchor != EBpAnchorKind::None)
		{
			const FString Name = AnchorNodeName(Anchor, Stmt.Node);
			if (Name.IsEmpty())
			{
				Fail(ErrorCodes::MalformedGraph, EGraphDslErrorKind::Internal, FString::Printf(
					TEXT("Anchored node \"%s\" carries no readable name - graph may be malformed."), *Info.Title));
				return;
			}
			AnchorCall.Emplace(FDslForm::MakeList({ GraphName(AnchorHead(Anchor, Name)) }));
			// A timeline's tracks print as a section ahead of its pin keywords.
			FBlueprintDslTimelineTracks Tracks;
			FDslForm TracksSection;
			if (Anchor == EBpAnchorKind::Timeline && Setup.Ops->GetTimelineTracks(Stmt.Node, Tracks).bSuccess
				&& MakeTracksSection(Tracks, TracksSection))
			{
				AnchorCall->Items.Add(MoveTemp(TracksSection));
			}
			AppendAnchorKeywordArgs(Info, *AnchorCall, State.Bindings);
			if (bFailed)
			{
				return;
			}
			if (Info.Node && !Info.Note.IsEmpty() && Info.bNotePinned)
			{
				Meta::AppendPinned(AnchorCall->Items);
			}
			AppendEnabledStateMeta(Info, *AnchorCall);
		}

		switch (Stmt.Kind)
		{
		case FBlueprintDslRegionStmt::EKind::Composite:
			PrintComposite(Run, Info, State);
			return;
		case FBlueprintDslRegionStmt::EKind::Return:
			if (Record.Kind == EBlueprintDslNodeKind::Exit)
			{
				EmitExit(Info, Stmt.ArrivalIdx, State);
				return;
			}
			EmitReturn(Info, State);
			return;
		case FBlueprintDslRegionStmt::EKind::Branch:
			PrintBranch(Stmt, Info, State);
			return;
		case FBlueprintDslRegionStmt::EKind::Loop:
			switch (Record.Kind)
			{
			case EBlueprintDslNodeKind::ForLoop:
			case EBlueprintDslNodeKind::ForLoopBreak:
				PrintFor(Stmt, Info, State);
				return;
			case EBlueprintDslNodeKind::ForEach:
			case EBlueprintDslNodeKind::ForEachBreak:
				PrintForEach(Stmt, Info, State);
				return;
			default:
				PrintWhile(Stmt, Info, State);
				return;
			}
		case FBlueprintDslRegionStmt::EKind::Switch:
			PrintSwitch(Stmt, Info, State);
			return;
		case FBlueprintDslRegionStmt::EKind::MultiCont:
			PrintMultiExecCall(Stmt, Info, State, AnchorCall.GetPtrOrNull());
			return;
		case FBlueprintDslRegionStmt::EKind::Call:
		default:
			break;
		}
		PrintCallStmt(Stmt, Info, State, AnchorCall.GetPtrOrNull());
	}

	void FBlueprintDslRaise::PrintComposite(const FStmtRun& Run, const FBlueprintDslNodeInfo& Info, FEmitState& State)
	{
		const FBlueprintDslRegionStmt& Stmt = (*Run.Stmts)[Run.Index];
		const FBlueprintDslArm& Inner = Stmt.Arms[0];
		if (Inner.bWired)
		{
			// Collapsed-graph statements appear inline under a header carrying the graph name.
			int32 Depth = CompositeDepthBase;
			if (Depth == 0)
			{
				// Nest composite headers beneath the innermost containing comment box.
				if (const TArray<FNodeKey>* Boxes = Snapshot.BoxesFor(Stmt.Node); Boxes && !Boxes->IsEmpty())
				{
					const FBlueprintDslCommentBox* Innermost = Snapshot.BoxFor(Boxes->Last());
					Depth = Innermost ? Innermost->Depth : Boxes->Num();
				}
			}
			++Depth;
			State.Headers.Queue(BuildCommentHeaderLines(Info.Title, BpDefaultCommentColor,
				DefaultCommentFontSize, BpDefaultCommentColor, Depth));
			TGuardValue<int32> DepthGuard(CompositeDepthBase, Depth);
			// The body prints into this scope, so its run continues with the statements after it.
			PrintStmts(Inner.Body, State, &Run);
		}
	}

	TArray<FDslForm> FBlueprintDslRaise::PrintContForms(const TArray<FBlueprintDslArm>& Arms, FEmitState& State)
	{
		TArray<FDslForm> Children;
		// Sibling continuations share bindings in emission order.
		FBindings Threaded = State.Bindings;
		for (const FBlueprintDslArm& Arm : Arms)
		{
			FEmitState ContState = State.Child();
			ContState.Bindings = Threaded;
			PrintStmts(Arm.Body, ContState);
			Threaded = MoveTemp(ContState.Bindings);
			// Continuation heads are keywords, including numeric pin names such as :0.
			FDslForm Form = FDslForm::MakeList({ KeywordName(Arm.PinName) });
			if (Arm.bPlaceholder)
			{
				// A wired fall-through arm needs a placeholder body.
				Form.Items.Add(Placeholder());
			}
			Form.Items.Append(MoveTemp(ContState.Lines));
			Children.Add(MoveTemp(Form));
		}
		// Continuation-body bindings remain visible after the join.
		State.Bindings = MoveTemp(Threaded);
		return Children;
	}

	void FBlueprintDslRaise::PrintEntrySections(const FBlueprintDslRegionStmt& Stmt, FEmitState& State)
	{
		// A Call-shaped entry statement has nothing wired; the entry body stays empty.
		if (Stmt.Kind != FBlueprintDslRegionStmt::EKind::MultiCont)
		{
			return;
		}
		const FBlueprintDslNodeInfo& Info = InfoFor(Stmt.Node);
		const TArray<FDslName> ContNames = ReserveContNames(Stmt.Node, Info);
		TArray<FDslForm> ContForms = PrintContForms(Stmt.Arms, State);
		ReleaseContNames(ContNames);
		for (FDslForm& Cont : ContForms)
		{
			State.Emit(MoveTemp(Cont));
		}
	}

	void FBlueprintDslRaise::PrintMultiExecCall(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State, const FDslForm* PrebuiltCall)
	{
		FDslForm Call = PrebuiltCall ? *PrebuiltCall : BuildCallForm(Info, State.Bindings);
		AppendStmtMeta(Stmt, Call);

		// Embedded continuations leave no adjacent slot for split-output Break bindings.
		const TArray<FAssignedOutput> Assigned = CollectAssignedOutputs(Stmt.Node, Info, State, nullptr);

		// Reserve after the targets so this node's own outputs keep their plain names.
		const TArray<FDslName> ContNames = ReserveContNames(Stmt.Node, Info);
		TArray<FDslForm> ContForms = PrintContForms(Stmt.Arms, State);
		ReleaseContNames(ContNames);
		FDslForm Form;
		if (!Assigned.IsEmpty())
		{
			Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("bind")),
				BuildBindTargetForm(Assigned), MoveTemp(Call) });
		}
		else
		{
			Form = MoveTemp(Call);
		}
		Form.Items.Append(MoveTemp(ContForms));
		if (!Assigned.IsEmpty())
		{
			// Continuations make the bind ineligible for exact position metadata.
			StampBindIdentity(Form, Info.Node);
		}
		// Node notes are trailing comments on the complete statement form.
		if (Info.Node && !Info.Note.IsEmpty())
		{
			Form.TrailingComment = Refs::EncodeNoteText(Info.Note);
		}
		State.Emit(MoveTemp(Form));
	}

	bool FBlueprintDslRaise::HidesOptionalPins(const FBlueprintDslNodeInfo& Info, EEdGraphPinDirection Side, TArray<FString>& OutMembers)
	{
		OutMembers.Reset();
		if (!Info.Node)
		{
			return false;
		}
		const FBlueprintDslStringsResult Members = Setup.Ops->OptionalPinNames(Info.Node);
		if (!Members.bSuccess)
		{
			Fail(ErrorCodes::PaletteLookupFailed, EGraphDslErrorKind::Internal, Members.Error);
			return false;
		}
		OutMembers = Members.Values;
		/** A split member is visible through its leaves. Use recorded split roots rather than name
		 *  prefixes, which cannot distinguish a root such as "Size" from "Size_Override". */
		const FBlueprintDslSnapNode& Record = SnapFor(Info.Node);
		auto Shown = [&Record, &Info](const FString& Member, EEdGraphPinDirection Direction)
		{
			const TArray<TUniquePtr<FBlueprintDslSplitPin>>& Roots = Direction == EGPD_Input ? Record.InputSplitRoots : Record.OutputSplitRoots;
			const TArray<FBlueprintDslPinInfo>& Pins = Direction == EGPD_Input ? Info.InputPins : Info.OutputPins;
			return Roots.ContainsByPredicate([&Member](const TUniquePtr<FBlueprintDslSplitPin>& Root) { return Root && Root->PinName.Equals(Member, ESearchCase::CaseSensitive); })
				|| Pins.ContainsByPredicate([&Member](const FBlueprintDslPinInfo& Pin) { return Pin.Name.Equals(Member, ESearchCase::IgnoreCase); });
		};
		// Members sit on one side of a node: a Make's are inputs, a Break's outputs.
		const EEdGraphPinDirection Other = Side == EGPD_Input ? EGPD_Output : EGPD_Input;
		bool bHidden = false;
		bool bOnSide = false;
		for (const FString& Member : Members.Values)
		{
			const bool bShownHere = Shown(Member, Side);
			bOnSide |= bShownHere;
			bHidden |= !bShownHere && !Shown(Member, Other);
		}
		return bHidden && bOnSide;
	}

	FDslForm FBlueprintDslRaise::BuildBindTargetForm(const TArray<FAssignedOutput>& Assigned)
	{
		// A bind target is entirely member-qualified or entirely positional.
		const bool bNameMembers = !Assigned.IsEmpty() && !Assigned.ContainsByPredicate(
			[](const FAssignedOutput& Slot) { return Slot.Member.IsEmpty(); });
		if (Assigned.Num() == 1 && !bNameMembers)
		{
			return LocalName(Assigned[0].Name);
		}
		TArray<FDslForm> Items;
		for (const FAssignedOutput& Slot : Assigned)
		{
			if (bNameMembers)
			{
				// (Member name) avoids the keyword-led syntax reserved for exec continuations.
				Items.Add(FDslForm::MakeList({ GraphName(Slot.Member), LocalName(Slot.Name) }));
				continue;
			}
			Items.Add(LocalName(Slot.Name));
		}
		return FDslForm::MakeList(MoveTemp(Items));
	}

	TArray<FBlueprintDslRaise::FAssignedOutput> FBlueprintDslRaise::CollectAssignedOutputs(FNodeKey Node, const FBlueprintDslNodeInfo& Info, FEmitState& State, TArray<FDslForm>* OutFollowUps)
	{
		// Tuple targets require a complete prefix through the last needed top-level output.
		const TArray<FTopSlot> Tops = CollectTopDataOutputs(Node, Info);
		auto IsNeeded = [&State, Node](int32 SeamIdx)
		{
			return State.Ctx->NeededOutputs && State.Ctx->NeededOutputs->Contains(FOutKey(Node, SeamIdx));
		};
		int32 LastNeeded = INDEX_NONE;
		for (int32 TopIdx = 0; TopIdx < Tops.Num(); ++TopIdx)
		{
			const FTopSlot& Top = Tops[TopIdx];
			const bool bTopNeeded = Top.SplitRoot
				? AnySplitLeafNeeded(*Top.SplitRoot, IsNeeded)
				: IsNeeded(Top.SeamIdx);
			if (bTopNeeded)
			{
				LastNeeded = TopIdx;
			}
		}
		/** A node that hides members reshapes when lowering recreates it, so its target names the
		 * members rather than relying on their positions. */
		TArray<FString> OptionalMembers;
		const bool bNameMembers = HidesOptionalPins(Info, EGPD_Output, OptionalMembers);
		auto MemberFor = [&bNameMembers, &OptionalMembers](const FString& PinName) -> FString
		{
			return bNameMembers && OptionalMembers.ContainsByPredicate([&PinName](const FString& Member)
				{ return Member.Equals(PinName, ESearchCase::IgnoreCase); }) ? PinName : FString();
		};
		TArray<FAssignedOutput> Assigned;
		for (int32 TopIdx = 0; TopIdx <= LastNeeded; ++TopIdx)
		{
			const FTopSlot& Top = Tops[TopIdx];
			if (Top.SplitRoot)
			{
				const bool bChainNeeded = AnySplitLeafNeeded(*Top.SplitRoot, IsNeeded);
				const FString RootName = AllocTmpNamed(Top.SplitRoot->PinName, State.Bindings);
				if (bChainNeeded && !OutFollowUps)
				{
					// Embedded continuations defer the Break chain until the first leaf reader.
					FDecompileCtx::FDeferredStmtChain Chain;
					Chain.Node = Node;
					Chain.RootPin = Top.SplitRoot;
					Chain.RootName = RootName;
					TArray<const FBlueprintDslSplitPin*> Stack = { Top.SplitRoot };
					while (!Stack.IsEmpty())
					{
						const FBlueprintDslSplitPin* Cursor = Stack.Pop();
						if (!Cursor->Children.IsEmpty())
						{
							for (const TUniquePtr<FBlueprintDslSplitPin>& Child : Cursor->Children)
							{
								Stack.Add(Child.Get());
							}
							continue;
						}
						if (Cursor->SeamIdx != INDEX_NONE && IsNeeded(Cursor->SeamIdx))
						{
							Chain.LeafKeys.Add(FOutKey(Node, Cursor->SeamIdx));
						}
					}
					for (const FOutKey& Key : Chain.LeafKeys)
					{
						State.Ctx->DeferredStmtChainKeys.Add(Key);
					}
					State.Ctx->DeferredStmtChains.Add(MoveTemp(Chain));
				}
				else if (bChainNeeded
					&& !AppendBreakChain(Node, Info, *Top.SplitRoot, LocalName(RootName),
						IsNeeded, State.Bindings, *OutFollowUps))
				{
					return Assigned;
				}
				Assigned.Add({ RootName, MemberFor(Top.SplitRoot->PinName) });
			}
			else
			{
				const FString Name = AllocTmp(*Top.SeamPin, State.Bindings);
				State.Bindings.Add(FOutKey(Node, Top.SeamIdx), Name);
				RecordStaleName(FOutKey(Node, Top.SeamIdx), Name);
				Assigned.Add({ Name, MemberFor(Top.SeamPin->Name) });
			}
		}
		return Assigned;
	}

	FDslForm FBlueprintDslRaise::BuildCallForm(const FBlueprintDslNodeInfo& Info, FBindings& Bindings)
	{
		const FString TypeId = ResolveEmitTypeId(Info);
		TArray<FDslForm> Args = BuildArgForms(Info, Bindings, nullptr);
		FDslForm Form = FDslForm::MakeList({ GraphName(TypeId) });
		Form.Items.Append(MoveTemp(Args));
		AppendCreateDelegateMeta(Info, Form);
		AppendTerminalTypeMeta(Info, Form, Bindings);
		AppendPureMeta(Info, Form);
		// The call stores pinned state; its enclosing statement stores the note text.
		if (Info.Node && !Info.Note.IsEmpty() && Info.bNotePinned)
		{
			Meta::AppendPinned(Form.Items);
		}
		AppendEnabledStateMeta(Info, Form);
		/** A member write, delegate add/remove/clear, interface message, struct setter, or cast
		 *  is a verb over its reference. */
		if (const TCHAR* Verb = EmitVerbFor(Info))
		{
			Form.Items.Insert(FDslForm::MakeSymbol(Verb), 0);
		}
		return Form;
	}

	void FBlueprintDslRaise::AppendAnchorKeywordArgs(const FBlueprintDslNodeInfo& Info, FDslForm& Call, FBindings& Bindings)
	{
		for (const FBlueprintDslPinInfo* Pin : DataIns(Info))
		{
			if (Pin->ConnectedPins.IsEmpty())
			{
			// Without a type template, only implicit self and trivial defaults are safely omitted.
				if (Names::EqualsNoCase(Pin->Name, TEXT("self"))
					|| !ShouldEmitParamDefault(*Pin))
				{
					continue;
				}
				Call.Items.Add(KeywordName(Pin->KeywordSpelling()));
				Call.Items.Add(DefaultForm(*Pin));
				continue;
			}
			Call.Items.Add(KeywordName(Pin->KeywordSpelling()));
			Call.Items.Add(EmitExpr(*Pin, Bindings));
			if (bFailed)
			{
				return;
			}
		}
	}

	void FBlueprintDslRaise::PrintCallStmt(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State, const FDslForm* PrebuiltCall)
	{
		FDslForm Call = PrebuiltCall ? *PrebuiltCall : BuildCallForm(Info, State.Bindings);
		AppendStmtMeta(Stmt, Call);

		TArray<FDslForm> FollowUps;
		const TArray<FAssignedOutput> Assigned = CollectAssignedOutputs(Stmt.Node, Info, State, &FollowUps);

		if (!Assigned.IsEmpty())
		{
			FDslForm Bind = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("bind")),
				BuildBindTargetForm(Assigned), MoveTemp(Call) });
			StampBindIdentity(Bind, Info.Node);
			if (Info.Node && !Info.Note.IsEmpty())
			{
				Bind.TrailingComment = Refs::EncodeNoteText(Info.Note);
			}
			State.Emit(MoveTemp(Bind));
			// Bind split members before later statements can read them.
			for (FDslForm& FollowUp : FollowUps)
			{
				State.Emit(MoveTemp(FollowUp));
			}
		}
		else
		{
			if (Info.Node && !Info.Note.IsEmpty())
			{
				Call.TrailingComment = Refs::EncodeNoteText(Info.Note);
			}
			State.Emit(MoveTemp(Call));
		}
	}

	void FBlueprintDslRaise::EmitExit(const FBlueprintDslNodeInfo& Info, int32 ArrivalIdx, FEmitState& State)
	{
		// The arrival index names the exec input a flow enters; INDEX_NONE is the first one.
		const int32 ArrivalPin = ArrivalIdx == INDEX_NONE ? FirstExecInputIndex(Info) : ArrivalIdx;
		if (!Info.InputPins.IsValidIndex(ArrivalPin))
		{
			Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal,
				TEXT("A flow enters an exit tunnel through no exec input - raise bookkeeping bug."));
			return;
		}
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(ExitHead), FDslForm::MakeExternalName(Info.InputPins[ArrivalPin].Name) });
		AppendAnchorKeywordArgs(Info, Form, State.Bindings);
		if (!bFailed)
		{
			State.Emit(MoveTemp(Form));
		}
	}

	void FBlueprintDslRaise::EmitReturn(const FBlueprintDslNodeInfo& Info, FEmitState& State)
	{
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("return")) });
		for (const FInputSlot& Slot : InputSlots(Info, DataIns(Info)))
		{
			Form.Items.Add(SlotForm(Info, Slot, State.Bindings, nullptr));
			if (bFailed)
			{
				return;
			}
		}
		/** A trailing '_' says nothing a shorter (return) does not already say, and a write leaves
		 *  the pins it was not given at their defaults. */
		while (Form.Items.Num() > 1 && IsSymbolNamed(Form.Items.Last(), TEXT("_")))
		{
			Form.Items.Pop();
		}
		State.Emit(MoveTemp(Form));
	}

	void FBlueprintDslRaise::PrintBranch(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State)
	{
		const FBlueprintDslPinInfo* CondPin = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (Pin.Name.Equals(PinCondition, ESearchCase::CaseSensitive))
			{
				CondPin = &Pin;
				break;
			}
		}
		FDslForm CondExpr = CondPin ? EmitExpr(*CondPin, State.Bindings) : FDslForm::MakeBool(true);

		const FBlueprintDslArm& ThenArm = Stmt.Arms[0];
		const FBlueprintDslArm& ElseArm = Stmt.Arms[1];

		if (Stmt.bFlip)
		{
		// Flip an empty then arm so the populated branch remains the direct body.
			FEmitState FlippedState = State.Child();
			PrintStmts(ElseArm.Body, FlippedState);
			// Branch bindings remain visible after the join.
			State.Bindings = FlippedState.Bindings;
			FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("if")), InvertExpr(CondExpr) });
			AppendStmtMeta(Stmt, Form);
			Form.Items.Append(MoveTemp(FlippedState.Lines));
			State.Emit(MoveTemp(Form));
			return;
		}

		FEmitState ThenState = State.Child();
		PrintStmts(ThenArm.Body, ThenState);
		State.Bindings = ThenState.Bindings;

		auto AppendThenChildren = [&ThenState](FDslForm& Form)
		{
			if (ThenState.Lines.IsEmpty())
			{
				Form.Items.Add(Placeholder());
			}
			else
			{
				Form.Items.Append(MoveTemp(ThenState.Lines));
			}
		};

		if (!Stmt.Elifs.IsEmpty())
		{
			FDslForm ElifForm = PrintElifForm(Stmt, 0, State);
			FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("if")), MoveTemp(CondExpr) });
			AppendStmtMeta(Stmt, Form);
			AppendThenChildren(Form);
			Form.Items.Add(MoveTemp(ElifForm));
			State.Emit(MoveTemp(Form));
			return;
		}
		// A wired else that exits this region needs an explicit placeholder to preserve the edge.
		if (ElseArm.bWired && !ElseArm.bToJoin)
		{
			FEmitState ElseState = State.Child();
			PrintStmts(ElseArm.Body, ElseState);
			State.Bindings = ElseState.Bindings;
			FDslForm ElseForm = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("else")) });
			if (ElseState.Lines.IsEmpty())
			{
				ElseForm.Items.Add(Placeholder());
			}
			else
			{
				ElseForm.Items.Append(MoveTemp(ElseState.Lines));
			}
			FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("if")), MoveTemp(CondExpr) });
			AppendStmtMeta(Stmt, Form);
			AppendThenChildren(Form);
			Form.Items.Add(MoveTemp(ElseForm));
			State.Emit(MoveTemp(Form));
			return;
		}
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("if")), MoveTemp(CondExpr) });
		AppendStmtMeta(Stmt, Form);
		AppendThenChildren(Form);
		State.Emit(MoveTemp(Form));
	}

	FDslForm FBlueprintDslRaise::PrintElifForm(const FBlueprintDslRegionStmt& Stmt, int32 ElifIdx, FEmitState& State)
	{
		// Elif bindings remain visible after the folded branch.
		const FBlueprintDslElif& Elif = Stmt.Elifs[ElifIdx];
		Touch(Elif.Node);
		const FBlueprintDslNodeInfo& Info = InfoFor(Elif.Node);
		const FBlueprintDslPinInfo* CondPin = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (Pin.Name.Equals(PinCondition, ESearchCase::CaseSensitive))
			{
				CondPin = &Pin;
				break;
			}
		}
		FDslForm CondExpr = CondPin ? EmitExpr(*CondPin, State.Bindings) : FDslForm::MakeBool(true);

		FEmitState ThenState = State.Child();
		PrintStmts(Elif.Then.Body, ThenState);
		State.Bindings = ThenState.Bindings;
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("elif")), MoveTemp(CondExpr) });
		if (ThenState.Lines.IsEmpty())
		{
			Form.Items.Add(Placeholder());
		}
		else
		{
			Form.Items.Append(MoveTemp(ThenState.Lines));
		}

		if (ElifIdx + 1 < Stmt.Elifs.Num())
		{
			Form.Items.Add(PrintElifForm(Stmt, ElifIdx + 1, State));
			return Form;
		}
		// Attach the terminal else to the last elif.
		const FBlueprintDslArm& ElseArm = Stmt.Arms[1];
		if (ElseArm.bWired && !ElseArm.bToBoundary)
		{
			FEmitState ElseState = State.Child();
			PrintStmts(ElseArm.Body, ElseState);
			State.Bindings = ElseState.Bindings;
			FDslForm ElseForm = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("else")) });
			if (ElseState.Lines.IsEmpty())
			{
				ElseForm.Items.Add(Placeholder());
			}
			else
			{
				ElseForm.Items.Append(MoveTemp(ElseState.Lines));
			}
			Form.Items.Add(MoveTemp(ElseForm));
		}
		return Form;
	}

	TArray<FDslForm> FBlueprintDslRaise::PrintLoopBodyLines(const FBlueprintDslArm& BodyArm, FEmitState& State)
	{
		// Loop-body bindings remain local; post-loop reads require stale references.
		FEmitState BodyState = State.Child();
		PrintStmts(BodyArm.Body, BodyState);
		if (BodyState.Lines.IsEmpty())
		{
			return { Placeholder() };
		}
		return BodyState.Lines;
	}

	void FBlueprintDslRaise::PrintFor(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State)
	{
		const FBlueprintDslPinInfo* FirstPin = nullptr;
		const FBlueprintDslPinInfo* LastPin = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (Pin.Name.Equals(PinFirstIndex, ESearchCase::CaseSensitive) && !FirstPin)
			{
				FirstPin = &Pin;
			}
			if (Pin.Name.Equals(PinLastIndex, ESearchCase::CaseSensitive) && !LastPin)
			{
				LastPin = &Pin;
			}
		}
		FDslForm FirstExpr = FirstPin ? EmitExpr(*FirstPin, State.Bindings) : FDslForm::MakeInt(0);
		const FDslForm LastExpr = LastPin ? EmitExpr(*LastPin, State.Bindings) : FDslForm::MakeInt(0);
		bool bUnwrapped = false;
		FDslForm Unwrapped = LastPin ? UnwrapDec(*LastPin, State.Bindings, bUnwrapped) : FDslForm();
		FDslForm StopExpr = bUnwrapped ? MoveTemp(Unwrapped) : IncrementExpr(LastExpr);

		FString IdxVar = TEXT("_");
		TOptional<FOutKey> IdxKey;
		for (int32 OutIdx = 0; OutIdx < Info.OutputPins.Num(); ++OutIdx)
		{
			const FBlueprintDslPinInfo& Pin = Info.OutputPins[OutIdx];
			if (Pin.Name.Equals(PinIndex, ESearchCase::CaseSensitive))
			{
				const FOutKey Key(Stmt.Node, OutIdx);
				if (State.Ctx->NeededOutputs && State.Ctx->NeededOutputs->Contains(Key))
				{
					IdxVar = AllocTmp(Pin, State.Bindings);
					State.Bindings.Add(Key, IdxVar);
					RecordStaleName(Key, IdxVar);
					IdxKey = Key;
				}
				break;
			}
		}

		FDslForm Range = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("range")) });
		if (!(FirstExpr.Kind == EDslFormKind::Int && FirstExpr.IntValue == 0))
		{
			Range.Items.Add(MoveTemp(FirstExpr));
		}
		Range.Items.Add(MoveTemp(StopExpr));
		FDslForm Form = FDslForm::MakeList({
			FDslForm::MakeSymbol(TEXT("for")), LocalName(IdxVar), MoveTemp(Range) });
		AppendStmtMeta(Stmt, Form);
		Form.Items.Append(PrintLoopBodyLines(Stmt.Arms[0], State));
		// Remove loop bindings after the body; deferred references retain their recorded names.
		if (IdxKey.IsSet())
		{
			State.Bindings.Remove(IdxKey.GetValue());
		}
		State.Emit(MoveTemp(Form));
	}

	void FBlueprintDslRaise::PrintForEach(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State)
	{
		const FBlueprintDslPinInfo* ArrayPin = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (Pin.Name.Equals(PinArray, ESearchCase::CaseSensitive))
			{
				ArrayPin = &Pin;
				break;
			}
		}
		FDslForm ArrayExpr = ArrayPin ? EmitExpr(*ArrayPin, State.Bindings) : Placeholder();

		FString ElemVar = TEXT("_");
		FString IdxVar;
		TArray<FOutKey> LoopKeys;
		for (int32 OutIdx = 0; OutIdx < Info.OutputPins.Num(); ++OutIdx)
		{
			const FBlueprintDslPinInfo& Pin = Info.OutputPins[OutIdx];
			const bool bElement = Pin.Name.Equals(PinArrayElement, ESearchCase::CaseSensitive);
			const bool bIndex = Pin.Name.Equals(PinArrayIndex, ESearchCase::CaseSensitive);
			if (!bElement && !bIndex)
			{
				continue;
			}
			const FOutKey Key(Stmt.Node, OutIdx);
			if (State.Ctx->NeededOutputs && State.Ctx->NeededOutputs->Contains(Key))
			{
				// Include the index in the loop binding only when it is read.
				FString& Var = bElement ? ElemVar : IdxVar;
				Var = AllocTmp(Pin, State.Bindings);
				State.Bindings.Add(Key, Var);
				RecordStaleName(Key, Var);
				LoopKeys.Add(Key);
			}
		}

		// Bind split loop elements at their hidden parent and expose the needed leaves.
		TArray<FDslForm> ChainBinds;
		if (ElemVar.Equals(TEXT("_"), ESearchCase::CaseSensitive))
		{
			const FBlueprintDslSnapNode& Record = SnapFor(Stmt.Node);
			const FBlueprintDslSplitPin* ElemRoot = nullptr;
			for (int32 Index = 0; Index < Info.OutputPins.Num(); ++Index)
			{
				const FBlueprintDslSplitPin* const* Root = Record.OutputLeafRoot.Find(Index);
				if (Root && (*Root)->PinName.Equals(PinArrayElement, ESearchCase::CaseSensitive))
				{
					ElemRoot = *Root;
					break;
				}
			}
			const FNodeKey Node = Stmt.Node;
			auto IsNeeded = [&State, Node](int32 SeamIdx)
			{
				return State.Ctx->NeededOutputs && State.Ctx->NeededOutputs->Contains(FOutKey(Node, SeamIdx));
			};
			if (ElemRoot && AnySplitLeafNeeded(*ElemRoot, IsNeeded))
			{
				TSet<FOutKey> PreKeys;
				for (const TPair<FOutKey, FString>& Pair : State.Bindings)
				{
					if (Pair.Key.Key == Stmt.Node)
					{
						PreKeys.Add(Pair.Key);
					}
				}
				ElemVar = AllocTmpNamed(ElemRoot->PinName, State.Bindings);
				if (!AppendBreakChain(Stmt.Node, Info, *ElemRoot, LocalName(ElemVar), IsNeeded, State.Bindings, ChainBinds))
				{
					return;
				}
				// Break-chain leaf bindings share the loop variable's body scope.
				for (const TPair<FOutKey, FString>& Pair : State.Bindings)
				{
					if (Pair.Key.Key == Stmt.Node && !PreKeys.Contains(Pair.Key))
					{
						LoopKeys.Add(Pair.Key);
					}
				}
			}
		}

		FDslForm VarForm = IdxVar.IsEmpty()
			? LocalName(ElemVar)
			: FDslForm::MakeList({ LocalName(ElemVar), LocalName(IdxVar) });
		FDslForm Form = FDslForm::MakeList({
			FDslForm::MakeSymbol(TEXT("for")), MoveTemp(VarForm), MoveTemp(ArrayExpr) });
		AppendStmtMeta(Stmt, Form);
		Form.Items.Append(MoveTemp(ChainBinds));
		Form.Items.Append(PrintLoopBodyLines(Stmt.Arms[0], State));
		// Loop variables leave scope after the body.
		for (const FOutKey& LoopKey : LoopKeys)
		{
			State.Bindings.Remove(LoopKey);
		}
		State.Emit(MoveTemp(Form));
	}

	void FBlueprintDslRaise::PrintSwitch(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State)
	{
		UE::BlueprintReferences::EReferenceVerb SwitchVerb;
		FString SwitchHead;
		SplitTypeId(Info.TypeId, SwitchVerb, SwitchHead);
		const FString Alias = FindSwitchAlias(SwitchHead);
		const FString TypeId = !Alias.IsEmpty() ? Alias : SwitchHead;
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);
		FDslForm ValExpr = !Ins.IsEmpty() ? EmitExpr(*Ins[0], State.Bindings) : Placeholder();

		FDslForm Form = FDslForm::MakeList({
			FDslForm::MakeSymbol(TEXT("switch")), GraphName(TypeId), MoveTemp(ValExpr) });
		AppendStmtMeta(Stmt, Form);
		Form.Items.Append(PrintContForms(Stmt.Arms, State));
		State.Emit(MoveTemp(Form));
	}

	void FBlueprintDslRaise::PrintWhile(const FBlueprintDslRegionStmt& Stmt, const FBlueprintDslNodeInfo& Info, FEmitState& State)
	{
		const FBlueprintDslPinInfo* CondPin = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (Pin.Name.Equals(PinCondition, ESearchCase::CaseSensitive))
			{
				CondPin = &Pin;
				break;
			}
		}
		FDslForm CondExpr = CondPin ? EmitExpr(*CondPin, State.Bindings) : FDslForm::MakeBool(true);
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("while")), MoveTemp(CondExpr) });
		AppendStmtMeta(Stmt, Form);
		Form.Items.Append(PrintLoopBodyLines(Stmt.Arms[0], State));
		State.Emit(MoveTemp(Form));
	}
}
