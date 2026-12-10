// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerIngestDispatcher.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#include <atomic>

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::CaptureManager;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestDispatcherShutdownTest,
	"CaptureManager.Scripting.Ingest.Dispatcher.ShutdownStopsRunningIngestAndRepeats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCaptureManagerIngestDispatcherShutdownTest::RunTest(const FString& Parameters)
{
	// The dispatcher logs the stopped ingest as failed.
	AddExpectedError(TEXT("Ingest failed"), EAutomationExpectedErrorFlags::Contains, 1);

	FCaptureManagerIngestDispatcher Dispatcher;
	std::atomic<bool> bStarted = false;
	std::atomic<bool> bSawStop = false;

	// An ingest that runs until it is asked to stop, as a conversion does.
	const int32 IngestId = Dispatcher.Enqueue(ECaptureManagerIngestType::MonoVideo,
		[&bStarted, &bSawStop](FText& OutError, int32, const FStopToken& InStopToken) -> UFootageCaptureData*
		{
			bStarted = true;
			const double Deadline = FPlatformTime::Seconds() + 10.0;
			while (!InStopToken.IsStopRequested() && FPlatformTime::Seconds() < Deadline)
			{
				FPlatformProcess::Sleep(0.005f);
			}
			bSawStop = InStopToken.IsStopRequested();
			OutError = FText::AsCultureInvariant(TEXT("Stopped"));
			return nullptr;
		},
		FCaptureManagerIngestSuccess(), FCaptureManagerIngestFailed());
	TestNotEqual(TEXT("The ingest is accepted"), IngestId, static_cast<int32>(INDEX_NONE));

	const double StartDeadline = FPlatformTime::Seconds() + 10.0;
	while (!bStarted && FPlatformTime::Seconds() < StartDeadline)
	{
		FPlatformProcess::Sleep(0.005f);
	}
	TestTrue(TEXT("The ingest started"), bStarted.load());

	// As at engine exit, then again from ShutdownModule.
	Dispatcher.Shutdown();
	TestTrue(TEXT("Shutdown stopped the running ingest and waited for it"), bSawStop.load());

	Dispatcher.Shutdown();
	TestEqual(TEXT("A later ingest is refused"),
		Dispatcher.Enqueue(ECaptureManagerIngestType::MonoVideo,
			[](FText&, int32, const FStopToken&) -> UFootageCaptureData* { return nullptr; },
			FCaptureManagerIngestSuccess(), FCaptureManagerIngestFailed()),
		static_cast<int32>(INDEX_NONE));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
