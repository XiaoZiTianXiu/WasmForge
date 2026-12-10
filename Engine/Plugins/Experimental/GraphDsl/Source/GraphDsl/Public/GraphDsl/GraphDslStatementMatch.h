// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "GraphDsl/DslForm.h"
#include "HAL/Platform.h"
#include "Misc/CoreMiscDefines.h"

namespace UE::GraphDsl
{
	// How one statement of a desired body relates to the session baseline's body.
	enum class EStatementMatchKind : uint8
	{
		// Same content: the statement keeps its graph objects untouched.
		Unchanged,
		// Same identity, different content: the statement keeps its objects and only the difference applies.
		Changed,
		// Only in the desired body: its objects are created.
		Added,
		// Only in the baseline body: its objects are removed.
		Removed,
	};

	// One aligned statement. Added has no BaselineIndex; Removed has no DesiredIndex.
	struct FStatementMatch
	{
		EStatementMatchKind Kind = EStatementMatchKind::Unchanged;
		int32 BaselineIndex = INDEX_NONE;
		int32 DesiredIndex = INDEX_NONE;
	};

	/**
	 * Aligns a desired statement list with its baseline, like a text diff over statements. Statements
	 * compare by content, ignoring whitespace, comments, InternalNodeId and :!pos. Unchanged
	 * statements form a longest common subsequence; between those anchors, a baseline and a desired
	 * statement with the same identity (the head, plus the name of a bind) pair as Changed when each
	 * is the other's unique closest candidate. Everything else is Added or Removed.
	 *
	 * The result visits every baseline index and every desired index exactly once, each in
	 * increasing order, with Removed statements placed where they stood in the baseline.
	 *
	 * Returns an empty array when the alignment is undecidable: two candidates are equally close, or
	 * the lists are too large to align. Callers then rebuild the enclosing entry. Empty inputs also
	 * yield an empty array, so test for undecidability as Result.IsEmpty() with a non-empty input.
	 * Domain-free: the identity rule uses only core grammar.
	 */
	GRAPHDSL_API TArray<FStatementMatch> AlignStatements(TConstArrayView<FDslForm> Baseline, TConstArrayView<FDslForm> Desired);
}
