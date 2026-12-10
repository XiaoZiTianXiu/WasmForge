// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if PLATFORM_MAC && WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProcess.h"
#include "Mac/CocoaThreadDiagnostics.h"
#include "Mac/MacPlatformCrashContext.h"
#include "Misc/AutomationTest.h"

#include <signal.h>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCocoaThreadDiagnosticsTest, "System.Core.Mac.CocoaThreadDiagnostics", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCocoaThreadDiagnosticsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Mac::Private;

	const FCocoaThreadCallSnapshot InitialState = CaptureCocoaThreadCallState();
	FCocoaThreadCallSnapshot CrashSnapshot;
	{
		FCocoaThreadCallScope OuterScope(true, true, ECocoaThreadWaitMode::UnrealResize);
		FCocoaThreadCallSnapshot OuterState = CaptureCocoaThreadCallState();
		TestEqual(TEXT("Dispatch increases nesting depth"), OuterState.GetDepth(), InitialState.GetDepth() + 1);
		TestTrue(TEXT("Main thread destination"), OuterState.IsMainThreadTarget());
		TestTrue(TEXT("Synchronous dispatch"), OuterState.IsSynchronous());
		TestEqual(TEXT("Initial phase"), uint8(OuterState.GetPhase()), uint8(ECocoaThreadCallPhase::Scheduling));
		TestEqual(TEXT("Wait mode"), uint8(OuterState.GetWaitMode()), uint8(ECocoaThreadWaitMode::UnrealResize));
		TestTrue(TEXT("Synchronous dispatch captures start time"), OuterState.StartCycles != 0);
		TestEqual(TEXT("Elapsed time uses the saved start"), OuterState.GetWaitSeconds(OuterState.StartCycles + 1000), FPlatformTime::ToSeconds64(1000));
		const FCocoaThreadCallSnapshot InterruptedUpdate{OuterState.Value, 0};
		TestEqual(TEXT("Interrupted pair update omits duration"), InterruptedUpdate.GetWaitSeconds(FPlatformTime::Cycles64()), -1.0);

		OuterScope.SetPhase(ECocoaThreadCallPhase::Pumping);
		OuterState = CaptureCocoaThreadCallState();
		FMacCrashContext TimedContext(ECrashContextType::Ensure, TEXT("Cocoa thread diagnostics test"));
		TimedContext.SerializeContentToBuffer();
		TestTrue(TEXT("Synchronous dispatch serializes elapsed time"), TimedContext.GetBuffer().Contains(TEXT("<CocoaThreadCallWaitSeconds>")));
		TestTrue(TEXT("Ensure has no signal"), TimedContext.GetBuffer().Contains(TEXT("<CrashSignal>0</CrashSignal>")));
		TestFalse(TEXT("Ensure has no sender"), TimedContext.GetBuffer().Contains(TEXT("<CrashSignalSenderPid>")));

		siginfo_t UserSignalInfo = {};
		UserSignalInfo.si_code = SI_USER;
		UserSignalInfo.si_pid = FPlatformProcess::GetCurrentProcessId();
		FMacCrashContext UserSignalContext(ECrashContextType::Crash, TEXT("Cocoa signal sender test"));
		UserSignalContext.Signal = SIGTERM;
		UserSignalContext.Info = &UserSignalInfo;
		UserSignalContext.SerializeContentToBuffer();
		TestTrue(TEXT("User signal serializes sender PID"), UserSignalContext.GetBuffer().Contains(FString::Printf(TEXT("<CrashSignalSenderPid>%d</CrashSignalSenderPid>"), UserSignalInfo.si_pid)));

		siginfo_t FaultInfo = {};
		FaultInfo.si_code = SEGV_MAPERR;
		FMacCrashContext FaultContext(ECrashContextType::Crash, TEXT("Cocoa fault sender test"));
		FaultContext.Signal = SIGSEGV;
		FaultContext.Info = &FaultInfo;
		FaultContext.SerializeContentToBuffer();
		TestFalse(TEXT("Hardware fault does not serialize a sender"), FaultContext.GetBuffer().Contains(TEXT("<CrashSignalSenderPid>")));

		{
			FCocoaThreadCallScope InnerScope(false, false, ECocoaThreadWaitMode::Default);
			const FCocoaThreadCallSnapshot InnerState = CaptureCocoaThreadCallState();
			TestEqual(TEXT("Reentrant dispatch increases nesting depth"), InnerState.GetDepth(), OuterState.GetDepth() + 1);
			TestFalse(TEXT("Game thread destination"), InnerState.IsMainThreadTarget());
			TestFalse(TEXT("Asynchronous dispatch"), InnerState.IsSynchronous());
			TestEqual(TEXT("Asynchronous dispatch has no wait mode"), uint8(InnerState.GetWaitMode()), uint8(ECocoaThreadWaitMode::None));
			TestEqual(TEXT("Asynchronous dispatch has no start time"), InnerState.StartCycles, uint64(0));
			TestEqual(TEXT("Asynchronous dispatch has no duration"), InnerState.GetWaitSeconds(FPlatformTime::Cycles64()), -1.0);
			FMacCrashContext AsyncContext(ECrashContextType::Ensure, TEXT("Cocoa asynchronous diagnostics test"));
			AsyncContext.SerializeContentToBuffer();
			TestFalse(TEXT("Asynchronous dispatch omits elapsed time"), AsyncContext.GetBuffer().Contains(TEXT("<CocoaThreadCallWaitSeconds>")));
			InnerScope.SetPhase(ECocoaThreadCallPhase::Waking);
			CrashSnapshot = CaptureCocoaThreadCallState();
		}
		TestEqual(TEXT("Reentrant dispatch restores entire outer snapshot"), CaptureCocoaThreadCallState().Value, OuterState.Value);
		TestEqual(TEXT("Reentrant dispatch restores outer start time"), CaptureCocoaThreadCallState().StartCycles, OuterState.StartCycles);
		TestEqual(TEXT("Captured snapshot survives scope exit"), uint8(CrashSnapshot.GetPhase()), uint8(ECocoaThreadCallPhase::Waking));

		const bool bWorkerStateIsIsolated = Async(EAsyncExecution::Thread, []
		{
			if (CaptureCocoaThreadCallState().Value != 0 || CaptureCocoaThreadCallState().StartCycles != 0)
			{
				return false;
			}
			{
				FCocoaThreadCallScope WorkerScope(false, true, ECocoaThreadWaitMode::Default);
				WorkerScope.SetPhase(ECocoaThreadCallPhase::Waiting);
				const FCocoaThreadCallSnapshot WorkerState = CaptureCocoaThreadCallState();
				if (WorkerState.GetDepth() != 1 || WorkerState.IsMainThreadTarget() || WorkerState.GetPhase() != ECocoaThreadCallPhase::Waiting || WorkerState.StartCycles == 0)
				{
					return false;
				}
			}
			return CaptureCocoaThreadCallState().Value == 0 && CaptureCocoaThreadCallState().StartCycles == 0;
		}).Get();
		TestTrue(TEXT("Worker maintains independent state and restores it"), bWorkerStateIsIsolated);
		TestEqual(TEXT("Worker does not change calling thread state"), CaptureCocoaThreadCallState().Value, OuterState.Value);

		OuterScope.SetPhase(ECocoaThreadCallPhase::Waiting);
		TestEqual(TEXT("Semaphore wait phase"), uint8(CaptureCocoaThreadCallState().GetPhase()), uint8(ECocoaThreadCallPhase::Waiting));
		OuterScope.SetPhase(ECocoaThreadCallPhase::Completing);
		TestEqual(TEXT("Cleanup is distinct from semaphore wait"), uint8(CaptureCocoaThreadCallState().GetPhase()), uint8(ECocoaThreadCallPhase::Completing));
	}
	TestEqual(TEXT("Dispatch restores initial snapshot"), CaptureCocoaThreadCallState().Value, InitialState.Value);
	TestEqual(TEXT("Dispatch restores initial start time"), CaptureCocoaThreadCallState().StartCycles, InitialState.StartCycles);
	return true;
}

#endif
