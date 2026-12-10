// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::WidgetFinder::Private
{
	/** Which tree relationship a query term walks. Shared by the AST, the term registry and the graph. */
	enum class ERelationKind : uint8
	{
		Descendant, // has/contains/descendant: a descendant matches, or the one exactly N levels below
		Ancestor,   // under/ancestor:          nested inside a match, or exactly N levels below one
		Innermost,  // innermost:               matches the sub-query but no descendant does
		Outermost,  // outermost:               matches the sub-query but no ancestor does
		Next,       // next/following:          every sibling after a match, or the one exactly N after
		Prev,       // prev/preceding:          every sibling before a match, or the one exactly N before
		Sibling,    // sibling:                 any other child of the same parent as a match
	};

	/**
	 * A relationship node's count when the term named none: the whole axis rather than one position along it.
	 * Zero is free for this because every count parameter carries QueryRule::GreaterThanZero.
	 */
	inline constexpr int32 RelationWholeAxis = 0;
}
