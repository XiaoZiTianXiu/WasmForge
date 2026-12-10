// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS

#include "Tests/TestHarnessAdapter.h"
#include "Tests/Assertions.h"

TEST_CASE_NAMED(FHashTest, "System::Core::Hash::TypeHash", "[Core][Hash][SmokeFilter]")
{
	const void* NullPtr = nullptr;
	const uint32 NullPtrHash = GetTypeHash(NullPtr);
	CHECK(NullPtrHash == 0);

	void* HighBitsPtr = (void*)0x00007ff000000000;
	const uint32 HighBitsPtrHash = GetTypeHash(HighBitsPtr);
	CHECK(HighBitsPtrHash != 0);
}

#endif //WITH_TESTS