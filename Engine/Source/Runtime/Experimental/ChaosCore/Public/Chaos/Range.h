// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"

namespace Chaos
{
struct FRange
{
	FRange(int32 InStart, int32 InCount) : Start(InStart), Count(InCount) {}
	int32 Start;
	int32 Count;
};

inline bool operator==(const FRange& First, const FRange& Second)
{
	return First.Start == Second.Start && First.Count == Second.Count;
}
}
