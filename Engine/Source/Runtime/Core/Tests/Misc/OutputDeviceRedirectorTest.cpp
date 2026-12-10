// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/OutputDeviceRedirector.h"

#if WITH_TESTS
#include "CoreGlobals.h"
#include "Tests/TestHarnessAdapter.h"

TEST_CASE_NAMED(FOutputDeviceRedirectorTest, "Core::Logging::OutputDeviceRedirector", "[Core][EngineFilter]")
{
	bool bHasThread = GLog->TryStartDedicatedPrimaryThread();

	// Test a fence with a dedicated logging thread when available.
	if (bHasThread)
	{
		FOutputDeviceFence Fence = GLog->CreateFence();
		Fence.Wait();
	}

	if (bHasThread)
	{
		GLog->SetCurrentThreadAsPrimaryThread();
	}

	// Test a fence without a dedicated logging thread.
	{
		FOutputDeviceFence Fence = GLog->CreateFence();
		Fence.Wait();
	}

	if (bHasThread)
	{
		GLog->TryStartDedicatedPrimaryThread();
	}
}

#endif // WITH_TESTS
