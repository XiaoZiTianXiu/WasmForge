// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

class IRunRenderer;

struct FTextRunRenderer
{
	FTextRunRenderer( int32 InLineIndex, const FTextRange& InRange, const TSharedRef< IRunRenderer >& InRenderer )
		: LineIndex( InLineIndex )
		, Range( InRange )
		, Renderer( InRenderer )
	{

	}

	bool operator==(const FTextRunRenderer& Other) const
	{
		return LineIndex == Other.LineIndex
			&& Range == Other.Range
			&& Renderer == Other.Renderer;
	}

	bool operator!=(const FTextRunRenderer& Other) const
	{
		return LineIndex != Other.LineIndex
			|| Range != Other.Range
			|| Renderer != Other.Renderer;
	}

	int32 LineIndex;
	FTextRange Range;
	TSharedRef< IRunRenderer > Renderer;
};
