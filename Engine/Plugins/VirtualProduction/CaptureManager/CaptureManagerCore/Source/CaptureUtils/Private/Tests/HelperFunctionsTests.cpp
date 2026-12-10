// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/HelperFunctions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/TaskGraphInterfaces.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Tasks/Task.h"

#include <atomic>

namespace UE::CaptureManager::HelperFunctionsTests
{

/** Runs game-thread tasks until InWorker completes or InTimeoutSeconds pass. Returns whether it completed. */
static bool PumpGameThreadUntil(const UE::Tasks::FTask& InWorker, double InTimeoutSeconds = 10.0)
{
	const double Deadline = FPlatformTime::Seconds() + InTimeoutSeconds;
	while (!InWorker.IsCompleted() && FPlatformTime::Seconds() < Deadline)
	{
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::Sleep(0.001f);
	}
	return InWorker.IsCompleted();
}

/** Waits for InWorker without running game-thread tasks, as a game thread blocked at exit does. */
static bool SleepUntil(const UE::Tasks::FTask& InWorker, double InTimeoutSeconds = 10.0)
{
	const double Deadline = FPlatformTime::Seconds() + InTimeoutSeconds;
	while (!InWorker.IsCompleted() && FPlatformTime::Seconds() < Deadline)
	{
		FPlatformProcess::Sleep(0.005f);
	}
	return InWorker.IsCompleted();
}

}

namespace UE::CaptureManager
{

static constexpr EAutomationTestFlags TryCallOnGameThreadTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTryCallOnGameThreadInlineTest, "CaptureManager.CaptureUtils.TryCallOnGameThread.RunsInlineOnGameThread",
	TryCallOnGameThreadTestFlags)

bool FTryCallOnGameThreadInlineTest::RunTest(const FString& InParameters)
{
	bool bRan = false;
	const bool bResult = TryCallOnGameThread([&bRan]() { bRan = true; }, []() { return true; });

	TestTrue(TEXT("Runs at once on the game thread, even when told to give up"), bResult && bRan);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTryCallOnGameThreadFromWorkerTest, "CaptureManager.CaptureUtils.TryCallOnGameThread.RunsOnGameThreadFromWorker",
	TryCallOnGameThreadTestFlags)

bool FTryCallOnGameThreadFromWorkerTest::RunTest(const FString& InParameters)
{
	using namespace HelperFunctionsTests;

	std::atomic<bool> bRanOnGameThread = false;
	std::atomic<bool> bResult = false;
	std::atomic<bool> bTimedOut = false;

	UE::Tasks::FTask Worker = UE::Tasks::Launch(UE_SOURCE_LOCATION, [&bRanOnGameThread, &bResult, &bTimedOut]()
	{
		bResult = TryCallOnGameThread([&bRanOnGameThread]() { bRanOnGameThread = IsInGameThread(); }, [&bTimedOut]() { return bTimedOut.load(); });
	});

	if (!TestTrue(TEXT("The worker finished while the game thread ran its tasks"), PumpGameThreadUntil(Worker)))
	{
		// The worker still references this frame: let it give up, and wait without running its task here.
		bTimedOut = true;
		SleepUntil(Worker, MAX_dbl);
	}

	TestTrue(TEXT("The function ran on the game thread"), bRanOnGameThread.load());
	TestTrue(TEXT("Reported as run"), bResult.load());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTryCallOnGameThreadGivesUpTest, "CaptureManager.CaptureUtils.TryCallOnGameThread.GivesUpBeforeStarting",
	TryCallOnGameThreadTestFlags)

bool FTryCallOnGameThreadGivesUpTest::RunTest(const FString& InParameters)
{
	using namespace HelperFunctionsTests;

	std::atomic<bool> bRan = false;
	std::atomic<bool> bResult = true;

	// The game thread does not run tasks while the worker waits, so the call cannot start before it is given up on.
	UE::Tasks::FTask Worker = UE::Tasks::Launch(UE_SOURCE_LOCATION, [&bRan, &bResult]()
	{
		bResult = TryCallOnGameThread([&bRan]() { bRan = true; }, []() { return true; });
	});

	if (!TestTrue(TEXT("The worker gave up without the game thread"), SleepUntil(Worker)))
	{
		PumpGameThreadUntil(Worker);
		Worker.Wait();
	}

	TestFalse(TEXT("Reported as not run"), bResult.load());

	// The queued task now finds the call given up on.
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	TestFalse(TEXT("A call given up on never runs"), bRan.load());
	return true;
}

}

#endif // WITH_DEV_AUTOMATION_TESTS
