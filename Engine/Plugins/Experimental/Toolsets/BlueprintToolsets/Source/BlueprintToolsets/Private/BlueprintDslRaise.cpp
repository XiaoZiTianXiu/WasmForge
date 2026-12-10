// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslRaise.h"

#include "BlueprintDslGraphForms.h"
#include "BlueprintDslShared.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraphSchema_K2.h"
#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslNames.h"
#include "K2Node_ActorBoundEvent.h"
#include "K2Node_Composite.h"
#include "K2Node_Literal.h"
#include "K2Node_Self.h"
#include "K2Node_Tunnel.h"

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		// Control character reserved for temporary stale-reference fixups.
		constexpr TCHAR StaleFixupMarker = TEXT('\x01');

		// VisitedGraphs ends the walk on a corrupt asset whose collapsed graphs contain each other.
		void CollectLevelActorReferences(const UEdGraph& Graph, const FString& Label,
			const TSet<const UEdGraphNode*>* ScopeNodes, TSet<const UEdGraph*>& VisitedGraphs, TArray<FString>& OutReferences)
		{
			bool bAlreadyVisited = false;
			VisitedGraphs.Add(&Graph, &bAlreadyVisited);
			if (bAlreadyVisited)
			{
				return;
			}
			for (const UEdGraphNode* Node : Graph.Nodes)
			{
				if (!Node)
				{
					continue;
				}
				const bool bInScope = !ScopeNodes || ScopeNodes->Contains(Node);
				if (bInScope && (Node->IsA<UK2Node_Literal>() || Node->IsA<UK2Node_ActorBoundEvent>()))
				{
					OutReferences.Add(FString::Printf(TEXT("%s: %s"), *Label, *Node->GetNodeTitle(ENodeTitleType::ListView).ToString()));
				}
				else if (const UK2Node_Composite* Composite = Cast<UK2Node_Composite>(Node); Composite && Composite->BoundGraph)
				{
					// A scoped entry can sit inside a collapsed graph whose composite is outside the scope.
					CollectLevelActorReferences(*Composite->BoundGraph,
						FString::Printf(TEXT("%s/%s"), *Label, *Composite->BoundGraph->GetName()), bInScope ? nullptr : ScopeNodes, VisitedGraphs, OutReferences);
				}
			}
		}

		/** The references that feed a scoped collapsed graph's inputs from outside it: the data its
		 *  composite takes, followed upstream and out through any enclosing collapsed graphs. */
		void CollectOutsideFeeders(const TSet<const UEdGraphNode*>& ScopeNodes, TArray<FString>& OutReferences)
		{
			TArray<const UEdGraphNode*> Pending;
			for (const UEdGraphNode* Node : ScopeNodes)
			{
				const UK2Node_Tunnel* Tunnel = Cast<UK2Node_Tunnel>(Node);
				if (Tunnel && !Tunnel->IsA<UK2Node_Composite>() && Cast<UK2Node_Composite>(Tunnel->OutputSourceNode))
				{
					Pending.Add(Tunnel->OutputSourceNode);
				}
			}
			TSet<const UEdGraphNode*> Visited;
			while (!Pending.IsEmpty())
			{
				const UEdGraphNode* Node = Pending.Pop();
				if (!Node || Visited.Contains(Node))
				{
					continue;
				}
				Visited.Add(Node);
				if (Node->IsA<UK2Node_Literal>() || Node->IsA<UK2Node_ActorBoundEvent>())
				{
					const UEdGraph* Graph = Node->GetGraph();
					OutReferences.Add(FString::Printf(TEXT("%s: %s"), Graph ? *Graph->GetName() : TEXT(""),
						*Node->GetNodeTitle(ENodeTitleType::ListView).ToString()));
				}
				const UK2Node_Tunnel* Tunnel = Cast<UK2Node_Tunnel>(Node);
				if (Tunnel && !Tunnel->IsA<UK2Node_Composite>() && Cast<UK2Node_Composite>(Tunnel->OutputSourceNode))
				{
					Pending.Add(Tunnel->OutputSourceNode);
				}
				for (const UEdGraphPin* Pin : Node->Pins)
				{
					if (!Pin || Pin->Direction != EGPD_Input || Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
					{
						continue;
					}
					for (const UEdGraphPin* Linked : Pin->LinkedTo)
					{
						Pending.Add(Linked ? Linked->GetOwningNodeUnchecked() : nullptr);
					}
				}
			}
		}
	}

	bool CheckNoLevelActorReferences(TConstArrayView<const UEdGraph*> Graphs, const TSet<const UEdGraphNode*>* ScopeNodes, FGraphDslError& OutError)
	{
		TArray<FString> References;
		TArray<FString> ReferencingGraphs;
		TSet<const UEdGraph*> VisitedGraphs;
		for (const UEdGraph* Graph : Graphs)
		{
			if (Graph)
			{
				const int32 NumBefore = References.Num();
				CollectLevelActorReferences(*Graph, Graph->GetName(), ScopeNodes, VisitedGraphs, References);
				if (References.Num() > NumBefore)
				{
					ReferencingGraphs.Add(FString::Printf(TEXT("\"%s\""), *Graph->GetName()));
				}
			}
		}
		if (ScopeNodes)
		{
			CollectOutsideFeeders(*ScopeNodes, References);
		}
		if (References.IsEmpty())
		{
			return true;
		}
		OutError = FGraphDslError::Make(ErrorCodes::LevelActorReference, EGraphDslErrorKind::BadArgs, FString::Printf(
			TEXT("Level actor references (actor literals and actor-bound events) have no Graph DSL representation yet; edit %s %s in the Blueprint editor: %s"),
			ReferencingGraphs.Num() == 1 ? TEXT("graph") : TEXT("graphs"), *FString::Join(ReferencingGraphs, TEXT(", ")),
			*FString::Join(References, TEXT(", "))));
		return false;
	}

	// Add position metadata only where the diff planner can edit the bind precisely.
	void StampBindIdentity(FDslForm& Bind, const UEdGraphNode* Node)
	{
		if (!Node)
		{
			return;
		}
		StampNodeId(Bind, *Node);
		if (Bind.Items.Num() == 3
			&& IsSymbolForm(Bind.Items[1]) && !Bind.Items[1].IsKeyword()
			&& Bind.Items[2].Kind == EDslFormKind::List)
		{
			Meta::AppendPos(Bind.Items[2].Items, FIntPoint(Node->NodePosX, Node->NodePosY));
		}
	}

	FBlueprintDslRaise::FEmitState FBlueprintDslRaise::FEmitState::Child() const
	{
		FEmitState Result;
		Result.Bindings = Bindings;
		Result.Ctx = Ctx;
		return Result;
	}

	void FBlueprintDslRaise::FEmitState::Emit(FDslForm&& Form)
	{
		Headers.Attach(Form);
		Lines.Add(MoveTemp(Form));
		if (Recorder)
		{
			Recorder->RecordRootFormEmitted(Lines.Num() - 1);
		}
	}

	void FBlueprintDslRaise::Touch(FNodeKey Node)
	{
		if (RecordEntry == nullptr || Node == nullptr
			|| RecordSeen.Contains(Node) || RecordEntryNodes.Contains(Node))
		{
			return;
		}
		// Knots are wire cosmetics and cannot own emitted forms or comment membership.
		if (SnapFor(Node).Kind == EBlueprintDslNodeKind::Knot)
		{
			return;
		}
		RecordSeen.Add(Node);
		RecordPending.Add(Node);
	}

	void FBlueprintDslRaise::RecordRootFormEmitted(int32 LineIndex)
	{
		if (RecordEntry == nullptr)
		{
			return;
		}
		const int32 FormIndex = RecordBodyBase + LineIndex;
		if (RecordEntry->FormNodes.Num() <= FormIndex)
		{
			RecordEntry->FormNodes.SetNum(FormIndex + 1);
		}
		RecordEntry->FormNodes[FormIndex].Append(RecordPending);
		RecordPending.Reset();
	}

	FBlueprintDslRaise::FBlueprintDslRaise(const FSetup& InSetup)
		: Setup(InSetup)
	{
	}

	void FBlueprintDslRaise::Fail(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message)
	{
		// Report distinct failures from all entries in one response.
		bFailed = true;
		const bool bSeen = FailItems.ContainsByPredicate(
			[&Message](const FRaiseFailItem& Existing)
			{
				return Existing.Message.Equals(Message, ESearchCase::CaseSensitive);
			});
		if (bSeen)
		{
			return;
		}
		if (FailItems.Num() >= MaxFailItems)
		{
			++SuppressedFails;
			return;
		}
		FailItems.Add(FRaiseFailItem{ ErrorCode, Kind, Message });
	}

	FString FBlueprintDslRaise::EntryLabel(FNodeKey Node)
	{
		return EntryLabelFor(InfoFor(Node));
	}

	TArray<FBlueprintDslRaise::FNodeKey> FBlueprintDslRaise::FindEntryNodes()
	{
		TArray<FNodeKey> Result;
		/** An event placed inside a collapsed graph is an entry like any other: the collapsed
		 *  graph is only a visual grouping and dissolves on write, so it prints top-level. */
		for (const TArray<UEdGraphNode*>* Nodes : { &Snapshot.MainNodes(), &Snapshot.InnerNodes() })
		{
			for (UEdGraphNode* Node : *Nodes)
			{
				const FBlueprintDslSnapNode& Record = SnapFor(Node);
				if (Record.Kind == EBlueprintDslNodeKind::Return || Record.Kind == EBlueprintDslNodeKind::Tunnel)
				{
					continue;
				}
				// Composite-like nodes are never entries, even when malformed pin shapes resemble one.
				if (Record.Kind == EBlueprintDslNodeKind::Composite || Record.Kind == EBlueprintDslNodeKind::MathExpression)
				{
					continue;
				}
				// Placeholder events the editor places never read: nothing in their chain is the author's.
				if (Record.bHasExecOut && !Record.bHasExecIn && !LinksOnlyGhostNodes(*Node))
				{
					Result.Add(Node);
				}
				// A macro's or collapsed graph's own entry tunnel is its entry even with no exec output.
				else if (Node->GetGraph() == Setup.Graph && IsTunnelEntryInfo(Record.Info))
				{
					Result.Add(Node);
				}
			}
		}
		return Result;
	}

	TSet<FBlueprintDslRaise::FOutKey> FBlueprintDslRaise::CollectNeededOutputs(const TArray<FNodeKey>& EntryNodes)
	{
		TSet<FOutKey> Needed;
		TSet<FNodeKey> Visited;
		TArray<FNodeKey> Queue = EntryNodes; // FIFO queue
		int32 QueueHead = 0;
		while (QueueHead < Queue.Num())
		{
			const FNodeKey Node = Queue[QueueHead++];
			if (Visited.Contains(Node))
			{
				continue;
			}
			Visited.Add(Node);
			const FBlueprintDslSnapNode& Record = SnapFor(Node);
			const FBlueprintDslNodeInfo& Info = Record.Info;
			// Collapsed graphs contribute their inner execution chain to the enclosing entry.
			if (const FBlueprintDslCompositeRegion* Region = Snapshot.RegionFor(Node))
			{
				if (Region->InnerStart)
				{
					Queue.Add(Region->InnerStart);
				}
			}
			if (Record.bHasExecIn && Record.bHasExecOut)
			{
				for (int32 Index = 0; Index < Info.OutputPins.Num(); ++Index)
				{
					const FBlueprintDslPinInfo& Pin = Info.OutputPins[Index];
					if (IsExecPin(Pin) || Pin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive))
					{
						continue;
					}
					if (!Pin.ConnectedPins.IsEmpty())
					{
						// Composite outputs use the producer behind the exit tunnel.
						if (const FBlueprintDslDataSource* Redirect = Snapshot.OutKeyRedirectFor(Node, Index))
						{
							if (Redirect->Kind == FBlueprintDslDataSource::EKind::Producer)
							{
								Needed.Add(FOutKey(Redirect->Node, Redirect->OutputIdx));
							}
						}
						else
						{
							Needed.Add(FOutKey(Node, Index));
						}
					}
				}
			}
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty())
				{
					Queue.Add(Pin.ConnectedPins[0].Node);
				}
			}
		}
		return Needed;
	}

	FString FBlueprintDslRaise::AllocTmp(const FBlueprintDslPinInfo& Pin, const FBindings& Bindings)
	{
		return AllocTmpNamed(Pin.KeywordSpelling(), Bindings);
	}

	FString FBlueprintDslRaise::AllocTmpNamed(const FString& PinName, const FBindings& Bindings)
	{
		// Continuation scopes share one entry-wide binding namespace.
		const FString Base = TEXT("_") + SanitizePinName(PinName);
		TSet<FDslName> Used = AllocatedTmpNames;
		for (const TPair<FOutKey, FString>& Pair : Bindings)
		{
			Used.Add(FDslName(Pair.Value));
		}
		const FString Name = Names::UniquifyName(Base,
			[&Used](const FString& Candidate) { return Used.Contains(FDslName(Candidate)); },
			/*bClampToNameSize*/ false);
		AllocatedTmpNames.Add(FDslName(Name));
		return Name;
	}

	TArray<FDslName> FBlueprintDslRaise::ReserveContNames(FNodeKey Node, const FBlueprintDslNodeInfo& Info)
	{
		TArray<FDslName> Reserved;
		for (const FTopSlot& Top : CollectTopDataOutputs(Node, Info))
		{
			// Lowering recreates a split group as one pin, so its root carries the generated name.
			const FString& PinName = Top.SplitRoot ? Top.SplitRoot->PinName : Top.SeamPin->Name;
			// The default spelling matches the one lowering generates for an unnameable pin.
			const FDslName Name(TEXT("_") + SanitizePinName(PinName, TEXT("out")));
			if (!AllocatedTmpNames.Contains(Name))
			{
				AllocatedTmpNames.Add(Name);
				Reserved.Add(Name);
			}
		}
		return Reserved;
	}

	void FBlueprintDslRaise::ReleaseContNames(const TArray<FDslName>& Reserved)
	{
		for (const FDslName& Name : Reserved)
		{
			AllocatedTmpNames.Remove(Name);
		}
	}

	bool FBlueprintDslRaise::PureClosureReadsUnboundExec(FNodeKey Node, const FBindings& Bindings)
	{
		TSet<FNodeKey> Visited;
		TArray<FNodeKey> Stack;
		Stack.Add(Node);
		while (!Stack.IsEmpty())
		{
			const FNodeKey Current = Stack.Pop();
			if (!Current || Visited.Contains(Current))
			{
				continue;
			}
			Visited.Add(Current);
			const FBlueprintDslNodeInfo& Info = InfoFor(Current);
			for (const FBlueprintDslPinInfo* Pin : DataIns(Info))
			{
				// Further snapshot lookups may invalidate the view, so the sources are copied.
				const TArray<FBlueprintDslDataSource> Sources(Snapshot.DataSourcesFor(*Pin));
				for (const FBlueprintDslDataSource& Source : Sources)
				{
					if (Source.Kind != FBlueprintDslDataSource::EKind::Producer)
					{
						continue; // Literals and dead chains have no producer dependency.
					}
					if (Bindings.Contains(FOutKey(Source.Node, Source.OutputIdx)))
					{
						continue; // Entry parameters are already available by name.
					}
					const FBlueprintDslSnapNode& SourceRecord = SnapFor(Source.Node);
					if (SourceRecord.bHasExecIn || SourceRecord.bHasExecOut)
					{
						return true;
					}
					Stack.Add(Source.Node);
				}
			}
		}
		return false;
	}

	const TMap<FDslName, FString>& FBlueprintDslRaise::GetSchemaDefaults(const FString& TypeId, EBpMemberOpKind Kind)
	{
		// Kinds share a reference spelling, so the cache key carries the kind itself.
		const FDslName Key(Kind == EBpMemberOpKind::CallOrGet
			? TypeId : FString::Printf(TEXT("%u %s"), static_cast<uint32>(Kind), *TypeId));
		if (const TMap<FDslName, FString>* Found = TypeDefaults.Find(Key))
		{
			return *Found;
		}
		TMap<FDslName, FString> Defaults;
		if (Setup.bWithTypePins)
		{
			const FBlueprintDslNodeInfoResult Result = Setup.Ops->GetNodeTypePins(Setup.Graph, TypeId, Kind);
			if (Result.bSuccess)
			{
				for (const FBlueprintDslPinInfo* Pin : DataIns(Result.NodeInfo))
				{
					Defaults.Add(FDslName(Pin->Name), Pin->Value);
				}
			}
		}
		return TypeDefaults.Add(Key, MoveTemp(Defaults));
	}

	FDslForm FBlueprintDslRaise::EmitStaleRead(const FOutKey& Key, const FString& PinName, const FString& TypeId)
	{
		FStaleFixup Fixup;
		Fixup.Key = Key;
		Fixup.ReaderEntryLabel = CurrentEntryLabel;
		Fixup.FailCode = ErrorCodes::StaleUnbound;
		Fixup.FailMessage = FString::Printf(
			TEXT("Data output \"%s\" of impure node %s is read, but nothing in this document binds it - the node is off every entry's exec chain, or the output has no dialect spelling. This cannot round-trip as an inline expression."),
			*PinName, *TypeId);
		StaleFixups.Add(MoveTemp(Fixup));
		return FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("stale")),
			FDslForm::MakeSymbol(FString::Printf(TEXT("%c%d"), StaleFixupMarker, StaleFixups.Num() - 1)) });
	}

	void FBlueprintDslRaise::RecordStaleName(const FOutKey& Key, const FString& Name)
	{
		if (!StaleLedger.Contains(Key))
		{
			StaleLedger.Add(Key, TPair<FString, FString>(CurrentEntryLabel, Name));
		}
	}

	void FBlueprintDslRaise::ResolveStaleFixups(TArray<FDslForm>& Forms)
	{
		if (StaleFixups.IsEmpty())
		{
			return;
		}
		for (FDslForm& Form : Forms)
		{
			if (Form.Kind != EDslFormKind::List && Form.Kind != EDslFormKind::Array)
			{
				continue;
			}
			if (Form.Kind == EDslFormKind::List && Form.Items.Num() == 2
				&& IsSymbolNamed(Form.Items[0], TEXT("stale"))
				&& Form.Items[1].Kind == EDslFormKind::Symbol
				&& !Form.Items[1].StringValue.IsEmpty()
				&& Form.Items[1].StringValue[0] == StaleFixupMarker)
			{
				const int32 FixupIdx = FCString::Atoi(*Form.Items[1].StringValue.Mid(1));
				if (StaleFixups.IsValidIndex(FixupIdx))
				{
					const FStaleFixup& Fixup = StaleFixups[FixupIdx];
					if (const TPair<FString, FString>* Bound = StaleLedger.Find(Fixup.Key))
					{
						Form.Items.SetNum(1);
						// Omit the entry qualifier for local reads.
						if (!Bound->Key.Equals(Fixup.ReaderEntryLabel, ESearchCase::CaseSensitive))
						{
							Form.Items.Add(GraphName(Bound->Key));
						}
						Form.Items.Add(LocalName(Bound->Value));
					}
					else
					{
						Fail(Fixup.FailCode, EGraphDslErrorKind::Schema, Fixup.FailMessage);
					}
				}
				continue; // Stale references contain no nested forms.
			}
			ResolveStaleFixups(Form.Items);
		}
	}

	const TCHAR* FBlueprintDslRaise::EmitVerbFor(const FBlueprintDslNodeInfo& Info)
	{
		using namespace UE::BlueprintReferences;
		EReferenceVerb Verb;
		FString Body;
		SplitTypeId(Info.TypeId, Verb, Body);
		// Select and switch spell their own heads, and entries are heads of their own.
		const bool bHeadVerb = Verb != EReferenceVerb::None && Verb != EReferenceVerb::Entry
			&& Verb != EReferenceVerb::Select && Verb != EReferenceVerb::Switch;
		return bHeadVerb ? VerbWord(Verb) : nullptr;
	}

	FString FBlueprintDslRaise::ResolveEmitTypeId(const FBlueprintDslNodeInfo& Info)
	{
		/** A node token is legitimate only on the class it derives from: a dead call's title
		 *  fallback can spell a token's exact text (a deleted function named "Select"), and
		 *  emitting it would swap the node kind on the next write. */
		auto IsLegitFixedToken = [&Info](const FString& Id)
		{
			return IsNodeToken(Info, Id);
		};
		UE::BlueprintReferences::EReferenceVerb Verb;
		FString TypeId;
		SplitTypeId(Info.TypeId, Verb, TypeId);
		// A node the library could not name reads as its unresolved marker, which no write can create.
		if (TypeId.StartsWith(TEXT("|"), ESearchCase::CaseSensitive) && !IsLegitFixedToken(TypeId))
		{
			const bool bAlreadyRecorded = Unresolved.ContainsByPredicate(
				[&TypeId](const FString& Existing) { return Existing.Equals(TypeId, ESearchCase::CaseSensitive); });
			if (!bAlreadyRecorded)
			{
				Unresolved.Add(TypeId);
			}
		}
		return TypeId;
	}

	void FBlueprintDslRaise::WalkPureInputsOf(const FBlueprintDslPinInfo& Pin, TSet<FOutKey>& Seen, TSet<FOutKey>* OutExecReads, const FBindings* Printed)
	{
		// Further snapshot lookups may invalidate the view, so the sources are copied.
		const TArray<FBlueprintDslDataSource> Sources(Snapshot.DataSourcesFor(Pin));
		for (const FBlueprintDslDataSource& Source : Sources)
		{
			if (Source.Kind != FBlueprintDslDataSource::EKind::Producer)
			{
				continue; // Literals and dead chains have no producer dependency.
			}
			const FOutKey Key(Source.Node, Source.OutputIdx);
			const FBlueprintDslSnapNode& SourceRecord = SnapFor(Source.Node);
			if (SourceRecord.bHasExecIn || SourceRecord.bHasExecOut)
			{
				// Execution-bearing sources delimit the pure dependency chain.
				if (OutExecReads)
				{
					OutExecReads->Add(Key);
				}
				continue;
			}
			// A bound output prints as its name, so nothing under it is spelled again.
			if (Seen.Contains(Key) || (Printed && Printed->Contains(Key)))
			{
				continue;
			}
			Seen.Add(Key);
			if (IsMakeLiteralType(SourceRecord.Info.TypeId))
			{
				continue;
			}
			for (const FBlueprintDslPinInfo* InPin : DataIns(SourceRecord.Info))
			{
				WalkPureInputsOf(*InPin, Seen, OutExecReads, Printed);
			}
		}
	}

	TMap<FBlueprintDslRaise::FOutKey, int32> FBlueprintDslRaise::CollectPureOutputUses(FNodeKey Entry)
	{
		TArray<FNodeKey> ExecNodes;
		TSet<FNodeKey> VisitedExec;
		TArray<FNodeKey> Queue;
		Queue.Add(Entry);
		int32 QueueHead = 0;
		while (QueueHead < Queue.Num())
		{
			const FNodeKey Node = Queue[QueueHead++];
			if (VisitedExec.Contains(Node))
			{
				continue;
			}
			VisitedExec.Add(Node);
			ExecNodes.Add(Node);
			const FBlueprintDslNodeInfo& Info = InfoFor(Node);
			if (const FBlueprintDslCompositeRegion* Region = Snapshot.RegionFor(Node))
			{
				if (Region->InnerStart)
				{
					Queue.Add(Region->InnerStart);
				}
			}
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty())
				{
					Queue.Add(Pin.ConnectedPins[0].Node);
				}
			}
		}

		// Every node whose inputs the entry's text spells: statements and the pure nodes they read.
		TSet<FNodeKey> Consumers;
		for (const FNodeKey ExecNode : ExecNodes)
		{
			// Inner consumers account for composite inputs.
			if (!Snapshot.RegionFor(ExecNode))
			{
				AddConsumer(ExecNode, Consumers);
			}
		}
		return CountPureReads(Consumers);
	}

	void FBlueprintDslRaise::AddConsumer(FNodeKey Node, TSet<FNodeKey>& Consumers, const FBindings* Printed)
	{
		Consumers.Add(Node);
		TSet<FOutKey> Closure;
		for (const FBlueprintDslPinInfo* Pin : DataIns(InfoFor(Node)))
		{
			WalkPureInputsOf(*Pin, Closure, /*OutExecReads*/ nullptr, Printed);
		}
		for (const FOutKey& Key : Closure)
		{
			Consumers.Add(Key.Key);
		}
	}

	void FBlueprintDslRaise::AddStmtConsumers(const FBlueprintDslRegionStmt& Stmt, TSet<FNodeKey>& Consumers, const FBindings* Printed)
	{
		using EKind = FBlueprintDslRegionStmt::EKind;
		if (Stmt.Kind == EKind::Goto || Stmt.Kind == EKind::Break || Stmt.Kind == EKind::ReturnCopy)
		{
			return;
		}
		// A collapsed graph's inputs are spelled by the statements inside it.
		if (Stmt.Kind != EKind::Composite)
		{
			AddConsumer(Stmt.Node, Consumers, Printed);
		}
		for (const FBlueprintDslElif& Elif : Stmt.Elifs)
		{
			AddConsumer(Elif.Node, Consumers, Printed);
			for (const FBlueprintDslRegionStmt& Inner : Elif.Then.Body)
			{
				AddStmtConsumers(Inner, Consumers, Printed);
			}
		}
		for (const FBlueprintDslArm& Arm : Stmt.Arms)
		{
			for (const FBlueprintDslRegionStmt& Inner : Arm.Body)
			{
				AddStmtConsumers(Inner, Consumers, Printed);
			}
		}
	}

	TMap<FBlueprintDslRaise::FOutKey, int32> FBlueprintDslRaise::CountPureReads(const TSet<FNodeKey>& Consumers)
	{
		TMap<FOutKey, int32> RefCount;
		for (const FNodeKey Consumer : Consumers)
		{
			for (const FBlueprintDslPinInfo* Pin : DataIns(InfoFor(Consumer)))
			{
				// Further snapshot lookups may invalidate the view, so the sources are copied.
				const TArray<FBlueprintDslDataSource> Sources(Snapshot.DataSourcesFor(*Pin));
				for (const FBlueprintDslDataSource& Source : Sources)
				{
					if (Source.Kind != FBlueprintDslDataSource::EKind::Producer)
					{
						continue;
					}
					/** A source that reads as an atom never needs a bind: the write wires every self in an
					 *  entry to one Self node, and a literal node's value becomes the consuming pin's default. */
					const FBlueprintDslSnapNode& SourceRecord = SnapFor(Source.Node);
					const TArray<const FBlueprintDslPinInfo*> SourceIns = DataIns(SourceRecord.Info);
					const bool bReadsAsAtom = NodeIsFixedKind(SourceRecord.Info, *UK2Node_Self::StaticClass())
						|| (IsMakeLiteralType(SourceRecord.Info.TypeId) && !SourceIns.IsEmpty() && SourceIns[0]->ConnectedPins.IsEmpty());
					if (!SourceRecord.bHasExecIn && !SourceRecord.bHasExecOut && !bReadsAsAtom)
					{
						++RefCount.FindOrAdd(FOutKey(Source.Node, Source.OutputIdx), 0);
					}
				}
			}
		}
		return RefCount;
	}

	TArray<int32> FBlueprintDslRaise::DataOutputIndices(const FBlueprintDslNodeInfo& Info) const
	{
		TArray<int32> Result;
		for (int32 Index = 0; Index < Info.OutputPins.Num(); ++Index)
		{
			const FBlueprintDslPinInfo& Pin = Info.OutputPins[Index];
			if (!IsExecPin(Pin) && !Pin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive))
			{
				Result.Add(Index);
			}
		}
		return Result;
	}

	void FBlueprintDslRaise::PlanPureHoists(const TMap<FOutKey, int32>& UseCounts, TSet<FOutKey>& OutGrouped, TSet<FOutKey>& OutSingle)
	{
		TMap<FNodeKey, TSet<int32>> ByNode;
		for (const TPair<FOutKey, int32>& Pair : UseCounts)
		{
			ByNode.FindOrAdd(Pair.Key.Key).Add(Pair.Key.Value);
		}
		for (const TPair<FNodeKey, TSet<int32>>& Pair : ByNode)
		{
			const FNodeKey Node = Pair.Key;
			const FBlueprintDslNodeInfo& Info = InfoFor(Node);
			const TArray<int32> DataIdxs = DataOutputIndices(Info);
			TSet<int32> DataRead;
			for (const int32 Idx : Pair.Value)
			{
				if (DataIdxs.Contains(Idx))
				{
					DataRead.Add(Idx);
				}
			}
			// Split outputs require grouped Break bindings even for a single read.
			bool bAnySplit = false;
			for (const int32 Idx : DataRead)
			{
				bAnySplit |= IsSplitLeafOutput(Node, Idx);
			}
			bool bIsComponent = false;
			for (const int32 Idx : DataRead)
			{
				bIsComponent |= FindComponentAttr(Info.TypeId, Info.OutputPins[Idx].Name) != nullptr;
			}
			bool bBeyondFirst = false;
			for (const int32 Idx : DataRead)
			{
				bBeyondFirst |= DataIdxs.IsEmpty() || Idx != DataIdxs[0];
			}
			if (!DataRead.IsEmpty() && (bAnySplit || (!bIsComponent && (DataRead.Num() > 1 || bBeyondFirst))))
			{
				for (const int32 Idx : DataRead)
				{
					OutGrouped.Add(FOutKey(Node, Idx));
				}
			}
			else
			{
				// Repeated reads hoist independently, including non-data outputs.
				for (const int32 Idx : Pair.Value)
				{
					if (UseCounts.FindChecked(FOutKey(Node, Idx)) >= 2)
					{
						OutSingle.Add(FOutKey(Node, Idx));
					}
				}
			}
		}
	}

	TArray<FBlueprintDslRaise::FOutKey> FBlueprintDslRaise::TopoSortHoisted(const TSet<FOutKey>& SharedKeys, const FBindings* Named)
	{
		TArray<FOutKey> Starts = SharedKeys.Array();
		/** Stabilize dependency traversal by node path and output index. Digit runs compare
		 * numerically so the 10th same-class node emits after the 9th; a plain string sort
		 * would reorder tmp names once auto-numbering reaches two digits. */
		Starts.Sort([](const FOutKey& A, const FOutKey& B)
		{
			const FString PathA = A.Key->GetPathName();
			const FString PathB = B.Key->GetPathName();
			if (NumericPathLess(PathA, PathB))
			{
				return true;
			}
			if (NumericPathLess(PathB, PathA))
			{
				return false;
			}
			return A.Value < B.Value;
		});

		TArray<FOutKey> Result;
		TSet<FOutKey> Visited;
		TSet<FOutKey> Expanded;
		for (const FOutKey& Start : Starts)
		{
			if (Visited.Contains(Start))
			{
				continue;
			}
			TArray<TPair<FOutKey, bool>> Stack;
			Stack.Emplace(Start, false);
			while (!Stack.IsEmpty())
			{
				const TPair<FOutKey, bool> Top = Stack.Pop();
				if (Top.Value)
				{
					if (!Visited.Contains(Top.Key))
					{
						Visited.Add(Top.Key);
						Result.Add(Top.Key);
					}
					continue;
				}
				if (Visited.Contains(Top.Key))
				{
					continue;
				}
				// An output is expanded once. A data cycle, which K2 does not refuse, would otherwise expand it forever.
				if (Expanded.Contains(Top.Key))
				{
					continue;
				}
				Expanded.Add(Top.Key);
				Stack.Emplace(Top.Key, true);
				/** A dependency may sit below pure nodes that are not hoisted themselves, or behind a
				 *  reroute, so the walk covers the whole pure expression under this node. */
				TSet<FOutKey> Closure;
				for (const FBlueprintDslPinInfo* Pin : DataIns(InfoFor(Top.Key.Key)))
				{
					WalkPureInputsOf(*Pin, Closure, nullptr, Named);
				}
				for (const FOutKey& DepKey : Closure)
				{
					if (SharedKeys.Contains(DepKey) && !Visited.Contains(DepKey))
					{
						Stack.Emplace(DepKey, false);
					}
				}
			}
		}
		return Result;
	}

	TArray<FDslForm> FBlueprintDslRaise::EmitGroupedHoist(FNodeKey Node, const TSet<FOutKey>& GroupedKeys, FBindings& Bindings)
	{
		Touch(Node);
		const FBlueprintDslNodeInfo& Info = InfoFor(Node);
		const TArray<int32> DataIdxs = DataOutputIndices(Info);
		const TArray<FTopSlot> Tops = CollectTopDataOutputs(Node, Info);
		bool bAnySplit = false;
		for (const FTopSlot& Top : Tops)
		{
			bAnySplit |= Top.SplitRoot != nullptr;
		}
		if (!bAnySplit)
		{
			TArray<int32> ReadPositions;
			for (const FOutKey& Key : GroupedKeys)
			{
				if (Key.Key == Node)
				{
					const int32 Position = DataIdxs.IndexOfByKey(Key.Value);
					if (Position != INDEX_NONE)
					{
						ReadPositions.Add(Position);
					}
				}
			}
			ReadPositions.Sort();
			// Build the call before its output names become visible.
			FDslForm Expr = EmitSourceExprResolved(Node, Info, DataIdxs[0], Bindings);
			TArray<FString> OptionalMembers;
			const bool bNameMembers = HidesOptionalPins(Info, EGPD_Output, OptionalMembers);
			TArray<FAssignedOutput> Assigned;
			for (int32 Position = 0; Position <= ReadPositions.Last(); ++Position)
			{
				const int32 Raw = DataIdxs[Position];
				const FString Name = AllocTmp(Info.OutputPins[Raw], Bindings);
				Bindings.Add(FOutKey(Node, Raw), Name);
				RecordStaleName(FOutKey(Node, Raw), Name);
				const FString& PinName = Info.OutputPins[Raw].Name;
				const bool bIsMember = bNameMembers && OptionalMembers.ContainsByPredicate(
					[&PinName](const FString& Member) { return Member.Equals(PinName, ESearchCase::IgnoreCase); });
				Assigned.Add({ Name, bIsMember ? PinName : FString() });
			}
			FDslForm Bind = FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("bind")), BuildBindTargetForm(Assigned), MoveTemp(Expr) });
			StampBindIdentity(Bind, Node); // Tuple binds receive identity but no exact position.
			return { MoveTemp(Bind) };
		}

		// Bind top-level outputs before exposing split leaves through Break chains.
		auto IsNeeded = [&GroupedKeys, Node](int32 SeamIdx)
		{
			return GroupedKeys.Contains(FOutKey(Node, SeamIdx));
		};
		FDslForm Expr = EmitSourceExprResolved(Node, Info, DataIdxs[0], Bindings, nullptr, /*bAsSplitSource*/ true);
		if (bFailed)
		{
			return {};
		}
		TArray<FDslForm> Out;
		TArray<FDslForm> ChainBinds;
		if (Tops.Num() == 1 && Tops[0].SplitRoot)
		{
			if (!AppendBreakChain(Node, Info, *Tops[0].SplitRoot, MoveTemp(Expr), IsNeeded, Bindings, ChainBinds))
			{
				return {};
			}
			// The first Break binding owns the producer identity when no separate bind exists.
			if (!ChainBinds.IsEmpty())
			{
				StampBindIdentity(ChainBinds[0], Node);
			}
			return ChainBinds;
		}
		int32 LastNeededTop = INDEX_NONE;
		for (int32 TopIdx = 0; TopIdx < Tops.Num(); ++TopIdx)
		{
			const FTopSlot& Top = Tops[TopIdx];
			const bool bTopNeeded = Top.SplitRoot
				? AnySplitLeafNeeded(*Top.SplitRoot, IsNeeded)
				: IsNeeded(Top.SeamIdx);
			if (bTopNeeded)
			{
				LastNeededTop = TopIdx;
			}
		}
		if (LastNeededTop == INDEX_NONE)
		{
			// Grouped keys must identify at least one needed top-level output.
			Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal, FString::Printf(
				TEXT("Hoist planning flagged %s but none of its outputs are needed - raise bookkeeping bug."), *Info.TypeId));
			return {};
		}
		TArray<FDslForm> NameForms;
		for (int32 TopIdx = 0; TopIdx <= LastNeededTop; ++TopIdx)
		{
			// Tuple binds require names through the last needed output.
			const FTopSlot& Top = Tops[TopIdx];
			if (Top.SplitRoot)
			{
				const FString RootName = AllocTmpNamed(Top.SplitRoot->PinName, Bindings);
				NameForms.Add(LocalName(RootName));
				if (AnySplitLeafNeeded(*Top.SplitRoot, IsNeeded)
					&& !AppendBreakChain(Node, Info, *Top.SplitRoot, LocalName(RootName), IsNeeded, Bindings, ChainBinds))
				{
					return {};
				}
			}
			else
			{
				const FString Name = AllocTmp(*Top.SeamPin, Bindings);
				Bindings.Add(FOutKey(Node, Top.SeamIdx), Name);
				RecordStaleName(FOutKey(Node, Top.SeamIdx), Name);
				NameForms.Add(LocalName(Name));
			}
		}
		FDslForm Lhs = NameForms.Num() > 1
			? FDslForm::MakeList(MoveTemp(NameForms))
			: MoveTemp(NameForms[0]);
		FDslForm Bind = FDslForm::MakeList({
			FDslForm::MakeSymbol(TEXT("bind")), MoveTemp(Lhs), MoveTemp(Expr) });
		StampBindIdentity(Bind, Node);
		Out.Add(MoveTemp(Bind));
		Out.Append(MoveTemp(ChainBinds));
		return Out;
	}

	bool FBlueprintDslRaise::EmitSingleHoist(const FOutKey& Key, FBindings& Bindings, FDslForm& OutBind)
	{
		const FBlueprintDslNodeInfo& HoistInfo = InfoFor(Key.Key);
		if (!HoistInfo.OutputPins.IsValidIndex(Key.Value))
		{
			// Connection references may contain invalid output indices in malformed graphs.
			Fail(ErrorCodes::PinIndexOutOfRange, EGraphDslErrorKind::Internal, FString::Printf(
				TEXT("Pin index %d out of range on \"%s\" (has %d output pins) - graph may be malformed."),
				Key.Value, *HoistInfo.TypeId, HoistInfo.OutputPins.Num()));
			return false;
		}
		const FString VarName = AllocTmp(HoistInfo.OutputPins[Key.Value], Bindings);
		/** Build the expression before its result name becomes visible. One name stands
		 *  for one output, so it needs the same selector an expression position does. */
		FDslForm Expr = EmitSourceExprResolved(Key.Key, HoistInfo, Key.Value, Bindings,
			/*Visiting*/ nullptr, /*bAsSplitSource*/ false, /*bReadsSingleOutput*/ true);
		Bindings.Add(Key, VarName);
		RecordStaleName(Key, VarName);
		OutBind = FDslForm::MakeList({
			FDslForm::MakeSymbol(TEXT("bind")), LocalName(VarName), MoveTemp(Expr) });
		// Non-call values receive identity metadata but no exact position.
		StampBindIdentity(OutBind, Key.Key);
		return true;
	}

	void FBlueprintDslRaise::EmitLateHoists(const FStmtRun& Run, FEmitState& State)
	{
		const FBlueprintDslRegionStmt& Stmt = (*Run.Stmts)[Run.Index];
		if (bFailed || State.Ctx->LateHoists.IsEmpty() || Stmt.Kind == FBlueprintDslRegionStmt::EKind::Composite)
		{
			return;
		}
		// Readable here: execution sources bound, and no Break chain below still waiting for its reader.
		auto IsReady = [this, &State](FNodeKey Node)
		{
			TSet<FOutKey> Closure;
			for (const FBlueprintDslPinInfo* Pin : DataIns(InfoFor(Node)))
			{
				WalkPureInputsOf(*Pin, Closure);
			}
			return Closure.Intersect(State.Ctx->DeferredSplitKeys).IsEmpty() && !PureClosureReadsUnboundExec(Node, State.Bindings);
		};
		TSet<FNodeKey> Here;
		AddStmtConsumers(Stmt, Here, &State.Bindings);
		TSet<FNodeKey> Candidates;
		for (const TPair<FOutKey, int32>& Read : CountPureReads(Here))
		{
			const FDecompileCtx::FLateHoist* Late = State.Ctx->LateHoists.Find(Read.Key.Key);
			if (Late && Late->Keys.Contains(Read.Key) && !State.Bindings.Contains(Read.Key) && !Candidates.Contains(Read.Key.Key)
				&& IsReady(Read.Key.Key))
			{
				Candidates.Add(Read.Key.Key);
			}
		}
		if (Candidates.IsEmpty())
		{
			return;
		}
		// A bind here serves every later statement of the run, so their reads count too.
		TSet<FNodeKey> Rest = MoveTemp(Here);
		for (const FStmtRun* Part = &Run; Part; Part = Part->Outer)
		{
			for (int32 Later = Part->Index + 1; Later < Part->Stmts->Num(); ++Later)
			{
				AddStmtConsumers((*Part->Stmts)[Later], Rest, &State.Bindings);
			}
		}
		const TMap<FOutKey, int32> Reads = CountPureReads(Rest);
		TSet<FOutKey> Chosen;
		for (const FNodeKey Node : Candidates)
		{
			const FDecompileCtx::FLateHoist& Late = State.Ctx->LateHoists.FindChecked(Node);
			int32 NodeReads = 0;
			TArray<FOutKey> NodeChosen;
			for (const FOutKey& Key : Late.Keys)
			{
				const int32 KeyReads = State.Bindings.Contains(Key) ? 0 : Reads.FindRef(Key);
				NodeReads += KeyReads;
				// A grouped bind names every output it serves; a single bind serves one output.
				if (KeyReads >= (Late.bGrouped ? 1 : 2))
				{
					NodeChosen.Add(Key);
				}
			}
			if (NodeReads >= 2)
			{
				Chosen.Append(NodeChosen);
			}
		}
		TSet<FNodeKey> Emitted;
		for (const FOutKey& Key : TopoSortHoisted(Chosen))
		{
			if (Emitted.Contains(Key.Key))
			{
				continue;
			}
			if (State.Ctx->LateHoists.FindChecked(Key.Key).bGrouped)
			{
				Emitted.Add(Key.Key);
				for (FDslForm& Bind : EmitGroupedHoist(Key.Key, Chosen, State.Bindings))
				{
					State.Emit(MoveTemp(Bind));
				}
			}
			else
			{
				FDslForm Bind;
				if (EmitSingleHoist(Key, State.Bindings, Bind))
				{
					State.Emit(MoveTemp(Bind));
				}
			}
			if (bFailed)
			{
				return;
			}
		}
	}

	void FBlueprintDslRaise::ResetRunState()
	{
		bFailed = false;
		FailItems.Reset();
		SuppressedFails = 0;
		Unresolved.Reset();
		ClaimedNodes.Reset();
		GotoLabels.Reset();
		CompositeDepthBase = 0;
		StaleFixups.Reset();
		StaleLedger.Reset();
		CurrentEntryLabel.Reset();
		AllocatedTmpNames.Reset();
	}

	bool FBlueprintDslRaise::CollectRunError(FGraphDslError& OutError) const
	{
		if (!FailItems.IsEmpty())
		{
			OutError = FGraphDslError();
			OutError.Kind = FailItems[0].Kind;
			for (const FRaiseFailItem& Item : FailItems)
			{
				OutError.Items.Add(FGraphDslErrorItem{ Item.ErrorCode, Item.Message });
			}
			return true;
		}
		if (!Unresolved.IsEmpty())
		{
			OutError = FGraphDslError();
			OutError.Kind = EGraphDslErrorKind::UnresolvedTypes;
			for (const FString& TypeId : Unresolved)
			{
				int32 Start = 0;
				while (Start < TypeId.Len() && TypeId[Start] == TEXT('|'))
				{
					++Start;
				}
				OutError.Items.Add(FGraphDslErrorItem{ ErrorCodes::UnresolvedNodeType, FString::Printf(
					TEXT("cannot resolve \"%s\" to a creatable node type"), *TypeId.Mid(Start)) });
			}
			return true;
		}
		return false;
	}

	bool FBlueprintDslRaise::Raise(const FString& EntryName, bool bAllowUnresolved, TArray<FDslForm>& OutForms, FGraphDslError& OutError)
	{
		check(Setup.Ops);

		OutForms.Reset();
		ResetRunState();

		// All entries share one immutable graph snapshot.
		Snapshot.Build(*Setup.Ops, Setup.Graph, Setup.bWithCommentBoxes,
			[this](FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message) { Fail(ErrorCode, Kind, Message); });

		TArray<FNodeKey> EntryNodes = FindEntryNodes();
		if (Setup.OutFormNodes)
		{
			// Entry nodes are not emitted as body forms or assigned to comment groups.
			RecordEntryNodes.Reset();
			for (const FNodeKey Entry : EntryNodes)
			{
				RecordEntryNodes.Add(Entry);
			}
		}
		SortEntryNodesInReadOrder(EntryNodes, [this](const UEdGraphNode* Node) { return InfoFor(Node).Position; });

		/** A free-standing box belongs to the nearest entry with a statement body, among all the graph's entries, so a
		 *  scoped read prints the same boxes in the entry as a whole read does. The write measures against the same set. */
		FreeBoxesByEntry.Reset();
		if (Setup.bWithCommentBoxes || Setup.bWithFreeCommentBoxes)
		{
			const TArray<UEdGraphNode*> BodyEntries = FreeCommentBoxEntries(*Setup.Ops, Setup.Graph);
			const TArray<UEdGraphNode*> GraphNodes = Setup.Ops->GetNodes(Setup.Graph);
			for (UEdGraphNode* Box : Setup.Ops->ListCommentBoxes(Setup.Graph))
			{
				if (IsFreeCommentBox(Box, GraphNodes))
				{
					if (UEdGraphNode* Owner = FreeCommentBoxEntry(Box, BodyEntries))
					{
						FreeBoxesByEntry.FindOrAdd(Owner).Add(Box);
					}
				}
			}
			for (TPair<FNodeKey, TArray<UEdGraphNode*>>& Pair : FreeBoxesByEntry)
			{
				SortFreeCommentBoxes(*Pair.Key, Pair.Value);
			}
		}

		// Create Event targets use the same labels as their defining entries.
		EntryLabelByFunc.Reset();
		if (Setup.bWithCreateDelegate)
		{
			for (const FNodeKey Entry : EntryNodes)
			{
				/** Only entries a delegate can name by function map: custom events (label minus
				 *  its marker) and function entries (the bare label). Family-shaped labels like
				 *  Key|F5 name no function and would collide under a segment rule. */
				const FString Label = EntryLabel(Entry);
				const FString FuncName = CustomEventFuncNameForLabel(Label);
				if (FuncName == Label && Label.Contains(TEXT("|"), ESearchCase::CaseSensitive))
				{
					continue;
				}
				EntryLabelByFunc.Add(FDslName(FuncName), Label);
			}
		}

		// The nodes an entry scope reads; unused for a whole-graph read.
		TSet<FNodeKey> ScopeNodes;
		if (!EntryName.IsEmpty())
		{
			TArray<FNodeKey> Matches;
			for (const FNodeKey Entry : EntryNodes)
			{
				if (Names::EqualsNoCase(EntryLabel(Entry), EntryName))
				{
					Matches.Add(Entry);
				}
			}
			if (Matches.IsEmpty())
			{
				TArray<FString> Labels;
				for (const FNodeKey Entry : EntryNodes)
				{
					Labels.Add(EntryLabel(Entry));
				}
				OutError = FGraphDslError::Make(ErrorCodes::UnknownEntry, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("No entry named \"%s\" in this graph. Available: %s"), *EntryName, *NameListText(Labels)));
				return false;
			}
			if (Matches.Num() > 1)
			{
				// Only a repeatable kind gets this far with two matches: the duplicate check below refuses the rest.
				OutError = FGraphDslError::Make(ErrorCodes::DuplicateEntryLabel, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%d entries in this graph share the label \"%s\", so a scope cannot pick one. Read the whole graph (drop the entry from the scope) instead."),
					Matches.Num(), *EntryName));
				return false;
			}
			const FNodeKey Target = Matches[0];
			// An entry is isolatable only when it shares no reachable nodes with another entry.
			const TSet<FNodeKey> Reachable = UndirectedReachableNodes(Target,
				[this](const UEdGraphNode* Node) -> FBlueprintDslNodeInfo { return InfoFor(Node); });
			for (const FNodeKey Entry : EntryNodes)
			{
				if (Entry != Target && Reachable.Contains(Entry))
				{
					OutError = FGraphDslError::Make(ErrorCodes::EntrySharesNodes, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("Entry \"%s\" shares nodes with another entry in this graph, so it cannot be read in isolation. Read the whole graph (drop the entry from the scope) instead."),
						*EntryName));
					return false;
				}
			}
			EntryNodes = MoveTemp(Matches);
			ScopeNodes = Reachable;
		}
		if (!bAllowUnresolved)
		{
			const UEdGraph* const Graphs[] = { Setup.Graph };
			if (!CheckNoLevelActorReferences(Graphs, EntryName.IsEmpty() ? nullptr : &ScopeNodes, OutError))
			{
				return false;
			}
		}
		/** One label addresses one entry. The engine allows duplicates for some kinds (two
		 *  input-key nodes for the same key), and a write would silently collapse them. A
		 *  repeatable kind prints once per node instead, and a write matches its occurrences in order. */
		{
			TSet<FString> SeenLabels;
			for (const FNodeKey Entry : EntryNodes)
			{
				const FString Label = EntryLabel(Entry);
				if (SeenLabels.Contains(Label.ToLower()) && !IsRepeatableEntryLabel(Label))
				{
					Fail(ErrorCodes::DuplicateEntryLabel, EGraphDslErrorKind::Schema, FString::Printf(
						TEXT("Two entries in this graph share the label \"%s\", so text cannot address them. Remove or rename one in the editor."),
						*Label));
					break;
				}
				SeenLabels.Add(Label.ToLower());
			}
		}
		NeededOutputs = CollectNeededOutputs(EntryNodes);

		// Entry failures are independent, but a snapshot failure applies to every entry.
		const bool bPrephaseFailed = bFailed;
		/** Structure every entry before printing any: a (goto ...) may enter a statement another
		 *  entry owns, and that statement needs its label when it prints. */
		struct FEntryStructure
		{
			TArray<FBlueprintDslRegionStmt> Body;
			TArray<FNodeKey> GotoTargets;
			bool bFailed = false;
		};
		TArray<FEntryStructure> Structures;
		Structures.SetNum(EntryNodes.Num());
		for (int32 EntryIndex = 0; EntryIndex < EntryNodes.Num(); ++EntryIndex)
		{
			bFailed = bPrephaseFailed;
			CurrentEntryLabel = EntryLabel(EntryNodes[EntryIndex]);
			FEntryStructure& Built = Structures[EntryIndex];
			Structure.Build(Snapshot, EntryNodes[EntryIndex], ClaimedNodes,
				[this](FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message) { Fail(ErrorCode, Kind, Message); },
				Built.Body, Built.GotoTargets);
			Built.bFailed = bFailed;
		}
		for (int32 EntryIndex = 0; EntryIndex < EntryNodes.Num(); ++EntryIndex)
		{
			// First-goto order, entries in order, keeps label names stable across reads.
			for (const FNodeKey Target : Structures[EntryIndex].GotoTargets)
			{
				if (!ClaimedNodes.Contains(Target))
				{
					// The owning arrival never printed: no flow reached the input reserved for it.
					bFailed = bPrephaseFailed;
					CurrentEntryLabel = EntryLabel(EntryNodes[EntryIndex]);
					Fail(ErrorCodes::ExecArrivalUnspellable, EGraphDslErrorKind::Schema, FString::Printf(
						TEXT("Exec flow enters %s only through inputs that do not own its statement, and nothing reaches the input that does, so the statement has no place in the text. Wire one flow into that input or restructure in the editor."),
						*InfoFor(Target).TypeId));
					Structures[EntryIndex].bFailed = true;
				}
				else if (!GotoLabels.Contains(Target))
				{
					GotoLabels.Add(Target, AllocTmpNamed(TEXT("label"), FBindings()));
				}
			}
		}

		for (int32 EntryIndex = 0; EntryIndex < EntryNodes.Num(); ++EntryIndex)
		{
			const FNodeKey Entry = EntryNodes[EntryIndex];
			bFailed = bPrephaseFailed;
			// Temporary names restart for each entry; labels are graph-wide and stay reserved.
			AllocatedTmpNames.Reset();
			for (const TPair<FNodeKey, FString>& Label : GotoLabels)
			{
				AllocatedTmpNames.Add(FDslName(Label.Value));
			}
			const FBlueprintDslNodeInfo& Info = InfoFor(Entry);
			const FString Name = EntryLabel(Entry);
			CurrentEntryLabel = Name;
			if (Setup.OutFormNodes)
			{
				RecordEntry = &Setup.OutFormNodes->AddDefaulted_GetRef();
				RecordEntry->EntryLabel = Name;
				RecordSeen.Reset();
				RecordPending.Reset();
				RecordBodyBase = 0;
			}
			// Parameters preserve data-pin order, type IDs, and non-trivial live defaults.
			FBindings Bindings;
			for (int32 Index = 0; Index < Info.OutputPins.Num(); ++Index)
			{
				const FBlueprintDslPinInfo& Pin = Info.OutputPins[Index];
				if (!IsExecPin(Pin) && !Pin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive))
				{
					Bindings.Add(FOutKey(Entry, Index), Pin.Name);
					RecordStaleName(FOutKey(Entry, Index), Pin.Name);
				}
			}
			const bool bIsFn = IsFunctionEntryInfo(Info);
			const bool bIsTunnel = IsTunnelEntryInfo(Info) && Info.Node && Info.Node->GetGraph();
			// The section names a split parameter itself, not its members, since a write edits the signature it lists.
			TArray<FDslForm> Decls;
			for (const FBlueprintDslPinInfo& Pin : Setup.Ops->GetSectionItems(Info.Node, EBpSignatureSection::Params))
			{
				FDslForm Decl = FDslForm::MakeList({ LocalName(Pin.Name) });
				if (IsWritableTypeText(Pin.TypeId))
				{
					Decl.Items.Add(FDslForm::MakeSymbol(TEXT(":type")));
					Decl.Items.Add(Values::BareOrString(Pin.TypeId));
				}
				if (ShouldEmitParamDefault(Pin))
				{
					Decl.Items.Add(FDslForm::MakeSymbol(TEXT(":default")));
					Decl.Items.Add(DefaultForm(Pin));
				}
				Decls.Add(MoveTemp(Decl));
			}

			// An entry shaped node the library cannot name stays an event head, but no write can create it.
			if (!bIsFn && !bIsTunnel && !IsEntryTypeId(Info.TypeId))
			{
				Unresolved.AddUnique(Info.TypeId);
			}

			const TCHAR* Head = bIsTunnel ? TunnelEntryHead(*Info.Node->GetGraph()) : bIsFn ? TEXT("fn") : TEXT("event");
			FDslForm EntryForm = FDslForm::MakeList({ FDslForm::MakeSymbol(Head), GraphName(Name) });
			/** A handler's label is its own function name, so the function whose parameters it
			 *  borrows travels beside the label. Override events, whose name IS the function's,
			 *  keep the plain member spelling and emit no key. */
			FString SignatureSpelling, SignatureName;
			if (SplitSignatureEntry(Info.TypeId, SignatureSpelling, SignatureName))
			{
				Meta::AppendSignature(EntryForm.Items, SignatureSpelling);
			}
			AppendEnabledStateMeta(Info, EntryForm);
			// Node configuration (input event flags) prints as keyword arguments before the signature sections.
			for (const TPair<FString, FString>& Pair : Info.Config)
			{
				EntryForm.Items.Add(FDslForm::MakeSymbol(FString::Printf(TEXT(":%s"), *Pair.Key)));
				EntryForm.Items.Add(FDslForm::MakeSymbol(Pair.Value));
			}
			if (!Decls.IsEmpty())
			{
				FDslForm ParamsForm = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("params")) });
				ParamsForm.Items.Append(MoveTemp(Decls));
				EntryForm.Items.Add(MoveTemp(ParamsForm));
			}
			if (bIsFn)
			{
				// Outputs live on the result nodes and locals on the function, so neither reads off the entry's pins.
				auto AddSection = [this, &EntryForm](const TCHAR* SectionHead, const TArray<FBlueprintDslPinInfo>& Items, bool bWithDefaults)
				{
					if (Items.IsEmpty())
					{
						return;
					}
					FDslForm Section = FDslForm::MakeList({ FDslForm::MakeSymbol(SectionHead) });
					for (const FBlueprintDslPinInfo& Item : Items)
					{
						FDslForm Decl = FDslForm::MakeList({ LocalName(Item.Name) });
						if (IsWritableTypeText(Item.TypeId))
						{
							Decl.Items.Add(FDslForm::MakeSymbol(TEXT(":type")));
							Decl.Items.Add(Values::BareOrString(Item.TypeId));
						}
						// A default the value forms cannot spell, as no container's can, is left out, and a write keeps the default its text omits.
						if (bWithDefaults && !Item.bAtDefault && !Item.Facts.IsContainer())
						{
							FString Unspellable;
							FDslForm Default = Item.StringTableId.IsEmpty()
								? PinDefaultForm(Item.Value, Item.TypeId, Item.Facts, &Unspellable)
								: MakeStringTableForm(Item.StringTableId, Item.StringTableKey);
							if (Unspellable.IsEmpty())
							{
								Decl.Items.Add(FDslForm::MakeSymbol(TEXT(":default")));
								Decl.Items.Add(MoveTemp(Default));
							}
						}
						Section.Items.Add(MoveTemp(Decl));
					}
					EntryForm.Items.Add(MoveTemp(Section));
				};
				AddSection(TEXT("returns"), Setup.Ops->GetSectionItems(Info.Node, EBpSignatureSection::Returns), /*bWithDefaults*/ false);
				AddSection(TEXT("locals"), Setup.Ops->GetSectionItems(Info.Node, EBpSignatureSection::Locals), /*bWithDefaults*/ true);
			}
			if (RecordEntry != nullptr)
			{
				RecordEntry->BodyStartIndex = EntryForm.Items.Num();
			}

			// Emit shared pure expressions in dependency order before the execution chain.
			TSet<FOutKey> GroupedKeys;
			TSet<FOutKey> SingleKeys;
			PlanPureHoists(CollectPureOutputUses(Entry), GroupedKeys, SingleKeys);
			/** Top-level hoists cannot read execution-bound outputs. They bind later, once the
			 *  statement that produces the output has established its name. */
			TMap<FNodeKey, bool> TaintMemo;
			auto HoistTainted = [this, &Bindings, &TaintMemo](const FOutKey& Key)
			{
				if (const bool* Known = TaintMemo.Find(Key.Key))
				{
					return *Known;
				}
				const bool bTainted = PureClosureReadsUnboundExec(Key.Key, Bindings);
				TaintMemo.Add(Key.Key, bTainted);
				return bTainted;
			};
			TArray<FOutKey> TaintedGrouped;
			for (TSet<FOutKey>::TIterator It(GroupedKeys); It; ++It)
			{
				if (HoistTainted(*It))
				{
					TaintedGrouped.Add(*It);
					It.RemoveCurrent();
				}
			}
			TMap<FNodeKey, FDecompileCtx::FLateHoist> LateHoists;
			for (TSet<FOutKey>::TIterator It(SingleKeys); It; ++It)
			{
				if (HoistTainted(*It))
				{
					LateHoists.FindOrAdd(It->Key).Keys.Add(*It);
					It.RemoveCurrent();
				}
			}
			// Split leaves have no inline form, so execution-dependent producers emit beside their reader.
			TSet<FOutKey> DeferredSplit;
			{
				TSet<FNodeKey> SplitNodes;
				for (const FOutKey& Key : TaintedGrouped)
				{
					if (IsSplitLeafOutput(Key.Key, Key.Value))
					{
						SplitNodes.Add(Key.Key);
					}
				}
				for (const FOutKey& Key : TaintedGrouped)
				{
					if (SplitNodes.Contains(Key.Key))
					{
						DeferredSplit.Add(Key);
						continue;
					}
					FDecompileCtx::FLateHoist& Late = LateHoists.FindOrAdd(Key.Key);
					Late.Keys.Add(Key);
					Late.bGrouped = true;
				}
			}
			const TArray<FOutKey> SortedHoisted = TopoSortHoisted(GroupedKeys.Union(SingleKeys));
			TArray<FDslForm> HoistedForms;
			TSet<FNodeKey> EmittedGroups;
			for (const FOutKey& Key : SortedHoisted)
			{
				if (GroupedKeys.Contains(Key))
				{
					if (EmittedGroups.Contains(Key.Key))
					{
						continue;
					}
					EmittedGroups.Add(Key.Key);
					const int32 BatchStart = HoistedForms.Num();
					HoistedForms.Append(EmitGroupedHoist(Key.Key, GroupedKeys, Bindings));
					if (RecordEntry != nullptr && HoistedForms.Num() > BatchStart)
					{
						// Attribute the whole batch to its first form, where lowering creates the node.
						RecordRootFormEmitted(BatchStart);
					}
				}
				else
				{
					FDslForm Bind;
					if (!EmitSingleHoist(Key, Bindings, Bind))
					{
						continue;
					}
					HoistedForms.Add(MoveTemp(Bind));
					if (RecordEntry != nullptr)
					{
						RecordRootFormEmitted(HoistedForms.Num() - 1);
					}
				}
			}

			FDecompileCtx Ctx;
			Ctx.NeededOutputs = &NeededOutputs;
			Ctx.DeferredSplitKeys = MoveTemp(DeferredSplit);
			Ctx.LateHoists = MoveTemp(LateHoists);
			FEmitState State;
			State.Bindings = MoveTemp(Bindings);
			State.Ctx = &Ctx;
			if (RecordEntry != nullptr)
			{
				// Recorded execution forms begin after the hoisted forms.
				RecordBodyBase = HoistedForms.Num();
				State.Recorder = this;
			}
			// The entry's region tree was structured and validated before any entry printed.
			bFailed |= Structures[EntryIndex].bFailed;
			if (!bFailed)
			{
				TArray<FBlueprintDslRegionStmt>& Body = Structures[EntryIndex].Body;
				/** A sectioned entry (no then pin) structures as its own first statement:
				 *  its arms print as the entry's sections, and the join chain follows. */
				if (!Body.IsEmpty() && Body[0].Node == Entry)
				{
					const FBlueprintDslRegionStmt EntryStmt = MoveTemp(Body[0]);
					Body.RemoveAt(0);
					PrintEntrySections(EntryStmt, State);
				}
				PrintStmts(Body, State);
			}

			// Each free-standing box of the entry opens its body as a one-semicolon header over _.
			int32 FreeBoxForms = 0;
			for (UEdGraphNode* Box : FreeBoxesByEntry.FindRef(Entry))
			{
				const FBlueprintDslCommentInfo BoxInfo = Setup.Ops->GetCommentInfo(Box);
				FDslForm Empty = FDslForm::MakeSymbol(TEXT("_"));
				Empty.LeadingCommentLines = BuildCommentHeaderLines(BoxInfo.Text, BoxInfo.Color, BoxInfo.FontSize, BpDefaultCommentColor, /*Depth*/ 1);
				EntryForm.Items.Add(MoveTemp(Empty));
				++FreeBoxForms;
			}
			EntryForm.Items.Append(MoveTemp(HoistedForms));
			EntryForm.Items.Append(MoveTemp(State.Lines));
			if (RecordEntry != nullptr)
			{
				// The recorded forms were counted from the first hoisted form; the boxes' forms hold no node.
				RecordEntry->FormNodes.InsertDefaulted(0, FreeBoxForms);
				RecordEntry->FormNodes.SetNum(EntryForm.Items.Num() - RecordEntry->BodyStartIndex);
				RecordPending.Reset();
				RecordEntry = nullptr;
			}
			OutForms.Add(MoveTemp(EntryForm));
		}

		// Cross-entry references can resolve only after every entry has emitted.
		ResolveStaleFixups(OutForms);

		if (!FailItems.IsEmpty())
		{
			OutError = FGraphDslError();
			OutError.Kind = FailItems[0].Kind;
			for (const FRaiseFailItem& Item : FailItems)
			{
				OutError.Items.Add(FGraphDslErrorItem{ Item.ErrorCode, Item.Message });
			}
			if (SuppressedFails > 0)
			{
				OutError.Items.Add(FGraphDslErrorItem{ ErrorCodes::SuppressedFailures, FString::Printf(
					TEXT("...and %d more problem(s) beyond the first %d"), SuppressedFails, MaxFailItems) });
			}
			return false;
		}

		if (!Unresolved.IsEmpty() && !bAllowUnresolved)
		{
			OutError = FGraphDslError();
			OutError.Kind = EGraphDslErrorKind::UnresolvedTypes;
			for (const FString& TypeId : Unresolved)
			{
				// Only the marker's own '|' comes off: a name that itself starts with '|' must show it, or "|Foo" and "||Foo" read alike.
				const FString Name = TypeId.StartsWith(TEXT("|"), ESearchCase::CaseSensitive) ? TypeId.RightChop(1) : TypeId;
				OutError.Items.Add(FGraphDslErrorItem{ ErrorCodes::UnresolvedNodeType, FString::Printf(
					TEXT("cannot resolve \"%s\" to a creatable node type"), *Name) });
			}
			OutError.Items.Add(FGraphDslErrorItem{ ErrorCodes::UnresolvedNodeType, TEXT(
				"These could not be matched to a unique node type that a write can create (the name is ambiguous across classes, or the member is not among this graph's available nodes), so the DSL would not round-trip. Resolve or replace these nodes in the Blueprint editor before reading this graph through the DSL.") });
			return false;
		}

		// Comment boxes without execution-reachable members have no DSL representation.
		return true;
	}

	bool FBlueprintDslRaise::RaiseText(const FString& EntryName, bool bAllowUnresolved, FString& OutText, FString& OutError)
	{
		TArray<FDslForm> Forms;
		FGraphDslError Error;
		if (!Raise(EntryName, bAllowUnresolved, Forms, Error))
		{
			OutError = Error.FormatForModel();
			return false;
		}
		// Position metadata is internal and omitted from display text.
		RemoveMetaKeywordPairs(Forms, Meta::PosToken);
		OutText = FDslFormatter::Format(Forms);
		return true;
	}
}
