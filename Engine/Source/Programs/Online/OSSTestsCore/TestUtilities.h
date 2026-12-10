// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "TestHarness.h"

class FTestUtilities
{
public:
	static FString GetUniqueTestString()
	{
		int32 Rand = FMath::RandHelper(INT_MAX);
		FString UniqueString;
		UniqueString.Append(FString::FromInt(Rand));

		return UniqueString;
	}

	static int32 GetUniqueTestInteger()
	{
		int32 Rand = FMath::RandHelper(INT_MAX);
		
		return Rand;
	}
};
