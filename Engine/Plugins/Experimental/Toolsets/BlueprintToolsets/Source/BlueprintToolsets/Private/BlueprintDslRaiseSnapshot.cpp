// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslRaiseSnapshot.h"

#include "Algo/StableSort.h"
#include "BlueprintDslGraphForms.h"
#include "BlueprintDslOps.h"
#include "BlueprintDslShared.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_AddComponent.h"
#include "K2Node_Composite.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_Knot.h"
#include "K2Node_MathExpression.h"
#include "K2Node_MultiGate.h"
#include "K2Node_Timeline.h"
#include "K2Node_Tunnel.h"
#include "UObject/UnrealType.h"

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		// A math expression is a composite, so its bound graph is read the same way.
		UEdGraph* BoundGraphOfNode(const UEdGraphNode* Node)
		{
			const UK2Node_Composite* Composite = Cast<UK2Node_Composite>(Node);
			return Composite ? Composite->BoundGraph.Get() : nullptr;
		}

		// A default-constructed batch entry means the batch operation omitted this node's failure.
		bool IsSwallowedInfo(const FBlueprintDslNodeInfo& Info)
		{
			return !Info.Node && Info.TypeId.IsEmpty();
		}

		// Shape shared by validated getters and latent calls with then/else continuations.
		bool IsValidatedGetShape(const FBlueprintDslNodeInfo& Info)
		{
			bool bHasExecIn = false;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				bHasExecIn |= IsExecPin(Pin);
			}
			if (!bHasExecIn)
			{
				return false;
			}
			bool bHasThen = false;
			bool bHasElse = false;
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin))
				{
					bHasThen |= Pin.Name.Equals(PinThen, ESearchCase::CaseSensitive);
					bHasElse |= Pin.Name.Equals(PinElse, ESearchCase::CaseSensitive);
				}
			}
			return bHasThen && bHasElse && !DataOuts(Info).IsEmpty();
		}

		// Strip the K2 split-pin <Parent>_ prefix from a child name.
		FString SplitMemberName(const UEdGraphPin& Sub, const FString& ParentName)
		{
			const FString SubName = Sub.PinName.ToString();
			if (SubName.StartsWith(ParentName + TEXT("_"), ESearchCase::CaseSensitive))
			{
				return SubName.Mid(ParentName.Len() + 1);
			}
			return SubName;
		}
	}

	void FBlueprintDslRaiseSnapshot::Build(FBlueprintDslOps& InOps, UEdGraph* Graph, bool bWithCommentBoxes, FFailSink InFailSink)
	{
		Ops = &InOps;
		MainGraph = Graph;
		FailSink = MoveTemp(InFailSink);
		bBuildComplete = false;
		MainGraphNodes.Reset();
		Nodes.Reset();
		DataSources.Reset();
		OutKeyRedirects.Reset();
		CompositeRegions.Reset();
		CompositeRefusals.Reset();
		TunnelRedirects.Reset();
		TunnelLiterals.Reset();
		BoundGraphOwners.Reset();
		CommentBoxes.Reset();
		NodeToBoxes.Reset();

		// Retry omitted batch results individually for precise, deduplicated errors.
		InnerGraphNodes.Reset();
		MainGraphNodes = Ops->GetNodes(MainGraph);
		{
			const TArray<FBlueprintDslNodeInfo> Infos = Ops->GetNodeInfos(MainGraphNodes);
			for (int32 Index = 0; Index < MainGraphNodes.Num() && Index < Infos.Num(); ++Index)
			{
				if (!IsSwallowedInfo(Infos[Index]))
				{
					Admit(MainGraphNodes[Index], CopyTemp(Infos[Index]));
					continue;
				}
				FBlueprintDslNodeInfo Retried = Ops->GetNodeInfo(MainGraphNodes[Index]);
				if (IsSwallowedInfo(Retried))
				{
					FailSink(ErrorCodes::NodeInfoUnreadable, EGraphDslErrorKind::Internal, TEXT("Could not read node info - graph may be in a bad state."));
				}
				Admit(MainGraphNodes[Index], MoveTemp(Retried));
			}
		}

		PrescanComposites(MainGraph, /*Depth*/ 0);

		// Tunnel tables must be complete before resolving data sources.
		bBuildComplete = true;
		TArray<FBlueprintDslSnapNode*> Swept;
		Swept.Reserve(Nodes.Num());
		for (const TPair<const UEdGraphNode*, TUniquePtr<FBlueprintDslSnapNode>>& Pair : Nodes)
		{
			Swept.Add(Pair.Value.Get());
		}

		// Record only composite outputs that redirect to an inner producer or literal.
		for (const TPair<const UEdGraphNode*, FBlueprintDslCompositeRegion>& Region : CompositeRegions)
		{
			const FBlueprintDslSnapNode& Record = NodeFor(Region.Key);
			for (int32 Index = 0; Index < Record.Info.OutputPins.Num(); ++Index)
			{
				if (!IsExecPin(Record.Info.OutputPins[Index]))
				{
					FBlueprintDslPinRef Ref;
					Ref.Node = const_cast<UEdGraphNode*>(Region.Key);
					Ref.IndexId = Index;
					Ref.Direction = EGPD_Output;
					OutKeyRedirects.Add(FOutKey(Region.Key, Index), ResolveSource(Ref));
				}
			}
		}

		// Resolve every connected input to its fixed-point source.
		for (FBlueprintDslSnapNode* Record : Swept)
		{
			ResolveNodePins(*Record);
		}

		/** Each knot's chased exec destination (identity semantics for everything else).
		 *  Nodes read later compute their own destination in NodeFor. */
		for (FBlueprintDslSnapNode* Record : Swept)
		{
			if (Record->Kind == EBlueprintDslNodeKind::Knot)
			{
				Record->KnotExecDest = ChaseExecKnots(Record->Node);
			}
		}

		if (bWithCommentBoxes)
		{
			BuildCommentBoxes();
		}
	}

	FBlueprintDslSnapNode& FBlueprintDslRaiseSnapshot::Admit(const UEdGraphNode* Node, FBlueprintDslNodeInfo&& Info)
	{
		// Data sources point into a record's pins, so a record is never replaced.
		checkf(!Nodes.Contains(Node), TEXT("node admitted twice"));
		TUniquePtr<FBlueprintDslSnapNode>& Slot = Nodes.Add(Node, MakeUnique<FBlueprintDslSnapNode>());
		FBlueprintDslSnapNode& Record = *Slot;
		Record.Node = Node;
		Record.Info = MoveTemp(Info);
		ClassifyNode(Record);
		FlattenSplitPins(Record);
		return Record;
	}

	const FBlueprintDslSnapNode& FBlueprintDslRaiseSnapshot::NodeFor(const UEdGraphNode* Node)
	{
		if (const TUniquePtr<FBlueprintDslSnapNode>* Found = Nodes.Find(Node))
		{
			return **Found;
		}
		// Cache failed on-demand reads for safe downstream validation.
		FBlueprintDslNodeInfo Info = Ops->GetNodeInfo(const_cast<UEdGraphNode*>(Node));
		if (IsSwallowedInfo(Info))
		{
			FailSink(ErrorCodes::NodeInfoUnreadable, EGraphDslErrorKind::Internal, TEXT("Could not read node info - graph may be in a bad state."));
		}
		FBlueprintDslSnapNode& Record = Admit(Node, MoveTemp(Info));
		if (bBuildComplete)
		{
			ResolveNodePins(Record);
			if (Record.Kind == EBlueprintDslNodeKind::Knot)
			{
				Record.KnotExecDest = ChaseExecKnots(Node);
			}
		}
		return Record;
	}

	void FBlueprintDslRaiseSnapshot::ClassifyNode(FBlueprintDslSnapNode& Record) const
	{
		const FBlueprintDslNodeInfo& Info = Record.Info;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			Record.bHasExecIn |= IsExecPin(Pin);
		}
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			Record.bHasExecOut |= IsExecPin(Pin);
		}
		Record.bIsValidatedGet = IsValidatedGetShape(Info);

		/** Exact class identity wins over title-derived |Name ids, which can collide with reserved
		 *  reroute or return spellings, and tells composites, math expressions and tunnels apart. */
		auto ClassIs = [&Info](const UClass* Class)
		{
			return NodeClassIs(Info.NodeClass, *Class);
		};
		auto TypeIs = [&Info](const FString& Name)
		{
			return Info.TypeId.Equals(Name, ESearchCase::CaseSensitive);
		};
		if (ClassIs(UK2Node_Timeline::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::Timeline;
		}
		else if (ClassIs(UK2Node_Composite::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::Composite;
		}
		else if (ClassIs(UK2Node_MathExpression::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::MathExpression;
		}
		else if (ClassIs(UK2Node_Tunnel::StaticClass()))
		{
			/** In a macro or collapsed graph read on its own, the entry tunnel is the entry, a plain
			 *  node like an event, and the exit tunnel ends the flows that reach it. */
			const bool bOwnTunnel = Info.Node && Info.Node->GetGraph() == MainGraph;
			Record.Kind = !bOwnTunnel ? EBlueprintDslNodeKind::Tunnel
				: Record.bHasExecIn ? EBlueprintDslNodeKind::Exit
				: EBlueprintDslNodeKind::Plain;
		}
		else if (ClassIs(UK2Node_AddComponent::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::AddComponent;
		}
		// Token kinds classify with their class vouching, so a dead node whose title fallback
		// spells a token's text stays a plain (refused) call instead of a structural kind.
		else if (NodeIsFixedKind(Info, *UK2Node_Knot::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::Knot;
		}
		else if (NodeIsFixedKind(Info, *UK2Node_FunctionResult::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::Return;
		}
		else if (NodeIsFixedKind(Info, *UK2Node_IfThenElse::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::Branch;
		}
		else if (NodeIsFixedKind(Info, *UK2Node_ExecutionSequence::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::Sequence;
		}
		else if (TypeIs(WhileLoopType()))
		{
			Record.Kind = EBlueprintDslNodeKind::While;
		}
		else if (NodeIsFixedKind(Info, *UK2Node_MultiGate::StaticClass()))
		{
			Record.Kind = EBlueprintDslNodeKind::MultiGate;
		}
		else if (TypeIs(ForLoopType()))
		{
			Record.Kind = EBlueprintDslNodeKind::ForLoop;
		}
		else if (TypeIs(ForLoopBreakType()))
		{
			Record.Kind = EBlueprintDslNodeKind::ForLoopBreak;
		}
		else if (TypeIs(ForEachLoopType()))
		{
			Record.Kind = EBlueprintDslNodeKind::ForEach;
		}
		else if (TypeIs(ForEachBreakType()))
		{
			Record.Kind = EBlueprintDslNodeKind::ForEachBreak;
		}
		/** Switches classify structurally (enum and typed switches spell type references, so no
		 *  id shape identifies them); fake ops set the same flag on their switch models. */
		else if (Info.bSwitchNode)
		{
			Record.Kind = EBlueprintDslNodeKind::Switch;
		}
	}

	void FBlueprintDslRaiseSnapshot::FlattenSplitPins(FBlueprintDslSnapNode& Record) const
	{
		const UEdGraphNode* Node = Record.Node;
		if (!Node || Node->Pins.IsEmpty())
		{
			return;
		}

		/** Build one tree per hidden split parent in native pin order. Leaves retain their
		 *  case-sensitive interface pin or output index. */
		TFunction<TUniquePtr<FBlueprintDslSplitPin>(const UEdGraphPin&, const FString*)> BuildTree =
			[&BuildTree, &Record](const UEdGraphPin& Pin, const FString* ParentName) -> TUniquePtr<FBlueprintDslSplitPin>
		{
			TUniquePtr<FBlueprintDslSplitPin> Result = MakeUnique<FBlueprintDslSplitPin>();
			Result->PinName = Pin.PinName.ToString();
			Result->MemberName = ParentName ? SplitMemberName(Pin, *ParentName) : Result->PinName;
			Result->TypeId = UE::BlueprintReferences::PinTypeToText(Pin.PinType);
			// K2's rule for a pin that takes no default: by-ref and not an AutoCreateRefTerm parameter.
			Result->bIsReference = Pin.PinType.bIsReference && !UEdGraphSchema_K2::IsAutoCreateRefTerm(&Pin);
			const UObject* Sub = Pin.PinType.PinSubCategoryObject.Get();
			const UScriptStruct* SubStruct = Cast<UScriptStruct>(Sub);
			Result->StructName = Sub ? Sub->GetName() : FString();
			Result->StructSpelling = SubStruct ? UE::BlueprintReferences::GetTypeReference(*SubStruct) : FString();
			Result->Struct = SubStruct;
			for (const UEdGraphPin* Child : Pin.SubPins)
			{
				if (Child)
				{
					Result->Children.Add(BuildTree(*Child, &Result->PinName));
				}
			}
			if (Result->Children.IsEmpty())
			{
				if (Pin.Direction == EGPD_Input)
				{
					for (const FBlueprintDslPinInfo& Seam : Record.Info.InputPins)
					{
						if (Seam.Name.Equals(Result->PinName, ESearchCase::CaseSensitive))
						{
							Result->SeamPin = &Seam;
							break;
						}
					}
				}
				else
				{
					Result->SeamIdx = Record.Info.OutputPins.IndexOfByPredicate(
						[Result = Result.Get()](const FBlueprintDslPinInfo& Seam)
						{
							return Seam.Name.Equals(Result->PinName, ESearchCase::CaseSensitive);
						});
				}
			}
			return Result;
		};

		TMap<const UEdGraphPin*, const FBlueprintDslSplitPin*> RootByNative;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->ParentPin || Pin->SubPins.IsEmpty())
			{
				continue;
			}
			TUniquePtr<FBlueprintDslSplitPin> Root = BuildTree(*Pin, nullptr);
			RootByNative.Add(Pin, Root.Get());
			(Pin->Direction == EGPD_Input ? Record.InputSplitRoots : Record.OutputSplitRoots).Add(MoveTemp(Root));
		}
		if (RootByNative.IsEmpty())
		{
			return;
		}

		/** Map each interface leaf to its top-level split root. The first case-sensitive name
		 *  match in each direction wins. An unsplit pin has no map entry. */
		auto TopRootOf = [&RootByNative, Node](const FString& Name, EEdGraphPinDirection Direction) -> const FBlueprintDslSplitPin*
		{
			const UEdGraphPin* Native = nullptr;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && Pin->Direction == Direction
					&& Pin->PinName.ToString().Equals(Name, ESearchCase::CaseSensitive))
				{
					Native = Pin;
					break;
				}
			}
			if (!Native || !Native->ParentPin)
			{
				return nullptr;
			}
			const UEdGraphPin* Top = nullptr;
			for (const UEdGraphPin* Parent = Native->ParentPin; Parent; Parent = Parent->ParentPin)
			{
				Top = Parent;
			}
			const FBlueprintDslSplitPin* const* Found = RootByNative.Find(Top);
			return Found ? *Found : nullptr;
		};
		for (const FBlueprintDslPinInfo& Pin : Record.Info.InputPins)
		{
			if (const FBlueprintDslSplitPin* Root = TopRootOf(Pin.Name, EGPD_Input))
			{
				Record.InputLeafRoot.Add(&Pin, Root);
				Record.bHasSplitInputs = true;
			}
		}
		for (int32 Index = 0; Index < Record.Info.OutputPins.Num(); ++Index)
		{
			if (const FBlueprintDslSplitPin* Root = TopRootOf(Record.Info.OutputPins[Index].Name, EGPD_Output))
			{
				Record.OutputLeafRoot.Add(Index, Root);
			}
		}
	}

	void FBlueprintDslRaiseSnapshot::ResolveNodePins(FBlueprintDslSnapNode& Record)
	{
		for (const FBlueprintDslPinInfo& Pin : Record.Info.InputPins)
		{
			if (!Pin.ConnectedPins.IsEmpty())
			{
				TArray<FBlueprintDslDataSource> Sources;
				Sources.Reserve(Pin.ConnectedPins.Num());
				for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
				{
					/** Reroutes that carry one producer into the pin compile to one link, as the compiler does not
					 *  link a pin twice, so the producer is one source. Read twice, it would not write back. */
					FBlueprintDslDataSource Source = ResolveSource(Connected);
					const bool bSeen = Source.Kind == FBlueprintDslDataSource::EKind::Producer
						&& Sources.ContainsByPredicate([&Source](const FBlueprintDslDataSource& Other)
						{
							return Other.Kind == FBlueprintDslDataSource::EKind::Producer && Other.Node == Source.Node && Other.OutputIdx == Source.OutputIdx;
						});
					if (!bSeen)
					{
						Sources.Add(MoveTemp(Source));
					}
				}
				DataSources.Add(&Pin, MoveTemp(Sources));
			}
		}
	}

	FBlueprintDslDataSource FBlueprintDslRaiseSnapshot::ResolveSource(FBlueprintDslPinRef Start)
	{
		/** Follow reroutes and tunnel redirects to a fixed point; the hop limit catches cycles
		 *  that cross boundary types. */
		FBlueprintDslDataSource Result;
		const UEdGraphNode* Node = Start.Node;
		int32 Idx = Start.IndexId;
		int32 Hops = 0;
		for (;;)
		{
			{
				TSet<const UEdGraphNode*> Visited;
				const FBlueprintDslSnapNode* Record = &NodeFor(Node);
				while (Record->Kind == EBlueprintDslNodeKind::Knot)
				{
					if (Visited.Contains(Node))
					{
						Result.Kind = FBlueprintDslDataSource::EKind::KnotCycle;
						return Result;
					}
					Visited.Add(Node);
					const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Record->Info);
					if (Ins.IsEmpty() || Ins[0]->ConnectedPins.IsEmpty())
					{
						// A dead-end reroute chain resolves to the final reroute's stored default.
						Result.Kind = FBlueprintDslDataSource::EKind::Literal;
						Result.LiteralPin = Ins.IsEmpty() ? nullptr : Ins[0];
						return Result;
					}
					const FBlueprintDslPinRef& Next = Ins[0]->ConnectedPins[0];
					Node = Next.Node;
					Idx = Next.IndexId;
					Record = &NodeFor(Node);
				}
			}
			const FOutKey Key(Node, Idx);
			if (const FBlueprintDslPinInfo* const* Literal = TunnelLiterals.Find(Key))
			{
				Result.Kind = FBlueprintDslDataSource::EKind::Literal;
				Result.LiteralPin = *Literal;
				return Result;
			}
			const FOutKey* Redirect = TunnelRedirects.Find(Key);
			if (!Redirect)
			{
				Result.Kind = FBlueprintDslDataSource::EKind::Producer;
				Result.Node = Node;
				Result.OutputIdx = Idx;
				return Result;
			}
			if (++Hops > 256)
			{
				// A composite wired into itself chains redirects forever.
				Result.Kind = FBlueprintDslDataSource::EKind::TunnelCycle;
				return Result;
			}
			Node = Redirect->Key;
			Idx = Redirect->Value;
		}
	}

	const UEdGraphNode* FBlueprintDslRaiseSnapshot::ChaseExecKnots(const UEdGraphNode* Node)
	{
		TSet<const UEdGraphNode*> Seen;
		while (Node && !Seen.Contains(Node))
		{
			const FBlueprintDslSnapNode& Record = NodeFor(Node);
			if (Record.Kind != EBlueprintDslNodeKind::Knot)
			{
				break;
			}
			Seen.Add(Node);
			const UEdGraphNode* Next = nullptr;
			for (const FBlueprintDslPinInfo& Pin : Record.Info.OutputPins)
			{
				if (IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty())
				{
					Next = Pin.ConnectedPins[0].Node;
					break;
				}
			}
			if (!Next)
			{
				break; // a dead-end chain terminates at its last knot
			}
			Node = Next;
		}
		return Node;
	}

	void FBlueprintDslRaiseSnapshot::PrescanComposites(UEdGraph* Graph, int32 Depth)
	{
		if (!Graph || Depth > 32)
		{
			return; // Deeper composites fail only if emission reaches them.
		}
		const TArray<UEdGraphNode*> GraphNodes = Depth == 0 ? MainGraphNodes : Ops->GetNodes(Graph);
		if (Depth > 0)
		{
			// Bound-graph read failures remain local until a validated splice reaches them.
			const TArray<FBlueprintDslNodeInfo> Infos = Ops->GetNodeInfos(GraphNodes);
			for (int32 Index = 0; Index < GraphNodes.Num() && Index < Infos.Num(); ++Index)
			{
				InnerGraphNodes.AddUnique(GraphNodes[Index]);
				if (!Nodes.Contains(GraphNodes[Index]))
				{
					Admit(GraphNodes[Index], CopyTemp(Infos[Index]));
				}
			}
		}
		for (UEdGraphNode* Node : GraphNodes)
		{
			const FBlueprintDslSnapNode& Record = NodeFor(Node);
			const FBlueprintDslNodeInfo& Info = Record.Info;
			// A collapsed graph with exec pins reads on its own; a pure one and a math expression dissolve into their parent.
			const bool bMathExpression = Record.Kind == EBlueprintDslNodeKind::MathExpression;
			if ((Record.Kind != EBlueprintDslNodeKind::Composite && !bMathExpression) || IsCollapsedAnchor(Node))
			{
				continue;
			}
			auto Refuse = [this, Node, &Info](const FString& Why)
			{
				CompositeRefusals.Add(Node, FString::Printf(
					TEXT("Collapsed graph \"%s\" cannot be read: %s"), *Info.Title, *Why));
			};
			int32 ExecIns = 0;
			int32 WiredExecOut = INDEX_NONE;
			int32 ExecOuts = 0;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				ExecIns += IsExecPin(Pin) ? 1 : 0;
			}
			for (int32 Index = 0; Index < Info.OutputPins.Num(); ++Index)
			{
				if (IsExecPin(Info.OutputPins[Index]))
				{
					++ExecOuts;
					if (!Info.OutputPins[Index].ConnectedPins.IsEmpty())
					{
						WiredExecOut = Index;
					}
				}
			}
			// Math-expression composites must remain pure and use only data redirects.
			if (bMathExpression && (ExecIns > 0 || ExecOuts > 0))
			{
				Refuse(TEXT("a math-expression node with exec pins has no text spelling."));
				continue;
			}
			if (ExecIns > 1 || ExecOuts > 1)
			{
				Refuse(TEXT("it has more than one exec pin on a side; only single-entry, single-exit collapsed graphs have a text spelling."));
				continue;
			}
			UEdGraph* Bound = BoundGraphOfNode(Node);
			if (!Bound)
			{
				Refuse(TEXT("its bound graph is missing."));
				continue;
			}
			/** Two composites cannot splice the same bound graph because each inner node can
			 *  belong to only one emitted region. */
			bool bShared = false;
			for (const TPair<const UEdGraphNode*, FString>& Prior : BoundGraphOwners)
			{
				bShared |= Prior.Value.Equals(Bound->GetPathName(), ESearchCase::CaseSensitive);
			}
			if (bShared)
			{
				Refuse(TEXT("another collapsed node shares its bound graph."));
				continue;
			}
			BoundGraphOwners.Add(Node, Bound->GetPathName());
			// Build nested redirects before this composite records references through them.
			PrescanComposites(Bound, Depth + 1);
			const UEdGraphNode* EntryTunnel = nullptr;
			const UEdGraphNode* ExitTunnel = nullptr;
			bool bTunnelShapeOk = true;
			/** Pin direction identifies entry and exit tunnels. Assign zero-pin tunnels last to
			 *  keep the result independent of node order. */
			TArray<const UEdGraphNode*> ZeroPinTunnels;
			for (UEdGraphNode* Inner : Ops->GetNodes(Bound))
			{
				const FBlueprintDslSnapNode& InnerRecord = NodeFor(Inner);
				if (InnerRecord.Kind != EBlueprintDslNodeKind::Tunnel)
				{
					continue;
				}
				const bool bHasIns = !InnerRecord.Info.InputPins.IsEmpty();
				const bool bHasOuts = !InnerRecord.Info.OutputPins.IsEmpty();
				if (bHasIns && bHasOuts)
				{
					bTunnelShapeOk = false;
					break;
				}
				if (!bHasIns && !bHasOuts)
				{
					ZeroPinTunnels.Add(Inner);
					continue;
				}
				const UEdGraphNode*& Slot = bHasIns ? ExitTunnel : EntryTunnel;
				if (Slot)
				{
					bTunnelShapeOk = false;
					break;
				}
				Slot = Inner;
			}
			for (const UEdGraphNode* ZeroPin : ZeroPinTunnels)
			{
				if (!bTunnelShapeOk)
				{
					break;
				}
				const UEdGraphNode*& Slot = EntryTunnel ? ExitTunnel : EntryTunnel;
				if (Slot)
				{
					bTunnelShapeOk = false;
					break;
				}
				Slot = ZeroPin;
			}
			if (!bTunnelShapeOk || !EntryTunnel || !ExitTunnel)
			{
				Refuse(TEXT("its boundary tunnels are not the single entry + single exit shape."));
				continue;
			}
			const FBlueprintDslNodeInfo& EntryInfo = NodeFor(EntryTunnel).Info;
			const FBlueprintDslNodeInfo& ExitInfo = NodeFor(ExitTunnel).Info;
			FBlueprintDslCompositeRegion Region;
			Region.EntryTunnel = EntryTunnel;
			Region.ExitTunnel = ExitTunnel;
			bool bExitExecWired = false;
			for (const FBlueprintDslPinInfo& Pin : ExitInfo.InputPins)
			{
				bExitExecWired |= IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty();
			}
			for (const FBlueprintDslPinInfo& Pin : EntryInfo.OutputPins)
			{
				if (IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty())
				{
					Region.InnerStart = Pin.ConnectedPins[0].Node;
				}
			}
			if (WiredExecOut != INDEX_NONE)
			{
				Region.ThenTarget = Info.OutputPins[WiredExecOut].ConnectedPins[0].Node;
			}
			// An outer continuation is valid only when inner execution reaches the exit tunnel.
			if (Region.ThenTarget && !bExitExecWired)
			{
				Refuse(TEXT("its inner flow never reaches its exit, so the statements after it cannot be represented in text order."));
				continue;
			}
			/** Commit tunnel redirects only after every boundary pin matches, preventing partial
			 *  redirects from a rejected composite. */
			TArray<TPair<FOutKey, FOutKey>> PendingRedirects;
			TArray<TPair<FOutKey, const FBlueprintDslPinInfo*>> PendingLiterals;
			bool bPinsOk = true;
			for (const FBlueprintDslPinInfo& In : Info.InputPins)
			{
				if (IsExecPin(In))
				{
					continue;
				}
				int32 TunnelIdx = INDEX_NONE;
				for (int32 Index = 0; Index < EntryInfo.OutputPins.Num(); ++Index)
				{
					if (EntryInfo.OutputPins[Index].Name.Equals(In.Name, ESearchCase::CaseSensitive))
					{
						TunnelIdx = Index;
						break;
					}
				}
				if (TunnelIdx == INDEX_NONE)
				{
					bPinsOk = false;
					break;
				}
				const FOutKey TunnelKey(EntryTunnel, TunnelIdx);
				if (!In.ConnectedPins.IsEmpty())
				{
					PendingRedirects.Emplace(TunnelKey, FOutKey(In.ConnectedPins[0].Node, In.ConnectedPins[0].IndexId));
				}
				else
				{
					PendingLiterals.Emplace(TunnelKey, &In);
				}
			}
			for (int32 OutIdx = 0; bPinsOk && OutIdx < Info.OutputPins.Num(); ++OutIdx)
			{
				const FBlueprintDslPinInfo& Out = Info.OutputPins[OutIdx];
				if (IsExecPin(Out))
				{
					continue;
				}
				const FBlueprintDslPinInfo* ExitPin = nullptr;
				for (const FBlueprintDslPinInfo& Pin : ExitInfo.InputPins)
				{
					if (Pin.Name.Equals(Out.Name, ESearchCase::CaseSensitive))
					{
						ExitPin = &Pin;
						break;
					}
				}
				if (!ExitPin)
				{
					bPinsOk = false;
					break;
				}
				const FOutKey CompositeKey(Node, OutIdx);
				if (!ExitPin->ConnectedPins.IsEmpty())
				{
					PendingRedirects.Emplace(CompositeKey, FOutKey(ExitPin->ConnectedPins[0].Node, ExitPin->ConnectedPins[0].IndexId));
				}
				else
				{
					PendingLiterals.Emplace(CompositeKey, ExitPin);
				}
			}
			if (!bPinsOk)
			{
				Refuse(TEXT("its pins do not mirror its boundary tunnels' pins."));
				continue;
			}
			for (TPair<FOutKey, FOutKey>& Pending : PendingRedirects)
			{
				TunnelRedirects.Add(Pending.Key, Pending.Value);
			}
			for (const TPair<FOutKey, const FBlueprintDslPinInfo*>& Pending : PendingLiterals)
			{
				TunnelLiterals.Add(Pending.Key, Pending.Value);
			}
			CompositeRegions.Add(Node, Region);
		}
	}

	void FBlueprintDslRaiseSnapshot::BuildCommentBoxes()
	{
		// Map nodes to containing boxes, outermost first. Empty boxes have no statement run.
		const TArray<UEdGraphNode*> Boxes = Ops->ListCommentBoxes(MainGraph);
		TSet<const UEdGraphNode*> BoxSet;
		for (const UEdGraphNode* Box : Boxes)
		{
			BoxSet.Add(Box);
		}
		TMap<const UEdGraphNode*, int32> BoxMemberCount;
		for (UEdGraphNode* Box : Boxes)
		{
			FBlueprintDslCommentBox& Record = CommentBoxes.Add(Box);
			// Failed box reads use geometric membership and report only if emission reaches them.
			Record.Info = Ops->GetCommentInfo(Box);
			for (const UEdGraphNode* Member : Record.Info.RegisteredMembers)
			{
				Record.Members.Add(Member);
			}
			if (Record.Members.IsEmpty())
			{
				// Loaded assets may require geometric membership from the serialized rectangle.
				for (const UEdGraphNode* Member : NodesInBoxRect(Box, MainGraphNodes,
					[&BoxSet](const UEdGraphNode* Candidate) { return BoxSet.Contains(Candidate); }))
				{
					Record.Members.Add(Member);
				}
			}
			BoxMemberCount.Add(Box, Record.Members.Num());
			for (const UEdGraphNode* Member : Record.Members)
			{
				NodeToBoxes.FindOrAdd(Member).Add(Box);
			}
		}
		auto RectOf = [](const UEdGraphNode* Box)
		{
			return FIntRect(FIntPoint(Box->NodePosX, Box->NodePosY),
				FIntPoint(Box->NodePosX + Box->NodeWidth, Box->NodePosY + Box->NodeHeight));
		};
		/** Nesting follows registration, the same relation the layout rebuilds boxes from.
		 *  Rectangles alone cannot say which of two boxes wrapping the same nodes is outer. */
		TArray<TSet<const UEdGraphNode*>> Registered;
		TArray<FIntRect> Rects;
		for (UEdGraphNode* Box : Boxes)
		{
			TSet<const UEdGraphNode*>& Members = Registered.AddDefaulted_GetRef();
			for (const UEdGraphNode* Member : CommentBoxes.FindChecked(Box).Info.RegisteredMembers)
			{
				if (!BoxSet.Contains(Member))
				{
					Members.Add(Member);
				}
			}
			Rects.Add(RectOf(Box));
		}
		const TArray<int32> ParentBox = CommentBoxParents(Boxes, Registered, Rects);
		for (int32 I = 0; I < Boxes.Num(); ++I)
		{
			int32 Depth = 1;
			for (int32 Walk = ParentBox[I], Hops = 0; Walk != INDEX_NONE && Hops < Boxes.Num(); Walk = ParentBox[Walk], ++Hops)
			{
				++Depth;
			}
			CommentBoxes.FindChecked(Boxes[I]).Depth = Depth;
		}
		for (TPair<const UEdGraphNode*, TArray<const UEdGraphNode*>>& Pair : NodeToBoxes)
		{
			// Depth, text, geometry, font, and color make stacked-box ordering deterministic.
			Algo::StableSort(Pair.Value, [this, &BoxMemberCount, &RectOf](const UEdGraphNode* A, const UEdGraphNode* B)
			{
				const int32 CountA = BoxMemberCount.FindChecked(A);
				const int32 CountB = BoxMemberCount.FindChecked(B);
				if (CountA != CountB)
				{
					return CountA > CountB;
				}
				const FBlueprintDslCommentBox& RecordA = CommentBoxes.FindChecked(A);
				const FBlueprintDslCommentBox& RecordB = CommentBoxes.FindChecked(B);
				if (RecordA.Depth != RecordB.Depth)
				{
					return RecordA.Depth < RecordB.Depth;
				}
				const int32 TextOrder = RecordA.Info.Text.Compare(RecordB.Info.Text, ESearchCase::CaseSensitive);
				if (TextOrder != 0)
				{
					return TextOrder < 0;
				}
				const FIntRect RectA = RectOf(A);
				const FIntRect RectB = RectOf(B);
				if (RectA.Min.Y != RectB.Min.Y)
				{
					return RectA.Min.Y < RectB.Min.Y;
				}
				if (RectA.Min.X != RectB.Min.X)
				{
					return RectA.Min.X < RectB.Min.X;
				}
				if (RecordA.Info.FontSize != RecordB.Info.FontSize)
				{
					return RecordA.Info.FontSize < RecordB.Info.FontSize;
				}
				const FLinearColor& ColorA = RecordA.Info.Color;
				const FLinearColor& ColorB = RecordB.Info.Color;
				if (ColorA.R != ColorB.R)
				{
					return ColorA.R < ColorB.R;
				}
				if (ColorA.G != ColorB.G)
				{
					return ColorA.G < ColorB.G;
				}
				if (ColorA.B != ColorB.B)
				{
					return ColorA.B < ColorB.B;
				}
				return ColorA.A < ColorB.A;
			});
		}
	}
}
