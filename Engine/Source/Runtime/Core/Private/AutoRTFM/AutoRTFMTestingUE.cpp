// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AutoRTFM/AutoRTFMTestingUE.h"

#if AUTORTFM_ENABLE_TEST_UTILS

#include "CoreGlobals.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "HAL/Thread.h"

#include <stdlib.h>

namespace AutoRTFM
{
#if UE_AUTORTFM
	// Declared in AutoRTFMUE.cpp
	extern TFunction<void(autortfm_extern_api&)> GInterceptExternAPIsForTesting;
#endif
}

namespace AutoRTFM::Testing
{

void InterceptExternAPIs([[maybe_unused]] TFunction<void(autortfm_extern_api&)> Intercept)
{
#if UE_AUTORTFM
	GInterceptExternAPIsForTesting = Intercept;
#endif
}

void PrintCallstackOnCrash(uint32 TimeoutSeconds /* = 0 */)
{
	// Enable guarded execution so that check/ensure failures raise SEH exceptions
	// (caught by the VEH handler installed below) instead of logging and terminating the process.
	GIsGuarded = true;

	OnCrash([](const FCrashInfo& Info)
	{
		static constexpr uint32 MaxCallstackDepth = 256;
		uint64 Callstack[MaxCallstackDepth] = {};
		uint32 NumFrames = FPlatformStackWalk::CaptureStackBackTrace(Callstack, MaxCallstackDepth);
		uint64* Frames = Callstack;
		for (uint32 FrameIndex = 0; FrameIndex < NumFrames; FrameIndex++)
		{
			if (Frames[FrameIndex] == reinterpret_cast<uint64>(Info.ProgramCounter))
			{
				Frames += FrameIndex;
				NumFrames -= FrameIndex;
				break;
			}
		}
		fprintf(stderr, "=== Critical error: %s ===\n", Info.Kind);
		for (uint32 FrameIndex = 0; FrameIndex < NumFrames; FrameIndex++)
		{
			static constexpr uint32 StringSize = 1024;
			char String[StringSize] = {};
			FPlatformStackWalk::ProgramCounterToHumanReadableString(
				static_cast<int32>(FrameIndex), Frames[FrameIndex], String, StringSize);
			fprintf(stderr, "%s\n", String);
		}
	});
	
	if (TimeoutSeconds > 0)
	{
		const uint32 MainThreadId = FPlatformTLS::GetCurrentThreadId();
		// Intentionally leaked: FThread::Detach() is disabled and Join() would
		// block for the whole timeout, so neither is usable here. Skipping the
		// destructor avoids the "must be joined or detached before destruction"
		// assertion at static teardown when the test finishes before the timeout.
		[[maybe_unused]] static FThread* TimeoutThread = new FThread(TEXT("TimeoutThread"), [TimeoutSeconds, MainThreadId]()
		{
			FPlatformProcess::Sleep(static_cast<float>(TimeoutSeconds));
			fprintf(stderr, "=== Process timeout reached ===\n");

			// No-op on platforms whose FPlatformStackWalk uses the generic stub;
			// the buffer simply remains empty in that case.
			static constexpr SIZE_T StackTraceSize = 65535;
			static ANSICHAR StackTrace[StackTraceSize] = {};
			FPlatformStackWalk::ThreadStackWalkAndDump(StackTrace, StackTraceSize, 0, MainThreadId);
			fprintf(stderr, "%s\n", StackTrace);
			fflush(stderr);

#if PLATFORM_WINDOWS
			// Suppress the abort dialog and Watson reporter for non-interactive runs.
			_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
			abort();
		});
	}
}

}  // AutoRTFM::Testing

#endif // AUTORTFM_ENABLE_TEST_UTILS
