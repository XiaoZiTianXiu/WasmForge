// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"
#include "WFQueryTermTypes.generated.h"

/**
 * The single discriminant for the term hierarchy. Drives the agent-facing usage label, the safe downcast to
 * a specialization, whether evaluating the term reads the meta table (Meta, Aggregate) and whether it needs
 * whole-tree graph precomputation (Relationship, Selector). Reflected so GetQuerySyntax can hand it out as a
 * typed value rather than a hand-mapped string.
 */
UENUM(BlueprintType)
enum class EWidgetFinderQueryTermCategory : uint8
{
	Value,        // scalar record field (type/name/visible/nth/position/...)
	Meta,         // stored trait/meta value (text/checked/brushname/...)
	Aggregate,    // ORs one value across several member terms (any)
	Combinator,   // boolean over sub-queries (and/or/not)
	Relationship, // a related widget matches a sub-query (has/under/next/...)
	Selector,     // a selector path matches (sel)
};

/** What a parameter accepts. Literals are parsed by a validator, Query and Path into sub-nodes. */
UENUM(BlueprintType)
enum class EWidgetFinderQueryParamType : uint8
{
	String,
	Bool,
	Int,
	Query, // a nested sub-query (and(Q,...), has(Q), ...)
	Path,  // a selector path (sel(//...))
};

/**
 * Tests an observer's live match count against its threshold. Deliberately general rather than
 * count-specific, so future comparison-capable query terms can reuse it.
 */
UENUM(BlueprintType)
enum class EWidgetFinderQueryComparisonOperator : uint8
{
	GreaterThan,
	GreaterOrEqual,
	LessThan,
	LessOrEqual,
	Equal,
	NotEqual,
};
