// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"

class IConsoleVariable;

APPLICATIONCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogInputThread, Log, All);

/**
 * Dedicated input thread and the coordinator for the whole multi-threaded input pipeline.
 *
 * When enabled, FInputThread:
 *   1. installs the FMultiThreadedInputMessageHandler proxy + game-thread consumer on the platform
 *      application (via GenericApplication::InitializeInputProcessing), so device input is captured
 *      and fanned through FGenericPlatformInputPump instead of dispatched synchronously, and
 *   2. spawns the FRunnableThread that calls FGenericPlatformInputPump::PollAllDevices() at input.Thread.Hz to tick
 *      InputThreadSafe devices ahead of the game frame.
 *
 * Enable the input thread with:
 *   - Console: input.UseInputThread 0/1   (takes effect immediately)
 *   - Command line: -InputThread or -NoInputThread
 *   - C++: FInputThread::SetUseInputThread(bool)
 *   - Ini files (e.g. DefaultEngine.ini [ConsoleVariables] section) before engine init
 */
class FInputThread final
{
public:
	/**
	 * Spawn the input thread if possible and requested
	 */
	APPLICATIONCORE_API static void Startup();

	/** Signal the thread to stop and join it. Safe to call when not running (no-op). */
	APPLICATIONCORE_API static void Shutdown();

	/**
	 * Returns true if the input thread is currently running right now
	 */
	APPLICATIONCORE_API static bool IsRunning();

	/**
	 * Runtime toggle for enabling/disabling if the input thread is running
	 */
	APPLICATIONCORE_API static void SetUseInputThread(bool bInUseInputThread);

	/**
	 * Scoped suspend of the input thread. On construction this type will stop the input thread,
	 * and on destruction it will flag to resume the thread.
	 *
	 * Useful for any changes to the app's message handler or other game thread driven logic which
	 * would require a modification of state that the input thread shares
	 */
	class FScopedSuspend
	{
	public:
		APPLICATIONCORE_API FScopedSuspend();
		APPLICATIONCORE_API ~FScopedSuspend();

		FScopedSuspend(const FScopedSuspend&) = delete;
		FScopedSuspend& operator=(const FScopedSuspend&) = delete;

	private:
		bool bWasRunning = false;
	};

private:
	/**
	 * The runtime intent: should the dedicated input thread be running? Driven by CVar
	 * input.UseInputThread. Internal — outside code wants IsRunning() (actual state), not intent.
	 */
	APPLICATIONCORE_API static bool IsUsingInputThread();

	/**
	 * True when threaded input is both wanted (IsUsingInputThread) and allowed for this process
	 * (ShouldCreateInputThread). The single internal condition that gates the whole pipeline — the
	 * proxy + game-thread consumer are installed exactly when this is true, alongside the thread.
	 * Internal to ReconcileInputPipeline; outside code wants IsRunning().
	 */
	APPLICATIONCORE_API static bool IsInputPipelineEnabled();

	/**
	 * Decides whether the dedicated input thread may be created for this process.
	 * Returns false (and logs the reason to LogInputThread) for headless, commandlet, or
	 * unattended-without-input processes. Consulted in addition to IsUsingInputThread().
	 */
	APPLICATIONCORE_API static bool ShouldCreateInputThread();

	/**
	 * Reconcile the whole pipeline with IsInputPipelineEnabled(): when enabled, install the proxy
	 * (on the current FGenericPlatformInputPump application) then spawn the thread; when disabled, stop the thread
	 * then uninstall the proxy. Ordering keeps the device-handler rebind off-thread-safe. Idempotent.
	 * Game thread only.
	 */
	APPLICATIONCORE_API static void ReconcileInputPipeline();

	/** Spawn the runnable if wanted and not already running. Game thread only. */
	APPLICATIONCORE_API static void StartThreadIfWanted();

	/** Stop and join the runnable if running. Game thread only. */
	APPLICATIONCORE_API static void StopThread();

	/** CVar sink for input.UseInputThread: reconciles the thread's existence with the new value. */
	APPLICATIONCORE_API static void OnUseInputThreadChanged(IConsoleVariable* Variable);
};
