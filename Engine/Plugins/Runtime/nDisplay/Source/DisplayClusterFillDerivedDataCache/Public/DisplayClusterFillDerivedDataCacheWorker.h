// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/SingleThreadRunnable.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"

#include <atomic>

class FAsyncTaskNotification;

struct FProcHandle;

/**
 * Runs the DerivedDataCache commandlet ("Fill Derived Data Cache") in a child process and reports its progress in an
 * editor notification. Construct it, then call Start(). Destroying a running worker kills the process.
 */
class FDisplayClusterFillDerivedDataCacheWorker : public FRunnable, public FSingleThreadRunnable
{
public:

	/**
	 * Called on the game thread once the process has exited. ReturnCode is the process exit code (meaningless when
	 * bWasCancelled is true; a killed process may report 0). Not called when the process fails to start.
	 */
	using FOnCompleted = TFunction<void(int32 ReturnCode, bool bWasCancelled)>;

	/** Fills the DDC for every platform the project supports (GetSupportedPlatforms), like the Build menu entry. */
	FDisplayClusterFillDerivedDataCacheWorker();

	/** Fills the DDC for Platforms (ini platform names, e.g. "Windows"); empty = GetSupportedPlatforms(). */
	FDisplayClusterFillDerivedDataCacheWorker(const TArray<FString>& InPlatforms, FOnCompleted InOnCompleted);

	/**
	 * Runs an arbitrary command instead of the commandlet, without a notification. For tests of the process handling,
	 * cancellation and completion callback.
	 */
	static TUniquePtr<FDisplayClusterFillDerivedDataCacheWorker> CreateForCommand(const FString& InExecutable, const FString& InArguments, FOnCompleted InOnCompleted);

	virtual ~FDisplayClusterFillDerivedDataCacheWorker() override;

	/**
	 * The project's supported target platforms (ini platform names, sorted), the default platforms of a fill. If the
	 * project lists no target platforms, every known true platform.
	 */
	static TArray<FString> GetSupportedPlatforms();

	/** Starts the process. Returns false (and logs) if it is already started or the process fails to start. */
	bool Start();

	/** Requests the process and its child processes be killed (the reader thread does it within 0.5 s). The completion callback still runs, with bWasCancelled = true. Thread safe. */
	void Cancel();

	/** Whether Start() succeeded and the completion callback hasn't run yet. */
	bool IsRunning() const;

	/** Same as Cancel(); kept for existing callers. */
	void CancelTask()
	{
		Cancel();
	}

	//~ Begin FRunnable implementation
	virtual uint32 Run() override;
	virtual void Stop() override
	{
		Cancel();
	}
	//~ End FRunnable implementation

	//~ Begin FSingleThreadRunnable implementation
	virtual void Tick() override
	{
		PollCommandlet();
	}
	virtual FSingleThreadRunnable* GetSingleThreadInterface() override
	{
		return this;
	}
	//~ End FSingleThreadRunnable implementation

protected:

	void RegexParseForEnumerationCount(const FString& LogString);
	void RegexParseForLoadingProgress(const FString& LogString);
	void RegexParseForCompilationProgress(const FString& LogString);

	FString GetDdcCommandletParams() const;
	FString GetTargetPlatformParams() const;

	FString GetLastWholeLogBlock(const FString& LogString);

	/** Reads and parses the process output once. Returns false once the process has exited. */
	bool PollCommandlet();

	/** Game thread: once the process has exited, updates the notification and calls the completion callback. */
	bool TickCompletion(float DeltaTime);

	void CompleteCommandletAndShowNotification();

	/** Progress notification; null for CreateForCommand workers */
	TUniquePtr<FAsyncTaskNotification> ProgressNotification;

private:

	TUniquePtr<FRunnableThread> Thread;

	int32 ResultCode = 0;
	std::atomic<bool> bWasCancelled { false };
	std::atomic<bool> bProcessExited { false };
	bool bShowNotification = true;
	/** Reader thread only: TerminateProc was called after a cancel request */
	bool bTerminateRequested = false;
	bool bStarted = false;
	bool bCompleted = false;
	FProcHandle ProcessHandle;

	void* ReadPipe = nullptr;
	void* WritePipe = nullptr;

	FString LastPartialLogLine;

	int32 LoadingTotal = INDEX_NONE;
	int32 CompileTotal = INDEX_NONE;
	int32 AssetsWaitingToCompile = INDEX_NONE;

	TArray<FString> Platforms;
	FOnCompleted OnCompleted;
	FTSTicker::FDelegateHandle CompletionTickerHandle;

	FString CurrentExecutableName;
	FString Arguments;
};
