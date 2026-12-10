// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Misc/CoreMiscDefines.h"
#include "Query/WFQueryMatchers.h"
#include "Query/WFQueryRelations.h"
#include "Query/WFQueryValue.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

struct FWidgetFinderQuerySyntaxResponse;

namespace UE::WidgetFinder
{
	struct FRecord;
}

namespace UE::WidgetFinder::Private
{
	struct FQueryTermBase;
	struct FQueryTermCatalog;
	class FGraph;

	/**
	 * How a path segment relates to the one before it, parallel to a path node's segment Children. The first
	 * entry is the leading combinator, Root or Float; the rest are Child or Descendant.
	 */
	enum class EPathCombinator : uint8
	{
		Root,
		Float,
		Child,
		Descendant,
	};

	/**
	 * One node of a parsed query. Flat rather than a class hierarchy: evaluation is a single indirect call
	 * through Match, the tree is tiny, and it is rebuilt per keystroke. Every node resolves to a registered
	 * term whose matcher is cached in Match; the empty box and a parse error use the Matcher::All and
	 * Matcher::None sentinels instead, with Term left null.
	 */
	struct FQueryNode
	{
		/** The term this node parsed to: Name and Category, plus Members and Relation by downcast. */
		const FQueryTermBase* Term = nullptr;

		/** The bound matcher run per candidate. Never null after a successful parse. */
		Matcher::FMatcherFn Match = nullptr;

		/** Parsed literal arguments, in declared order. */
		TArray<FQueryValue> Params;

		/** Sub-query operands (combinator children, a relationship's inner query) or path segments. */
		TArray<TSharedPtr<FQueryNode>> Children;

		/** Relationship nodes: which tree relation to walk, cached so the graph needs no registry. */
		ERelationKind Relation = ERelationKind::Descendant;

		/** Relationship nodes: how far along the axis, or RelationWholeAxis for all of it. */
		int32 N = RelationWholeAxis;

		/** Relationship and selector nodes: index into the graph's precomputed membership sets. */
		int32 MembershipIndex = INDEX_NONE;

		/** Path nodes: the combinator preceding each segment in Children, so the same length. */
		TArray<EPathCombinator> PathSteps;
	};

	using FQueryNodePtr = TSharedPtr<FQueryNode>;
}

namespace UE::WidgetFinder::Private::Query
{
	/**
	 * A parsed tree, never null, or the error saying why the query was rejected (an unknown term, a failed
	 * validator, unbalanced brackets), so a caller can show it. Empty input parses to MatchAll, so a blank box
	 * shows everything. Nesting deeper than the WidgetFinder.Query.MaxNestingDepth cvar is rejected: the
	 * parser and every tree walk after it recurse per level, so that cap is what bounds their stack use.
	 */
	TValueOrError<FQueryNodePtr, FText> Parse(const FString& Text);

	/** The sentinel matching every record: the empty query. */
	FQueryNodePtr MatchAll();

	/** The sentinel matching no record, for a caller that shows nothing on a parse error rather than everything. */
	FQueryNodePtr MatchNone();

	/** True for the empty-query sentinel that matches everything, so there is no active text filter. */
	bool IsMatchAll(const FQueryNodePtr& Root);

	/** True if the tree holds any relationship or selector node, so the whole-tree graph is needed. */
	bool UsesRelationships(const FQueryNodePtr& Root);

	/**
	 * True when any Meta or Aggregate node is reachable, a relationship's or selector's inner query included,
	 * since they evaluate against the same records. False for a query over scalar fields, so the caller can skip the meta load entirely.
	 */
	bool QueryNeedsMeta(const FQueryNodePtr& Root);

	/**
	 * Assign each relationship and selector node a MembershipIndex, inner-first so a nested node's set is
	 * ready before the node consulting it, and return them in that order for the graph to precompute.
	 */
	void CollectRelationshipNodes(const FQueryNodePtr& Root, TArray<const FQueryNode*>& OutInOrder);

	/** Evaluate the query for one record: a single indirect call through the node's bound matcher. */
	bool Evaluate(const FQueryNode& Node, const FRecord& Record, const FGraph& Graph);

	/** The registered-term catalog, grouped by category, for developer and agent discovery. */
	const FQueryTermCatalog& GetRegisteredTerms();

	/**
	 * The catalog flattened for discovery, in category enum order.
	 * Reads only the static registry, so it works whether or not the service runs.
	 */
	void BuildQuerySyntax(FWidgetFinderQuerySyntaxResponse& OutSyntax);
}
