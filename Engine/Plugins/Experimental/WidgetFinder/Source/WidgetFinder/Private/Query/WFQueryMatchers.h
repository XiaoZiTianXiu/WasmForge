// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringView.h"
#include "CoreTypes.h"

namespace UE::WidgetFinder
{
	struct FRecord;
}

namespace UE::WidgetFinder::Private
{
	struct FQueryNode;
	struct FQueryValue;
	class FGraph;
}

/**
 * The per-candidate half of a term, whose parse-time half is a validator: a matcher tests one record against
 * an already-parsed node. One signature covers every term. Field matchers read the node's typed Params,
 * combinators recurse its Children, relationship and selector terms consult the graph's precomputed
 * membership, and an aggregate ORs its member terms.
 *
 * A scalar-field term supplies its matcher inline at registration, bound to its record field, so nothing
 * compares names at match time. Function pointers keep the hot path allocation-free.
 */
namespace UE::WidgetFinder::Private::Matcher
{
	using FMatcherFn = bool(*)(const FRecord&, const FQueryNode&, const FGraph&);

	// Shared helpers the per-term inline handlers, registered in RegisterBuiltins, build on.
	/** Anchored glob match against a field. A view, so a joined multi-value field matches per element. */
	bool MatchStringField(const FQueryValue& Value, FStringView Field);
	/** True when the node's sole bool value permits this record flag; Any always passes. */
	bool BoolMatches(const FQueryNode& Node, bool bRecordFlag);
	// Term-generic matchers, shared across many terms because they read the node and term, not a fixed field.
	// Looks the term's own name up in Record.Meta and matches per the first param's kind.
	bool Meta(const FRecord&, const FQueryNode&, const FGraph&);
	// As Meta, for a key an SLayeredImage stores once per layer: the optional second param picks one.
	bool IndexedMeta(const FRecord&, const FQueryNode&, const FGraph&);
	// ORs the node's value across every member term's field.
	bool Aggregate(const FRecord&, const FQueryNode&, const FGraph&);

	// Boolean combinators over the node's child sub-queries.
	bool And(const FRecord&, const FQueryNode&, const FGraph&);
	bool Or(const FRecord&, const FQueryNode&, const FGraph&);
	bool Not(const FRecord&, const FQueryNode&, const FGraph&);

	// Relationship and selector: the graph precomputed which records satisfy this node's sub-query.
	bool Structural(const FRecord&, const FQueryNode&, const FGraph&);

	// Sentinels for the empty box and for a parse error.
	bool All(const FRecord&, const FQueryNode&, const FGraph&);
	bool None(const FRecord&, const FQueryNode&, const FGraph&);
}
