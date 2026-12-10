// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateRange.h"

FSceneStateRange FSceneStateRange::MakeBeginEndRange(uint16 InBegin, uint16 InEnd)
{
	if (InBegin == InvalidIndex || InEnd == InvalidIndex || InBegin >= InEnd)
	{
		return FSceneStateRange();
	}

	FSceneStateRange Range;
	Range.Index = InBegin;
	Range.Count = InEnd - InBegin;
	return Range;
}
