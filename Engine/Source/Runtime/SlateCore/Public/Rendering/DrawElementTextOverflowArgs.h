// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Fonts/ShapedTextFwd.h"
#include "Styling/SlateTypes.h"

enum class ETextOverflowDirection : uint8
{
	// No overflow
	NoOverflow,
	// Left justification overflow
	LeftToRight,
	// Right justification overflow
	RightToLeft
};

struct FTextOverflowArgs
{
	FTextOverflowArgs(FShapedGlyphSequencePtr& InOverflowText, ETextOverflowDirection InOverflowDirection, ETextOverflowPolicy InOverflowPolicy)
		: OverflowTextPtr(InOverflowText)
		, OverflowDirection(InOverflowDirection)
		, OverflowPolicy(InOverflowPolicy)
		, bIsLastVisibleBlock(false)
		, bIsNextBlockClipped(false)
	{}

	FTextOverflowArgs(FShapedGlyphSequencePtr& InOverflowText, ETextOverflowDirection InOverflowDirection)
		: OverflowTextPtr(InOverflowText)
		, OverflowDirection(InOverflowDirection)
		, OverflowPolicy(ETextOverflowPolicy::Clip)
		, bIsLastVisibleBlock(false)
		, bIsNextBlockClipped(false)
	{}

	FTextOverflowArgs()
		: OverflowDirection(ETextOverflowDirection::NoOverflow)
		, OverflowPolicy(ETextOverflowPolicy::Clip)
		, bIsLastVisibleBlock(false)
		, bIsNextBlockClipped(false)
	{}

	/** Sequence that represents the ellipsis glyph */
	FShapedGlyphSequencePtr OverflowTextPtr;
	ETextOverflowDirection OverflowDirection;
	ETextOverflowPolicy OverflowPolicy;
	bool bIsLastVisibleBlock;
	bool bIsNextBlockClipped;
};
