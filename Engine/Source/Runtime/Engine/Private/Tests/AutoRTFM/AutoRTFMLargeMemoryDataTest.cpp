// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "AutoRTFM.h"
#include "Serialization/LargeMemoryData.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoRTFMLargeMemoryDataTest, "AutoRTFM + FPooledLargeMemoryData", EAutomationTestFlags::EngineFilter | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::CommandletContext)

bool FAutoRTFMLargeMemoryDataTest::RunTest(const FString & Parameters)
{
	if (!AutoRTFM::ForTheRuntime::IsAutoRTFMRuntimeEnabled())
	{
		ExecutionInfo.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("SKIPPED 'FAutoRTFMLargeMemoryDataTest' test. AutoRTFM disabled.")));
		return true;
	}

	AutoRTFM::Transact([&]
	{
		FPooledLargeMemoryData Data;
	});

	AutoRTFM::Transact([&]
	{
		FPooledLargeMemoryData Data;
		AutoRTFM::AbortTransaction();
	});

	AutoRTFM::Transact([&]
	{
		{
			FPooledLargeMemoryData Data;
		}
		AutoRTFM::AbortTransaction();
	});

	return true;
}

#endif //WITH_DEV_AUTOMATION_TESTS
