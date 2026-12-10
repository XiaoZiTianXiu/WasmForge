// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "CoreTypes.h"
#include "Query/WFQueryRelations.h"
#include "WFCoreRecord.h"
#include "WFCoreTypes.h"

namespace UE::WidgetFinder::Private
{
	struct FQueryNode;

	/**
	 * A parent/child view over a snapshot of store records, answering the relationship terms the per-record
	 * evaluator cannot resolve alone. Game thread only.
	 *
	 * Built from the whole store, not the candidate set, so a related widget that is itself filtered out
	 * still counts toward a match, as a CSS combinator behaves.
	 *
	 * Re-walking each candidate's subtree per term would be O(N^2) on a top-heavy tree, so instead one pass
	 * per relationship node precomputes the widgets satisfying it and each candidate lookup is O(1).
	 */
	class FGraph
	{
	public:
		/** Rebuild the adjacency maps from a full snapshot of records, taking ownership of it. */
		void Build(TArray<FRecordPtr> InRecords);

		/** Drop the snapshot and all caches. */
		void Reset();

		/**
		 * Nodes must arrive in post-order (see Query::CollectRelationshipNodes) so a node can consult the
		 * membership sets of any relationship nested in its sub-query. Call after Build.
		 */
		void PrecomputeMembership(const TArray<const FQueryNode*>& RelationshipNodes);

		/** Membership test against a precomputed relationship set, by its MembershipIndex. */
		bool IsInSubqueryMembership(int32 Index, FWidgetId StableId) const;

		// Backs the panel's nav buttons. Each returns an invalid id when there is no such neighbour; siblings and
		// first-child follow the persisted sibling order.
		FWidgetId GetParentId(FWidgetId Id) const;
		FWidgetId GetFirstChildId(FWidgetId Id) const;
		FWidgetId GetPrevSiblingId(FWidgetId Id) const;
		FWidgetId GetNextSiblingId(FWidgetId Id) const;

	private:
		/** Lift a per-node "self" match set to the set of nodes with a matching relation. */
		TSet<FWidgetId> PropagateMembership(ERelationKind Kind, const TSet<FWidgetId>& Self, int32 N) const;

		/** The ancestor exactly N levels above Id, or empty when the chain runs out first. */
		FWidgetId StepUp(FWidgetId Id, int32 N) const;

		/**
		 * Resolve a selector-path node to the widgets matching its final segment: a left-to-right join
		 * threading the running match set through each child or descendant combinator. An absolute path
		 * constrains the first segment to roots.
		 */
		TSet<FWidgetId> ComputePathMembership(const FQueryNode& PathNode) const;

		/** Owned snapshot the maps below point into. */
		TArray<FRecordPtr> Records;

		/** Stable id to record. */
		TMap<FWidgetId, const FRecord*> RecordById;

		/** Parent stable id to its child ids, sorted by each child's SiblingIndex. */
		TMap<FWidgetId, TArray<FWidgetId>> ChildIdsByParent;

		/** Each id's position in its parent's sorted child list, for next and prev. */
		TMap<FWidgetId, int32> SiblingPosById;

		/** Records sorted by ascending depth, for top-down ancestor propagation. */
		TArray<const FRecord*> RecordsByDepth;

		/** Per-relationship-node membership set, indexed by MembershipIndex. */
		TArray<TSet<FWidgetId>> SubqueryMembership;
	};
}
