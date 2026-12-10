// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestUtils.h"

#include <numeric>

namespace Test
{
	constexpr int32 DefaultRandomSeed = 283281277;
}

void Test::ResetRandomSeed()
{
	FMath::SRandInit(DefaultRandomSeed);
}

TArray<int32> Test::MakeIndexArray(int32 Size)
{
	TArray<int32> Indices;
	Indices.SetNum(Size);
	std::iota(Indices.begin(), Indices.end(), 0);
	return Indices;
}
