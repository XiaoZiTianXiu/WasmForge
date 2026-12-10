// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Query/WFGraph.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Query/WFQuery.h"

namespace UE::WidgetFinder::Private
{
	void FGraph::Build(TArray<FRecordPtr> InRecords)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FGraph::Build);

		// Through Reset, so a new member cannot be cleared here and forgotten there.
		Reset();
		Records = MoveTemp(InRecords);

		RecordById.Reserve(Records.Num());
		RecordsByDepth.Reserve(Records.Num());
		for (const FRecordPtr& Record : Records)
		{
			if (Record.IsValid())
			{
				RecordById.Add(Record->StableId, Record.Get());
				RecordsByDepth.Add(Record.Get());
			}
		}

		// Grouped as records rather than ids, so the sort below reads SiblingIndex straight off the element
		// instead of looking each one up by id on every comparison.
		TMap<FWidgetId, TArray<const FRecord*>> ChildRecordsByParent;
		for (const FRecordPtr& Record : Records)
		{
			if (Record.IsValid() && Record->ParentId.IsValid())
			{
				ChildRecordsByParent.FindOrAdd(Record->ParentId).Add(Record.Get());
			}
		}

		// So sibling and first-child navigation follow true tree order, not the store's query order.
		// Stepping is over *present* siblings, one missing from the store simply being skipped, which keeps
		// "the next one shown" intuitive.
		ChildIdsByParent.Reserve(ChildRecordsByParent.Num());
		for (TPair<FWidgetId, TArray<const FRecord*>>& Pair : ChildRecordsByParent)
		{
			// Id breaks a tie, so the order is total: a widget its parent's reflector children omit gets
			// SiblingIndex INDEX_NONE, and several such children would otherwise permute between builds under
			// an unstable sort, making next/prev and the nav arrows nondeterministic.
			Pair.Value.Sort([](const FRecord& A, const FRecord& B)
			{
				if (A.SiblingIndex != B.SiblingIndex)
				{
					return A.SiblingIndex < B.SiblingIndex;
				}
				return A.StableId.Value < B.StableId.Value;
			});

			TArray<FWidgetId>& Ids = ChildIdsByParent.Add(Pair.Key);
			Ids.Reserve(Pair.Value.Num());
			for (int32 Index = 0; Index < Pair.Value.Num(); ++Index)
			{
				Ids.Add(Pair.Value[Index]->StableId);
				SiblingPosById.Add(Pair.Value[Index]->StableId, Index);
			}
		}

		// Shallow-first, so ancestor membership propagates in a single pass.
		RecordsByDepth.Sort([](const FRecord& A, const FRecord& B)
		{
			return A.Depth < B.Depth;
		});
	}

	void FGraph::Reset()
	{
		Records.Reset();
		RecordById.Reset();
		ChildIdsByParent.Reset();
		SiblingPosById.Reset();
		RecordsByDepth.Reset();
		SubqueryMembership.Reset();
	}

	FWidgetId FGraph::StepUp(FWidgetId Id, int32 N) const
	{
		FWidgetId CurrentId = Id;
		for (int32 Level = 0; Level < N; ++Level)
		{
			const FRecord* const* Current = RecordById.Find(CurrentId);
			if (!Current || !*Current || !(*Current)->ParentId.IsValid())
			{
				return FWidgetId();
			}
			CurrentId = (*Current)->ParentId;
		}
		return CurrentId;
	}

	TSet<FWidgetId> FGraph::PropagateMembership(ERelationKind Kind, const TSet<FWidgetId>& Self, int32 N) const
	{
		TSet<FWidgetId> Rel;

		switch (Kind)
		{
		case ERelationKind::Descendant:
			if (N == RelationWholeAxis)
			{
				// Mark every strict ancestor of each Self node, stopping at the first already marked, whose own
				// ancestors are then marked too.
				for (const FWidgetId MatchId : Self)
				{
					const FRecord* const* Start = RecordById.Find(MatchId);
					if (!Start || !*Start)
					{
						continue;
					}
					FWidgetId CurrentId = (*Start)->ParentId;
					while (CurrentId.IsValid())
					{
						bool bAlready = false;
						Rel.Add(CurrentId, &bAlready);
						if (bAlready)
						{
							break;
						}
						const FRecord* const* Current = RecordById.Find(CurrentId);
						if (!Current || !*Current)
						{
							break;
						}
						CurrentId = (*Current)->ParentId;
					}
				}
			}
			else
			{
				// Exactly N up: mark where the walk lands, nothing when the chain runs out first.
				for (const FWidgetId MatchId : Self)
				{
					const FWidgetId AncestorId = StepUp(MatchId, N);
					if (AncestorId.IsValid())
					{
						Rel.Add(AncestorId);
					}
				}
			}
			break;

		case ERelationKind::Ancestor:
			if (N == RelationWholeAxis)
			{
				// A node qualifies when its parent matches or already qualifies. Shallow-first order guarantees
				// the parent was decided first.
				for (const FRecord* Record : RecordsByDepth)
				{
					const FWidgetId ParentId = Record->ParentId;
					if (ParentId.IsValid() && (Self.Contains(ParentId) || Rel.Contains(ParentId)))
					{
						Rel.Add(Record->StableId);
					}
				}
			}
			else
			{
				// Exactly N down: expand the matches a level at a time and keep only the final frontier.
				// Expanding downward rather than walking every record up, the match set being the small one.
				TArray<FWidgetId> Frontier = Self.Array();
				TArray<FWidgetId> NextFrontier;
				for (int32 Level = 0; Level < N && !Frontier.IsEmpty(); ++Level)
				{
					NextFrontier.Reset();
					for (const FWidgetId Id : Frontier)
					{
						if (const TArray<FWidgetId>* ChildIds = ChildIdsByParent.Find(Id))
						{
							NextFrontier.Append(*ChildIds);
						}
					}
					Frontier = MoveTemp(NextFrontier);
				}
				Rel.Append(Frontier);
			}
			break;

		case ERelationKind::Innermost:
		{
			// Tightest matches: Self minus the nodes that are an ancestor of another match. Any depth, whatever
			// count the node carries, so the whole axis is passed rather than N.
			const TSet<FWidgetId> HasMatchingDescendant = PropagateMembership(ERelationKind::Descendant, Self, RelationWholeAxis);
			for (const FWidgetId MatchId : Self)
			{
				if (!HasMatchingDescendant.Contains(MatchId))
				{
					Rel.Add(MatchId);
				}
			}
			break;
		}

		case ERelationKind::Outermost:
		{
			// Broadest matches: Self minus the nodes that have a matching ancestor.
			const TSet<FWidgetId> HasMatchingAncestor = PropagateMembership(ERelationKind::Ancestor, Self, RelationWholeAxis);
			for (const FWidgetId MatchId : Self)
			{
				if (!HasMatchingAncestor.Contains(MatchId))
				{
					Rel.Add(MatchId);
				}
			}
			break;
		}

		case ERelationKind::Next:
		case ERelationKind::Prev:
		{
			const bool bForward = Kind == ERelationKind::Next;
			if (N == RelationWholeAxis)
			{
				// Whatever a parent's matches are, their union is one contiguous run, so only the extreme one
				// counts: everything after the earliest for next, before the latest for prev. Walking per match
				// would re-add the same siblings once each, quadratic where many of them match.
				TMap<FWidgetId, int32> ExtremeByParent;
				for (const FWidgetId MatchId : Self)
				{
					const FRecord* const* Match = RecordById.Find(MatchId);
					const int32* Pos = SiblingPosById.Find(MatchId);
					if (!Match || !*Match || !Pos || !(*Match)->ParentId.IsValid())
					{
						continue;
					}
					if (int32* Extreme = ExtremeByParent.Find((*Match)->ParentId))
					{
						if (bForward ? (*Pos < *Extreme) : (*Pos > *Extreme))
						{
							*Extreme = *Pos;
						}
					}
					else
					{
						ExtremeByParent.Add((*Match)->ParentId, *Pos);
					}
				}
				for (const TPair<FWidgetId, int32>& Pair : ExtremeByParent)
				{
					const TArray<FWidgetId>* Siblings = ChildIdsByParent.Find(Pair.Key);
					if (!Siblings)
					{
						continue;
					}
					const int32 First = bForward ? Pair.Value + 1 : 0;
					const int32 Last = bForward ? Siblings->Num() - 1 : Pair.Value - 1;
					for (int32 Index = First; Index <= Last; ++Index)
					{
						Rel.Add((*Siblings)[Index]);
					}
				}
			}
			else
			{
				// Exactly N away is one sibling per match, so grouping would buy nothing.
				for (const FWidgetId MatchId : Self)
				{
					const FRecord* const* Match = RecordById.Find(MatchId);
					const int32* Pos = SiblingPosById.Find(MatchId);
					if (!Match || !*Match || !Pos)
					{
						continue;
					}
					const TArray<FWidgetId>* Siblings = ChildIdsByParent.Find((*Match)->ParentId);
					if (!Siblings)
					{
						continue;
					}
					const int32 Target = bForward ? (*Pos + N) : (*Pos - N);
					if (Siblings->IsValidIndex(Target))
					{
						Rel.Add((*Siblings)[Target]);
					}
				}
			}
			break;
		}

		case ERelationKind::Sibling:
			// Group the matches by parent, then mark each child with a matching sibling besides itself.
			{
				TMap<FWidgetId, TArray<FWidgetId>> MatchesByParent;
				for (const FWidgetId MatchId : Self)
				{
					const FRecord* const* Match = RecordById.Find(MatchId);
					if (Match && *Match && (*Match)->ParentId.IsValid())
					{
						MatchesByParent.FindOrAdd((*Match)->ParentId).Add(MatchId);
					}
				}
				for (const TPair<FWidgetId, TArray<FWidgetId>>& Pair : MatchesByParent)
				{
					const TArray<FWidgetId>* Siblings = ChildIdsByParent.Find(Pair.Key);
					if (!Siblings)
					{
						continue;
					}
					for (const FWidgetId ChildId : *Siblings)
					{
						const bool bHasOtherMatch = Pair.Value.Num() >= 2
							|| (Pair.Value.Num() == 1 && Pair.Value[0] != ChildId);
						if (bHasOtherMatch)
						{
							Rel.Add(ChildId);
						}
					}
				}
			}
			break;
		}

		return Rel;
	}

	TSet<FWidgetId> FGraph::ComputePathMembership(const FQueryNode& PathNode) const
	{
		const int32 NumSegments = PathNode.Children.Num();
		if (NumSegments == 0)
		{
			return TSet<FWidgetId>();
		}

		// Every record satisfying the first segment, restricted to roots for an absolute path.
		const bool bAbsolute = PathNode.PathSteps.IsValidIndex(0)
			&& PathNode.PathSteps[0] == EPathCombinator::Root;

		TSet<FWidgetId> Current;
		for (const FRecordPtr& Record : Records)
		{
			if (!Record.IsValid())
			{
				continue;
			}
			if (bAbsolute && Record->ParentId.IsValid())
			{
				continue;
			}
			if (PathNode.Children[0].IsValid() && UE::WidgetFinder::Private::Query::Evaluate(*PathNode.Children[0], *Record, *this))
			{
				Current.Add(Record->StableId);
			}
		}

		// Each later segment keeps only the matches whose parent, or some ancestor, is in the running set.
		for (int32 SegmentIndex = 1; SegmentIndex < NumSegments && !Current.IsEmpty(); ++SegmentIndex)
		{
			const FQueryNode* Segment = PathNode.Children[SegmentIndex].Get();
			const EPathCombinator Step = PathNode.PathSteps.IsValidIndex(SegmentIndex)
				? PathNode.PathSteps[SegmentIndex]
				: EPathCombinator::Child;

			TSet<FWidgetId> Next;
			if (!Segment)
			{
				// A segment that failed to parse matches nothing, so the whole path does.
				Current.Reset();
				break;
			}

			if (Step == EPathCombinator::Child)
			{
				// Only the running set's own children can qualify, so walk those rather than every record.
				for (const FWidgetId ParentId : Current)
				{
					const TArray<FWidgetId>* ChildIds = ChildIdsByParent.Find(ParentId);
					if (!ChildIds)
					{
						continue;
					}
					for (const FWidgetId ChildId : *ChildIds)
					{
						const FRecord* const* Child = RecordById.Find(ChildId);
						if (Child && *Child && Query::Evaluate(*Segment, **Child, *this))
						{
							Next.Add(ChildId);
						}
					}
				}
			}
			else
			{
				// Descendant: everything below the running set, a level at a time. Expanding downward reaches
				// each descendant once and never leaves the subtree, where testing every record and walking up
				// re-walks the ancestor chains they share. Reached guards a malformed parent chain.
				// Deliberately not seeded from Current: a node in the running set that is also a child of
				// another node in it is still a strict descendant, so it must be considered like any other.
				TArray<FWidgetId> Frontier = Current.Array();
				TArray<FWidgetId> NextFrontier;
				TSet<FWidgetId> Reached;
				while (!Frontier.IsEmpty())
				{
					NextFrontier.Reset();
					for (const FWidgetId Id : Frontier)
					{
						const TArray<FWidgetId>* ChildIds = ChildIdsByParent.Find(Id);
						if (!ChildIds)
						{
							continue;
						}
						for (const FWidgetId ChildId : *ChildIds)
						{
							bool bAlready = false;
							Reached.Add(ChildId, &bAlready);
							if (bAlready)
							{
								continue;
							}
							const FRecord* const* Child = RecordById.Find(ChildId);
							if (Child && *Child && Query::Evaluate(*Segment, **Child, *this))
							{
								Next.Add(ChildId);
							}
							NextFrontier.Add(ChildId);
						}
					}
					Swap(Frontier, NextFrontier);
				}
			}

			Current = MoveTemp(Next);
		}

		return Current;
	}

	void FGraph::PrecomputeMembership(const TArray<const FQueryNode*>& RelationshipNodes)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FGraph::PrecomputeMembership);

		SubqueryMembership.Reset();
		SubqueryMembership.SetNum(RelationshipNodes.Num());

		for (const FQueryNode* Node : RelationshipNodes)
		{
			if (!Node)
			{
				continue;
			}

			// Path nodes resolve by a segment join rather than one inner sub-query, and are the structural
			// nodes carrying path steps; relationship nodes have none.
			if (!Node->PathSteps.IsEmpty())
			{
				SubqueryMembership[Node->MembershipIndex] = ComputePathMembership(*Node);
				continue;
			}

			if (!Node->Children.IsValidIndex(0) || !Node->Children[0].IsValid())
			{
				continue;
			}
			const FQueryNode& Inner = *Node->Children[0];

			// Self is the nodes whose own record satisfies the inner sub-query. That sub-query may reference
			// nested relationship nodes, which post-order gave lower indices and are already resolved.
			TSet<FWidgetId> Self;
			Self.Reserve(Records.Num());
			for (const FRecordPtr& Record : Records)
			{
				if (Record.IsValid() && UE::WidgetFinder::Private::Query::Evaluate(Inner, *Record, *this))
				{
					Self.Add(Record->StableId);
				}
			}

			SubqueryMembership[Node->MembershipIndex] = PropagateMembership(Node->Relation, Self, Node->N);
		}
	}

	bool FGraph::IsInSubqueryMembership(int32 Index, FWidgetId StableId) const
	{
		return SubqueryMembership.IsValidIndex(Index) && SubqueryMembership[Index].Contains(StableId);
	}

	FWidgetId FGraph::GetParentId(FWidgetId Id) const
	{
		const FRecord* const* Record = RecordById.Find(Id);
		return (Record && *Record) ? (*Record)->ParentId : FWidgetId();
	}

	FWidgetId FGraph::GetFirstChildId(FWidgetId Id) const
	{
		const TArray<FWidgetId>* Children = ChildIdsByParent.Find(Id);
		return (Children && !Children->IsEmpty()) ? (*Children)[0] : FWidgetId();
	}

	FWidgetId FGraph::GetPrevSiblingId(FWidgetId Id) const
	{
		const int32* Pos = SiblingPosById.Find(Id);
		const FWidgetId ParentId = GetParentId(Id);
		const TArray<FWidgetId>* Siblings = ParentId.IsValid() ? ChildIdsByParent.Find(ParentId) : nullptr;
		if (Pos && Siblings && Siblings->IsValidIndex(*Pos - 1))
		{
			return (*Siblings)[*Pos - 1];
		}
		return FWidgetId();
	}

	FWidgetId FGraph::GetNextSiblingId(FWidgetId Id) const
	{
		const int32* Pos = SiblingPosById.Find(Id);
		const FWidgetId ParentId = GetParentId(Id);
		const TArray<FWidgetId>* Siblings = ParentId.IsValid() ? ChildIdsByParent.Find(ParentId) : nullptr;
		if (Pos && Siblings && Siblings->IsValidIndex(*Pos + 1))
		{
			return (*Siblings)[*Pos + 1];
		}
		return FWidgetId();
	}
}
