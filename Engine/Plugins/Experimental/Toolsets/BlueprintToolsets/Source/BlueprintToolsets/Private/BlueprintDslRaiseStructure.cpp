// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslRaiseStructure.h"

#include "BlueprintDslShared.h"
#include "EdGraph/EdGraphNode.h"

namespace UE::GraphDsl::BlueprintDsl
{
	// DFS frames store indices because discovering edges can reallocate the CFG.
	struct FDiscoverFrame
	{
		int32 Id = INDEX_NONE;
		int32 NextChild = 0;
	};

	int32 FBlueprintDslRaiseStructure::IdFor(const FCfgKey& Key)
	{
		if (const int32* Existing = KeyToId.Find(Key))
		{
			return *Existing;
		}
		const int32 Id = Cfg.AddDefaulted();
		Cfg[Id].Key = Key;
		KeyToId.Add(Key, Id);
		return Id;
	}

	FBlueprintDslRaiseStructure::EShape FBlueprintDslRaiseStructure::ShapeOf(const FBlueprintDslSnapNode& Record) const
	{
		/** Dispatch exact node kinds first, followed by validated gets, connected non-`then`
		 *  exec outputs, and finally plain calls. */
		switch (Record.Kind)
		{
		case EBlueprintDslNodeKind::Timeline: return EShape::MultiCont;
		case EBlueprintDslNodeKind::Tunnel: return EShape::Refusal;
		case EBlueprintDslNodeKind::Return:
		case EBlueprintDslNodeKind::Exit: return EShape::Return;
		case EBlueprintDslNodeKind::Branch: return EShape::Branch;
		case EBlueprintDslNodeKind::ForLoop:
		case EBlueprintDslNodeKind::ForLoopBreak:
		case EBlueprintDslNodeKind::ForEach:
		case EBlueprintDslNodeKind::ForEachBreak:
		case EBlueprintDslNodeKind::While: return EShape::Loop;
		// A MultiGate fires one output per arrival; its outputs read as named sections, as a switch's cases do.
		case EBlueprintDslNodeKind::MultiGate: return EShape::MultiCont;
		case EBlueprintDslNodeKind::Switch: return EShape::Switch;
		case EBlueprintDslNodeKind::AddComponent: return EShape::Call;
		default: break;
		}
		if (Record.bIsValidatedGet)
		{
			return EShape::ValidatedGet;
		}
		for (const FBlueprintDslPinInfo& Pin : Record.Info.OutputPins)
		{
			if (IsExecPin(Pin) && !Pin.Name.Equals(PinThen, ESearchCase::CaseSensitive)
				&& !Pin.ConnectedPins.IsEmpty())
			{
				return EShape::MultiCont;
			}
		}
		return EShape::Call;
	}

	const FBlueprintDslPinRef* FBlueprintDslRaiseStructure::WireOf(const FBlueprintDslNodeInfo& Info, const TCHAR* PinName) const
	{
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			if (IsExecPin(Pin) && Pin.Name.Equals(PinName, ESearchCase::CaseSensitive))
			{
				return Pin.ConnectedPins.IsEmpty() ? nullptr : &Pin.ConnectedPins[0];
			}
		}
		return nullptr;
	}

	FBlueprintDslRaiseStructure::FCfgEdge FBlueprintDslRaiseStructure::ResolveEdge(const FBlueprintDslPinRef* Wire)
	{
		FCfgEdge Edge;
		if (!Wire || !Wire->Node)
		{
			return Edge;
		}
		const UEdGraphNode* Node = Wire->Node;
		int32 Arrival = Wire->IndexId;
		TSet<const UEdGraphNode*> SeenKnots;
		while (Snapshot->NodeFor(Node).Kind == EBlueprintDslNodeKind::Knot)
		{
			if (SeenKnots.Contains(Node))
			{
				// A reroute-only execution cycle has no statement-level spelling.
				FailReentry(Node);
				return Edge;
			}
			SeenKnots.Add(Node);
			/** Carry a reroute's comment boxes on the edge so a box whose first reachable
			 *  member is a reroute still labels the next emitted statement. */
			if (const TArray<const UEdGraphNode*>* Boxes = Snapshot->BoxesFor(Node))
			{
				Edge.KnotBoxOpens.Append(*Boxes);
			}
			const FBlueprintDslPinRef* Hop = nullptr;
			for (const FBlueprintDslPinInfo& Pin : Snapshot->NodeFor(Node).Info.OutputPins)
			{
				if (IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty())
				{
					Hop = &Pin.ConnectedPins[0];
					break;
				}
			}
			if (!Hop || !Hop->Node)
			{
				// A terminal node keyed by the final reroute lets dead-end arms converge.
				Edge.Target = IdFor(FCfgKey{ Node, SubDeadEnd });
				return Edge;
			}
			Node = Hop->Node;
			Arrival = Hop->IndexId;
		}

		const FBlueprintDslSnapNode& Record = Snapshot->NodeFor(Node);

		// Exit tunnels map to their composite's local splice boundary.
		if (Record.Kind == EBlueprintDslNodeKind::Tunnel)
		{
			if (const UEdGraphNode* const* Composite = ExitTunnelOwners.Find(Node))
			{
				Edge.Target = IdFor(FCfgKey{ *Composite, SubLocalExit });
				return Edge;
			}
		}

		// A non-default exec input is its own CFG node; the default input is the plain node.
		const FBlueprintDslNodeInfo& Info = Record.Info;
		const bool bNamedInput = Info.InputPins.IsValidIndex(Arrival) && IsExecPin(Info.InputPins[Arrival])
			&& Arrival != FirstExecInputIndex(Info);
		Edge.Target = IdFor(FCfgKey{ Node, bNamedInput ? Arrival : INDEX_NONE });
		return Edge;
	}

	TArray<TPair<FString, const FBlueprintDslPinRef*>> FBlueprintDslRaiseStructure::ArmWires(int32 Id)
	{
		TArray<TPair<FString, const FBlueprintDslPinRef*>> Wires;
		const FCfgKey Key = Cfg[Id].Key;
		if (!Key.Node || Key.Sub < INDEX_NONE)
		{
			return Wires;
		}
		// Only the owning arrival fans out; every other arrival is a terminal leaf.
		if (!Cfg[Id].bOwner)
		{
			return Wires;
		}
		const FBlueprintDslSnapNode& Record = Snapshot->NodeFor(Key.Node);
		const FBlueprintDslNodeInfo& Info = Record.Info;
		switch (ShapeOf(Record))
		{
		case EShape::Return:
		case EShape::Refusal:
			break;
		case EShape::Call:
			Wires.Emplace(FString(PinThen), WireOf(Info, PinThen));
			break;
		case EShape::Branch:
			Wires.Emplace(FString(PinThen), WireOf(Info, PinThen));
			Wires.Emplace(FString(PinElse), WireOf(Info, PinElse));
			break;
		case EShape::Loop:
			Wires.Emplace(FString(PinLoopBody), WireOf(Info, PinLoopBody));
			Wires.Emplace(FString(PinCompleted), WireOf(Info, PinCompleted));
			break;
		case EShape::Composite:
		{
			// The last connected execution output is the outer continuation.
			const FBlueprintDslPinRef* Out = nullptr;
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty())
				{
					Out = &Pin.ConnectedPins[0];
				}
			}
			Wires.Emplace(FString(PinThen), Out);
			break;
		}
		case EShape::ValidatedGet:
			// All exec outs, wired or not (the unwired ones print bare continuations).
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin))
				{
					Wires.Emplace(Pin.Name, Pin.ConnectedPins.IsEmpty() ? nullptr : &Pin.ConnectedPins[0]);
				}
			}
			break;
		case EShape::MultiCont:
		case EShape::Switch:
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty())
				{
					Wires.Emplace(Pin.Name, &Pin.ConnectedPins[0]);
				}
			}
			break;
		}
		return Wires;
	}

	void FBlueprintDslRaiseStructure::PushDiscover(int32 Id, TArray<FDiscoverFrame>& Stack)
	{
		Cfg[Id].Color = 1;
		const FCfgKey Key = Cfg[Id].Key;
		if (Key.Node && Key.Sub >= INDEX_NONE)
		{
			const FBlueprintDslSnapNode& Record = Snapshot->NodeFor(Key.Node);
			/** The earliest exec input any flow enters owns the statement; the other arrivals
			 *  spell as gotos. Pin order, unlike discovery order, survives a Branch whose arms
			 *  the raise flips. A node an earlier entry owns has no owner here. */
			const TArray<FBlueprintDslPinInfo>& Ins = Record.Info.InputPins;
			const int32 Entered = Ins.IndexOfByPredicate([](const FBlueprintDslPinInfo& Pin)
			{
				return IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty();
			});
			const int32 Owner = Entered == FirstExecInputIndex(Record.Info) ? INDEX_NONE : Entered;
			Cfg[Id].bOwner = Key.Sub == Owner && !Claimed->Contains(Key.Node);
			if (Record.Kind == EBlueprintDslNodeKind::Composite)
			{
				if (const FBlueprintDslCompositeRegion* Region = Snapshot->RegionFor(Key.Node))
				{
					/** Register the exit tunnel before resolving inner edges. The last connected
					 *  execution output on the entry tunnel is the splice edge and supplies its
					 *  destination-pin index. */
					if (Region->ExitTunnel)
					{
						ExitTunnelOwners.Add(Region->ExitTunnel, Key.Node);
					}
					if (Region->InnerStart && Region->EntryTunnel)
					{
						const FBlueprintDslNodeInfo& EntryInfo = Snapshot->NodeFor(Region->EntryTunnel).Info;
						const FBlueprintDslPinRef* InnerWire = nullptr;
						for (const FBlueprintDslPinInfo& Pin : EntryInfo.OutputPins)
						{
							if (IsExecPin(Pin) && !Pin.ConnectedPins.IsEmpty())
							{
								InnerWire = &Pin.ConnectedPins[0];
							}
						}
						const FCfgEdge InnerEdge = ResolveEdge(InnerWire);
						CompositeInnerEdges.Add(Key.Node, InnerEdge);
					}
				}
			}
			// ResolveEdge may reallocate the CFG, so do not retain element references across it.
			TArray<FCfgArm> Arms;
			for (const TPair<FString, const FBlueprintDslPinRef*>& Wire : ArmWires(Id))
			{
				FCfgArm Arm;
				Arm.PinName = Wire.Key;
				Arm.bWired = Wire.Value != nullptr;
				if (Arm.bWired)
				{
					Arm.Edge = ResolveEdge(Wire.Value);
				}
				Arms.Add(MoveTemp(Arm));
			}
			Cfg[Id].Arms = MoveTemp(Arms);
		}
		Stack.Add(FDiscoverFrame{ Id, 0 });
	}

	void FBlueprintDslRaiseStructure::Discover(const FCfgEdge& EntryEdge)
	{
		if (EntryEdge.Target == INDEX_NONE)
		{
			return;
		}
		TArray<FDiscoverFrame> Stack;
		if (Cfg[EntryEdge.Target].Color != 0)
		{
			// The pre-claimed entry node needs no discovery.
			return;
		}
		PushDiscover(EntryEdge.Target, Stack);
		while (!Stack.IsEmpty())
		{
			const int32 Id = Stack.Last().Id;
			// Visit a composite's inner splice before its arms to match emission order.
			const FCfgEdge* Inner = Cfg[Id].Key.Sub >= INDEX_NONE
				? CompositeInnerEdges.Find(Cfg[Id].Key.Node)
				: nullptr;
			const int32 ChildCount = (Inner ? 1 : 0) + Cfg[Id].Arms.Num();
			if (Stack.Last().NextChild >= ChildCount)
			{
				Cfg[Id].Color = 2;
				Stack.Pop();
				continue;
			}
			const int32 ChildIdx = Stack.Last().NextChild++;
			const int32 Target = Inner
				? (ChildIdx == 0 ? Inner->Target : Cfg[Id].Arms[ChildIdx - 1].Edge.Target)
				: Cfg[Id].Arms[ChildIdx].Edge.Target;
			if (Target == INDEX_NONE)
			{
				continue;
			}
			if (Cfg[Target].Color == 0)
			{
				// Back-edges (Color 1) pass: structuring spells them as (goto ...) or refuses.
				PushDiscover(Target, Stack);
			}
		}
	}

	bool FBlueprintDslRaiseStructure::IsLeaf(int32 Id) const
	{
		const FCfgNode& Node = Cfg[Id];
		return Node.Key.Node && Node.Key.Sub >= INDEX_NONE && !Node.bOwner;
	}

	int32 FBlueprintDslRaiseStructure::ExecArrivals(const UEdGraphNode* Node) const
	{
		int32 Count = 0;
		TSet<const UEdGraphNode*> SeenKnots;
		TArray<const UEdGraphNode*> Pending{ Node };
		while (!Pending.IsEmpty())
		{
			for (const FBlueprintDslPinInfo& Pin : Snapshot->NodeFor(Pending.Pop()).Info.InputPins)
			{
				if (!IsExecPin(Pin))
				{
					continue;
				}
				for (const FBlueprintDslPinRef& Source : Pin.ConnectedPins)
				{
					if (Source.Node && Snapshot->NodeFor(Source.Node).Kind == EBlueprintDslNodeKind::Knot)
					{
						bool bAlreadySeen = false;
						SeenKnots.Add(Source.Node, &bAlreadySeen);
						if (!bAlreadySeen)
						{
							Pending.Add(Source.Node);
						}
					}
					else
					{
						++Count;
					}
				}
			}
		}
		return Count;
	}

	bool FBlueprintDslRaiseStructure::IsGotoTerminal(int32 Id) const
	{
		const FCfgNode& Node = Cfg[Id];
		if (!Node.bClaimed || !Node.Key.Node || Node.Key.Sub < INDEX_NONE)
		{
			return false;
		}
		const EBlueprintDslNodeKind Kind = Snapshot->KindOf(Node.Key.Node);
		return Kind != EBlueprintDslNodeKind::Return && Kind != EBlueprintDslNodeKind::Exit;
	}

	int32 FBlueprintDslRaiseStructure::ReachMeet(int32 X, int32 Y) const
	{
		// Reachability finds joins beside terminating arms that post-dominance would miss.
		TSet<int32> ReachX;
		TArray<int32> Queue;
		Queue.Add(X);
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const int32 Id = Queue[Head];
			if (ReachX.Contains(Id))
			{
				continue;
			}
			ReachX.Add(Id);
			if (IsGotoTerminal(Id))
			{
				// Emission ends at a goto leaf: the node can be a meet but never a pass-through.
				continue;
			}
			for (const FCfgArm& Arm : Cfg[Id].Arms)
			{
				if (Arm.Edge.Target != INDEX_NONE)
				{
					Queue.Add(Arm.Edge.Target);
				}
			}
		}
		TSet<int32> Visited;
		Queue.Reset();
		Queue.Add(Y);
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const int32 Id = Queue[Head];
			if (Visited.Contains(Id))
			{
				continue;
			}
			Visited.Add(Id);
			if (ReachX.Contains(Id))
			{
				return Id;
			}
			if (IsGotoTerminal(Id))
			{
				continue;
			}
			for (const FCfgArm& Arm : Cfg[Id].Arms)
			{
				if (Arm.Edge.Target != INDEX_NONE)
				{
					Queue.Add(Arm.Edge.Target);
				}
			}
		}
		return INDEX_NONE;
	}

	int32 FBlueprintDslRaiseStructure::JoinFor(const TArray<int32>& ArmTargets) const
	{
		/** Select the first common reachable node for the first live arm pair that has one.
		 *  Pairwise comparison prevents a terminal arm from hiding another pair's join. */
		TArray<int32> Live;
		int32 SinkCount = 0;
		int32 FirstSink = INDEX_NONE;
		for (const int32 Target : ArmTargets)
		{
			if (!IsLeaf(Target))
			{
				Live.Add(Target);
			}
			else
			{
				++SinkCount;
				if (FirstSink == INDEX_NONE)
				{
					FirstSink = Target;
				}
			}
		}
		for (int32 A = 0; A < Live.Num(); ++A)
		{
			for (int32 B = A + 1; B < Live.Num(); ++B)
			{
				const int32 Meet = ReachMeet(Live[A], Live[B]);
				if (Meet != INDEX_NONE)
				{
					return Meet;
				}
			}
		}
		/** Multiple break arms join at one following (break); one live arm beside breaks
		 *  continues after the conditional. */
		if (SinkCount >= 2)
		{
			return FirstSink;
		}
		if (Live.Num() == 1 && SinkCount >= 1)
		{
			return Live[0];
		}
		return INDEX_NONE;
	}

	void FBlueprintDslRaiseStructure::FailStructure(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message)
	{
		bRefused = true;
		FailSink(ErrorCode, Kind, Message);
	}

	void FBlueprintDslRaiseStructure::FailReentry(const UEdGraphNode* Target)
	{
		FailStructure(ErrorCodes::ExecReentry, EGraphDslErrorKind::Schema, FString::Printf(
			TEXT("Exec flow re-enters %s, which cannot carry a ':!label' for a (goto ...) spelling - entry nodes, elif-folded branches, and reroute-only cycles are not labelable. Restructure so the shared chain sits where the flows rejoin, after the branching statement."),
			*Snapshot->NodeFor(Target).Info.TypeId));
	}

	bool FBlueprintDslRaiseStructure::CanGotoTarget(const UEdGraphNode* Target) const
	{
		if (Target == EntryNode || ElifFolded.Contains(Target))
		{
			return false;
		}
		// A collapsed node is kept on write like any other node, so it can anchor a label.
		return true;
	}

	bool FBlueprintDslRaiseStructure::FallsThroughAt(const FCfgEdge& Edge, int32 BoundaryId) const
	{
		// CFG identity includes the exec input, so landing on the boundary is the fall-through.
		return BoundaryId != INDEX_NONE && Edge.Target == BoundaryId;
	}

	FBlueprintDslArm FBlueprintDslRaiseStructure::StructureArm(const FString& PinName, const FCfgEdge& Edge, int32 ArmBoundary, int32 JoinId,
		TArray<const UEdGraphNode*>* OutBoundaryBoxOpens)
	{
		FBlueprintDslArm Arm;
		Arm.PinName = PinName;
		Arm.bWired = Edge.Target != INDEX_NONE;
		Arm.bToBoundary = Arm.bWired && FallsThroughAt(Edge, ArmBoundary);
		Arm.bToJoin = Arm.bWired && JoinId != INDEX_NONE && FallsThroughAt(Edge, JoinId);
		if (Arm.bWired)
		{
			Arm.bAlive = StructureChain(Edge, ArmBoundary, Arm.Body, OutBoundaryBoxOpens);
		}
		/** A wired arm that emits nothing before a live boundary falls through to the
		 *  statement after the join. Emit `_` so the wire survives the write. */
		Arm.bPlaceholder = Arm.bWired && ArmBoundary != INDEX_NONE && Arm.Body.IsEmpty();
		return Arm;
	}

	bool FBlueprintDslRaiseStructure::StructureChain(FCfgEdge Edge, int32 BoundaryId, TArray<FBlueprintDslRegionStmt>& Out,
		TArray<const UEdGraphNode*>* OutBoundaryBoxOpens)
	{
		FCfgEdge Cur = MoveTemp(Edge);
		while (Cur.Target != INDEX_NONE && !bRefused)
		{
			if (FallsThroughAt(Cur, BoundaryId))
			{
				/** An edge that reaches the boundary through reroutes still carries their
				 *  comment boxes. Pass them to the statement that continues at the boundary. */
				if (OutBoundaryBoxOpens)
				{
					OutBoundaryBoxOpens->Append(MoveTemp(Cur.KnotBoxOpens));
				}
				return true;
			}
			// Recursive calls may reallocate the CFG.
			const FCfgKey Key = Cfg[Cur.Target].Key;

			if (Key.Sub == SubLocalExit)
			{
				// Only the splice chain may terminate at its composite's exit tunnel.
				FailStructure(ErrorCodes::TunnelEscape, EGraphDslErrorKind::Schema,
					TEXT("Exec flow escapes through a collapsed-graph boundary tunnel out of statement order; this shape has no text spelling. Expand the collapsed graph in the editor instead."));
				return false;
			}
			if (Key.Sub == SubDeadEnd)
			{
				/** A dead-end knot chain: nothing prints, but the wire's source still pends on
				 *  the write side (the arm placeholder rules decide the spelling). */
				return true;
			}

			const FBlueprintDslSnapNode& Record = Snapshot->NodeFor(Key.Node);

			/** A node whose statement is already claimed, or is owned by another arrival or
			 *  another entry: this flow spells as a leaf that enters it. */
			if (Cfg[Cur.Target].bClaimed || IsLeaf(Cur.Target))
			{
				FBlueprintDslRegionStmt Leaf;
				Leaf.Node = Key.Node;
				Leaf.ArrivalIdx = Key.Sub;
				Leaf.PreBoxOpens = MoveTemp(Cur.KnotBoxOpens);
				if (Record.Kind == EBlueprintDslNodeKind::Return || Record.Kind == EBlueprintDslNodeKind::Exit)
				{
					// Each arriving flow needs its own self-contained return or exit form.
					Leaf.Kind = FBlueprintDslRegionStmt::EKind::ReturnCopy;
				}
				else if (!BreakStack.IsEmpty() && BreakStack.Last() == Cur.Target)
				{
					// (break) enters the innermost loop's Break input.
					Leaf.Kind = FBlueprintDslRegionStmt::EKind::Break;
				}
				else if (CanGotoTarget(Key.Node))
				{
					Leaf.Kind = FBlueprintDslRegionStmt::EKind::Goto;
					GotoTargets->AddUnique(Key.Node);
				}
				else
				{
					FailReentry(Key.Node);
					return false;
				}
				Out.Add(MoveTemp(Leaf));
				return false;
			}
			Cfg[Cur.Target].bClaimed = true;
			Claimed->Add(Key.Node);
			const TArray<FCfgArm> Arms = Cfg[Cur.Target].Arms;

			FBlueprintDslRegionStmt Stmt;
			Stmt.Node = Key.Node;
			Stmt.ArrivalIdx = Key.Sub;
			Stmt.PreBoxOpens = MoveTemp(Cur.KnotBoxOpens);

			const EShape Shape = ShapeOf(Record);
			switch (Shape)
			{
			case EShape::Refusal:
				/** A boundary tunnel reached out of statement order (an entry tunnel,
				 *  or an exit tunnel of an unscanned composite). */
				FailStructure(ErrorCodes::TunnelEscape, EGraphDslErrorKind::Schema,
					TEXT("Exec flow escapes through a collapsed-graph boundary tunnel out of statement order; this shape has no text spelling. Expand the collapsed graph in the editor instead."));
				return false;

			case EShape::Return:
				Stmt.Kind = FBlueprintDslRegionStmt::EKind::Return;
				Out.Add(MoveTemp(Stmt));
				return false;

			case EShape::Call:
				Stmt.Kind = FBlueprintDslRegionStmt::EKind::Call;
				Out.Add(MoveTemp(Stmt));
				Cur = Arms[0].Edge;
				continue;

			case EShape::Composite:
			{
				if (!Snapshot->RegionFor(Key.Node))
				{
					const FString* Why = Snapshot->RefusalFor(Key.Node);
					FailStructure(ErrorCodes::CollapsedGraphUnreadable, EGraphDslErrorKind::Schema, Why ? *Why : FString::Printf(
						TEXT("Collapsed graph \"%s\" cannot be read: it was not scanned - the graph may be malformed."),
						*Record.Info.Title));
					return false;
				}
				Stmt.Kind = FBlueprintDslRegionStmt::EKind::Composite;
				FBlueprintDslArm Inner;
				TArray<const UEdGraphNode*> DeadBoxOpens;
				// An absent splice edge is pass-through.
				bool bInnerAlive = true;
				if (const FCfgEdge* InnerEdge = CompositeInnerEdges.Find(Key.Node))
				{
					const FCfgEdge InnerCopy = *InnerEdge;
					Inner.bWired = true;
					const int32 LocalExit = IdFor(FCfgKey{ Key.Node, SubLocalExit });
					bInnerAlive = StructureChain(InnerCopy, LocalExit, Inner.Body, &DeadBoxOpens);
					if (bRefused)
					{
						return false;
					}
				}
				if (!bInnerAlive)
				{
					/** The spliced body ended at a terminal leaf (a goto back into outer flow),
					 *  so the flat text never reaches the composite's outer continuation. */
					if (Arms[0].bWired)
					{
						FailStructure(ErrorCodes::TunnelEscape, EGraphDslErrorKind::Schema, FString::Printf(
							TEXT("Collapsed graph \"%s\"'s inner flow ends before its exit tunnel, but its outer continuation is wired; the flattened text would leave that continuation unreachable. Expand the collapsed graph in the editor instead."),
							*Record.Info.Title));
						return false;
					}
					Stmt.Arms.Add(MoveTemp(Inner));
					Out.Add(MoveTemp(Stmt));
					return false;
				}
				Stmt.Arms.Add(MoveTemp(Inner));
				Out.Add(MoveTemp(Stmt));
				/** The outer continuation does not retain an arrival pin. Inner-chain reroutes
				 *  that end at the exit tunnel pass their comment boxes outward, so those headers
				 *  belong to the statement after the composite. */
				Cur = Arms[0].Edge;
				Cur.KnotBoxOpens.Insert(DeadBoxOpens, 0);
				continue;
			}

			case EShape::Loop:
			{
				Stmt.Kind = FBlueprintDslRegionStmt::EKind::Loop;
				const bool bBreakVariant = Record.Kind == EBlueprintDslNodeKind::ForLoopBreak
					|| Record.Kind == EBlueprintDslNodeKind::ForEachBreak;
				if (bBreakVariant)
				{
					// The loop's Break input is the CFG node (break) leaves enter.
					const int32 BreakPin = Record.Info.InputPins.IndexOfByPredicate([](const FBlueprintDslPinInfo& Pin)
					{
						return IsExecPin(Pin) && Pin.Name.Equals(TEXT("Break"), ESearchCase::CaseSensitive);
					});
					BreakStack.Add(IdFor(FCfgKey{ Key.Node, BreakPin }));
				}
				// The loop body has no outer boundary; reaching Completed is cross-region re-entry.
				Stmt.Arms.Add(StructureArm(FString(PinLoopBody), Arms[0].Edge, INDEX_NONE, INDEX_NONE));
				if (bBreakVariant)
				{
					BreakStack.Pop();
				}
				if (bRefused)
				{
					return false;
				}
				Out.Add(MoveTemp(Stmt));
				Cur = Arms[1].Edge;
				continue;
			}

			case EShape::Branch:
			{
				Stmt.Kind = FBlueprintDslRegionStmt::EKind::Branch;
				const FCfgEdge ThenEdge = Arms[0].Edge;
				const FCfgEdge ElseEdge = Arms[1].Edge;
				// Compute the raw-arm join before deciding whether the else branch can fold into elif.
				TArray<int32> RawTargets;
				if (ThenEdge.Target != INDEX_NONE)
				{
					RawTargets.Add(ThenEdge.Target);
				}
				if (ElseEdge.Target != INDEX_NONE)
				{
					RawTargets.Add(ElseEdge.Target);
				}
				const int32 TentativeJoin = RawTargets.Num() == 2 ? JoinFor(RawTargets) : INDEX_NONE;

				/** Fold an unclaimed Branch that only this else wire enters and that is not the
				 *  tentative join. The count comes from the graph, since a wire from another entry
				 *  is invisible to this entry's CFG. */
				TArray<int32> ElifIds;
				FCfgEdge TailElseEdge = ElseEdge;
				while (TailElseEdge.Target != INDEX_NONE && TailElseEdge.Target != TentativeJoin)
				{
					const FCfgNode& Candidate = Cfg[TailElseEdge.Target];
					if (Candidate.Key.Sub != INDEX_NONE || Candidate.bClaimed || ExecArrivals(Candidate.Key.Node) != 1
						|| Snapshot->NodeFor(Candidate.Key.Node).Kind != EBlueprintDslNodeKind::Branch)
					{
						break;
					}
					ElifIds.Add(TailElseEdge.Target);
					TailElseEdge = Candidate.Arms[1].Edge;
				}

				int32 Join = TentativeJoin;
				if (!ElifIds.IsEmpty())
				{
					// Folded-chain joins come from the outer then, each elif then, and terminal else.
					TArray<int32> Leaves;
					if (ThenEdge.Target != INDEX_NONE)
					{
						Leaves.Add(ThenEdge.Target);
					}
					for (const int32 ElifId : ElifIds)
					{
						if (Cfg[ElifId].Arms[0].Edge.Target != INDEX_NONE)
						{
							Leaves.Add(Cfg[ElifId].Arms[0].Edge.Target);
						}
					}
					if (TailElseEdge.Target != INDEX_NONE)
					{
						Leaves.Add(TailElseEdge.Target);
					}
					Join = JoinFor(Leaves);
				}
				const int32 ArmBoundary = Join != INDEX_NONE ? Join : BoundaryId;
				TArray<const UEdGraphNode*> DeadBoxOpens;
				// An unwired branch arm's raw output still pends on the write side.
				bool bAnyAlive = false;

				Stmt.Arms.Add(StructureArm(FString(PinThen), ThenEdge, ArmBoundary, Join, &DeadBoxOpens));
				if (bRefused)
				{
					return false;
				}
				bAnyAlive |= !Stmt.Arms.Last().bWired || Stmt.Arms.Last().bAlive;
				for (const int32 ElifId : ElifIds)
				{
					Cfg[ElifId].bClaimed = true;
					// A folded branch prints inside the (if ...); no own statement carries a label.
					ElifFolded.Add(Cfg[ElifId].Key.Node);
					const FCfgEdge ElifThen = Cfg[ElifId].Arms[0].Edge;
					FBlueprintDslElif Elif;
					Elif.Node = Cfg[ElifId].Key.Node;
					Elif.Then = StructureArm(FString(PinThen), ElifThen, ArmBoundary, Join, &DeadBoxOpens);
					bAnyAlive |= !Elif.Then.bWired || Elif.Then.bAlive;
					Stmt.Elifs.Add(MoveTemp(Elif));
					if (bRefused)
					{
						return false;
					}
				}
				Stmt.Arms.Add(StructureArm(FString(PinElse), TailElseEdge, ArmBoundary, Join, &DeadBoxOpens));
				if (bRefused)
				{
					return false;
				}
				bAnyAlive |= !Stmt.Arms.Last().bWired || Stmt.Arms.Last().bAlive;
				/** The empty-then flip: `(if (not c) else-body)` instead of
				 *  `(if c _ (else body))`. Elif chains never flip because folding takes precedence. */
				Stmt.bFlip = Stmt.Elifs.IsEmpty() && Stmt.Arms[0].Body.IsEmpty()
					&& !Stmt.Arms[1].Body.IsEmpty();
				Out.Add(MoveTemp(Stmt));
				if (Join == INDEX_NONE || Join == BoundaryId)
				{
					if (Join == BoundaryId && OutBoundaryBoxOpens)
					{
						OutBoundaryBoxOpens->Append(MoveTemp(DeadBoxOpens));
					}
					return bAnyAlive;
				}
				if (!bAnyAlive)
				{
					// Every arm consumed its flow; a trailing statement would be unreachable.
					return false;
				}
				Cur = FCfgEdge{ Join };
				Cur.KnotBoxOpens = MoveTemp(DeadBoxOpens);
				continue;
			}

			case EShape::ValidatedGet:
			case EShape::MultiCont:
			case EShape::Switch:
			{
				Stmt.Kind = Shape == EShape::Switch
					? FBlueprintDslRegionStmt::EKind::Switch
					: FBlueprintDslRegionStmt::EKind::MultiCont;
				TArray<int32> Targets;
				for (const FCfgArm& Arm : Arms)
				{
					if (Arm.Edge.Target != INDEX_NONE)
					{
						Targets.Add(Arm.Edge.Target);
					}
				}
				const int32 Join = JoinFor(Targets);
				const int32 ArmBoundary = Join != INDEX_NONE ? Join : BoundaryId;
				TArray<const UEdGraphNode*> DeadBoxOpens;
				/** Unwired continuations print bare and pend nothing on the write side, so
				 *  only wired arms count toward liveness here. */
				bool bAnyAlive = false;
				for (const FCfgArm& Arm : Arms)
				{
					Stmt.Arms.Add(StructureArm(Arm.PinName, Arm.Edge, ArmBoundary, Join, &DeadBoxOpens));
					if (bRefused)
					{
						return false;
					}
					bAnyAlive |= Stmt.Arms.Last().bAlive;
				}
				Out.Add(MoveTemp(Stmt));
				if (Join == INDEX_NONE || Join == BoundaryId)
				{
					if (Join == BoundaryId && OutBoundaryBoxOpens)
					{
						OutBoundaryBoxOpens->Append(MoveTemp(DeadBoxOpens));
					}
					return bAnyAlive;
				}
				if (!bAnyAlive)
				{
					// Every arm consumed its flow; a trailing statement would be unreachable.
					return false;
				}
				Cur = FCfgEdge{ Join };
				Cur.KnotBoxOpens = MoveTemp(DeadBoxOpens);
				continue;
			}

			}
		}
		// The chain ended dangling (or refused); a dangling last statement pends on the write side.
		return !bRefused;
	}

	bool FBlueprintDslRaiseStructure::Build(FBlueprintDslRaiseSnapshot& InSnapshot, const UEdGraphNode* InEntryNode,
		TSet<const UEdGraphNode*>& InOutClaimed, FFailSink InFailSink,
		TArray<FBlueprintDslRegionStmt>& OutBody, TArray<const UEdGraphNode*>& OutGotoTargets)
	{
		Snapshot = &InSnapshot;
		Claimed = &InOutClaimed;
		FailSink = MoveTemp(InFailSink);
		EntryNode = InEntryNode;
		GotoTargets = &OutGotoTargets;
		ElifFolded.Reset();
		bRefused = false;
		Cfg.Reset();
		KeyToId.Reset();
		CompositeInnerEdges.Reset();
		ExitTunnelOwners.Reset();
		BreakStack.Reset();
		OutBody.Reset();
		OutGotoTargets.Reset();

		ExitId = IdFor(FCfgKey{ nullptr, SubExit });

		const int32 EntryId = IdFor(FCfgKey{ EntryNode, INDEX_NONE });
		const FBlueprintDslNodeInfo& EntryInfo = Snapshot->NodeFor(EntryNode).Info;
		bool bHasThen = false;
		for (const FBlueprintDslPinInfo& Pin : EntryInfo.OutputPins)
		{
			bHasThen |= IsExecPin(Pin) && Pin.Name.Equals(PinThen, ESearchCase::CaseSensitive);
		}
		FCfgEdge EntryEdge;
		if (bHasThen)
		{
			/** The entry node is claimed up front and never expanded: a wire back into it is
			 *  a re-entry like any other (it has no arms, so the meet scans never expand it). */
			Cfg[EntryId].bClaimed = true;
			Cfg[EntryId].Color = 2;
			EntryEdge = ResolveEdge(WireOf(EntryInfo, PinThen));
		}
		else
		{
			/** An entry without a then pin (input events) owns one section per exec pin. The
			 *  chain structures the entry node itself as its first statement, so sections that
			 *  converge join exactly like a switch's cases; the printer folds the statement's
			 *  arms into the entry body. Events take no exec input, so nothing re-enters it. */
			EntryEdge = FCfgEdge{ EntryId };
		}
		if (bRefused)
		{
			return false;
		}
		Discover(EntryEdge);
		if (bRefused)
		{
			return false;
		}
		StructureChain(EntryEdge, INDEX_NONE, OutBody);
		return !bRefused;
	}
}
