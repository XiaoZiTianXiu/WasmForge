// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/PThreadRunnableThread.h"
#include "Stats/Stats.h"
#if PLATFORM_WASM
#include "WasmExceptionGuard.h"
#endif

#if	PLATFORM_USE_PTHREADS


uint32 FRunnableThreadPThread::Run()
{
	// Assume we'll fail init
	uint32 ExitCode = 1;
	check(Runnable);

	// Initialize the runnable object
	bool bInitialized = false;
#if PLATFORM_WASM
	WasmForgeRunGuarded(TEXT("FRunnableThreadPThread::Init"), [&]() { bInitialized = Runnable->Init(); });
#else
	bInitialized = Runnable->Init();
#endif
	if (bInitialized)
	{
		// Initialization has completed, release the sync event
		ThreadInitSyncEvent->Trigger();

		// Setup TLS for this thread, used by FTlsAutoCleanup objects.
		SetTls();

		// Now run the task that needs to be done
#if PLATFORM_WASM
		WasmForgeRunGuarded(TEXT("FRunnableThreadPThread::Run"), [&]() { ExitCode = Runnable->Run(); });
		// Allow any allocated resources to be cleaned up
		WasmForgeRunGuarded(TEXT("FRunnableThreadPThread::Exit"), [&]() { Runnable->Exit(); });
#else
		ExitCode = Runnable->Run();
		// Allow any allocated resources to be cleaned up
		Runnable->Exit();
#endif

#if STATS
		FThreadStats::Shutdown();
#endif
		FreeTls();
	}
	else
	{
		// Initialization has failed, release the sync event
		ThreadInitSyncEvent->Trigger();
	}

	return ExitCode;
}


#endif // PLATFORM_USE_PTHREADS
