// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

class ILineHighlighter;

struct FTextLineHighlight
{
	FTextLineHighlight( int32 InLineIndex, const FTextRange& InRange, int32 InZOrder, const TSharedRef< ILineHighlighter >& InHighlighter )
		: LineIndex( InLineIndex )
		, Range( InRange )
		, ZOrder( InZOrder )
		, Highlighter( InHighlighter )
	{

	}

	bool operator==(const FTextLineHighlight& Other) const
	{
		return LineIndex == Other.LineIndex
			&& Range == Other.Range
			&& ZOrder == Other.ZOrder
			&& Highlighter == Other.Highlighter;
	}

	bool operator!=(const FTextLineHighlight& Other) const
	{
		return LineIndex != Other.LineIndex
			|| Range != Other.Range
			|| ZOrder != Other.ZOrder
			|| Highlighter != Other.Highlighter;
	}

	int32 LineIndex;
	FTextRange Range;
	int32 ZOrder;
	TSharedRef< ILineHighlighter > Highlighter;
};
