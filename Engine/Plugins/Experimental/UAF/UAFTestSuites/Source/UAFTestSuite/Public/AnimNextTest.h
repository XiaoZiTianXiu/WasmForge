// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextTest.generated.h"

#define UE_API UAFTESTSUITE_API

//// --- Raw type ---
USTRUCT()
struct FAnimNextTestData
{
	GENERATED_BODY()

	float A = 0.f;
	float B = 0.f;
};

namespace UE::UAF::Tests
{

struct FUtils final
{
	// Clean up after tests. Clears transaction buffer, collects garbage
	static UE_API void CleanupAfterTests();
	static UE_API class UWorld* GetWorld();
};

}

#undef UE_API
