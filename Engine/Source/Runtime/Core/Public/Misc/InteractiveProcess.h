// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "Logging/LogMacros.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"
#include "Misc/Timespan.h"
#include "Templates/Function.h"
#include "Templates/PimplPtr.h"

#if UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_5_9 // UE 5.9: UE6 guards this with IN_6_0
#include "Containers/Queue.h"
#endif

class FRunnableThread;

DECLARE_LOG_CATEGORY_EXTERN(LogInteractiveProcess, Log, All);

/** Receives the process return code and a cancellation flag. */
DECLARE_DELEGATE_TwoParams(FOnInteractiveProcessCompleted, int32, bool);

/** Receives a line of process output. */
DECLARE_DELEGATE_OneParam(FOnInteractiveProcessOutput, const FString&);

/** Options for process I/O and lifetime. */
struct FInteractiveProcessSettings
{
	/**
	 * Directory to start the process in. Empty inherits the current working directory.
	 * Linux ignores it, because FUnixPlatformProcess::CreateProc does not apply a working directory.
	 */
	FString WorkingDirectory;

	bool bHidden = true;

	/**
	 * Queue standard output bytes for ReadOutput() instead of passing lines to OnOutput().
	 * Use this for protocols, which need the bytes unchanged.
	 */
	bool bQueueOutput = false;

	/**
	 * With bQueueOutput, pause stdout reads at this queue size until the caller consumes bytes.
	 * A single pipe read can exceed the limit. Values below one are clamped to one.
	 */
	int32 MaxQueuedOutputBytes = 16 * 1024 * 1024;

	/**
	 * Receives stderr lines on the reader thread, truncated at 4 KiB. On Windows a line that is
	 * not UTF-8 is decoded with the OEM code page. Calls can continue after Cancel(). The callback
	 * must not destroy FInteractiveProcess, whose destructor joins the reader.
	 * When unset, stderr shares the stdout pipe.
	 */
	TFunction<void(const FString& Line)> OnErrorLine;

	/**
	 * On Windows, use a job to end its members on Cancel() or owner crash. Descendants started
	 * before job assignment or with CREATE_BREAKAWAY_FROM_JOB can escape. When false,
	 * Cancel(true) uses termination by parent process ID.
	 */
	bool bEndDescendantsWithOwner = false;
};

/**
* Runs a child process with separate threads for reading output and writing input.
* Output and completion callbacks run on the reader thread and must not destroy this object.
* The destructor cancels the process and joins both threads.
*/
class FInteractiveProcess
	: public FRunnable
{
public:

	/**
	* Creates a new interactive process.
	*
	* @param InURL The URL of the executable to launch.
	* @param InParams The command line parameters.
	* @param InHidden Whether the window of the process should be hidden.
	* @param LongTime Unused.
	*/
	CORE_API FInteractiveProcess(const FString& InURL, const FString& InParams, bool InHidden, bool LongTime = false);

	/**
	* Creates a new interactive process.
	*
	* @param InURL The URL of the executable to launch.
	* @param InParams The command line parameters.
	* @param InWorkingDir The URL of the working dir where the executable should launch.
	* @param InHidden Whether the window of the process should be hidden.
	* @param LongTime Unused.
	*/
	CORE_API FInteractiveProcess(const FString& InURL, const FString& InParams, const FString& InWorkingDir, bool InHidden, bool LongTime = false);

	/**
	* Creates a new interactive process.
	*
	* @param InURL The path of the executable to launch, without quotes.
	* @param InParams The command line parameters, already quoted for the platform's parser.
	* @param InSettings Options for the process.
	*/
	CORE_API FInteractiveProcess(const FString& InURL, const FString& InParams, const FInteractiveProcessSettings& InSettings);

	CORE_API ~FInteractiveProcess();

	/** Returns elapsed time while running, or the duration recorded when the reader finished. */
	CORE_API FTimespan GetDuration() const;

	/**
	* Returns a borrowed process handle, invalid if no process was created.
	* This object owns and closes the handle.
	*/
	FProcHandle GetProcessHandle() const
	{
		return ProcessHandle;
	}

	/**
	* Returns true from launch until the reader finishes with the process.
	* Returns false before OnCompleted or OnCanceled runs.
	*/
	CORE_API bool IsRunning() const;

	/** Returns true when the process and its I/O threads start successfully. */
	CORE_API bool Launch();

	/** Returns the delegate called on the reader thread after cancellation. */
	FSimpleDelegate& OnCanceled()
	{
		return CanceledDelegate;
	}

	/** Returns the delegate called after natural exit, with the return code and false. */
	FOnInteractiveProcessCompleted& OnCompleted()
	{
		return CompletedDelegate;
	}

	/**
	* Receives stdout lines on the reader thread. Empty lines and trailing CRs are omitted.
	* Unterminated lines flush at 1 MiB, allowing up to three extra bytes to complete UTF-8.
	* Unused with FInteractiveProcessSettings::bQueueOutput.
	*/
	FOnInteractiveProcessOutput& OnOutput()
	{
		return OutputDelegate;
	}

	/**
	* Sends the string, converted to UTF-8 and followed by a newline, to the process.
	* Messages sent before Launch() are delivered once the process starts.
	*/
	CORE_API void SendWhenReady(const FString &Message);

	/**
	* Sends the data unchanged to the process.
	* Messages sent before Launch() are delivered once the process starts.
	*/
	CORE_API void SendWhenReady(const TArray<uint8> &Data);

	/**
	* Queues bytes for the process's standard input.
	*
	* Unsent input is limited to MaxPendingWriteBytes. A write past that limit cancels the process.
	* Delivery can still fail after acceptance.
	*
	* @return true when the bytes are queued.
	*/
	CORE_API bool Write(TConstArrayView<uint8> Data);

	/**
	* Appends up to MaxBytes of queued stdout to OutBytes, oldest first.
	* Requires FInteractiveProcessSettings::bQueueOutput.
	*
	* @return The return code once output collection is complete and the queue is empty. Deliver
	*         OutBytes before reporting the exit. Cancellation reports -1.
	*/
	CORE_API TOptional<int32> ReadOutput(int32 MaxBytes, TArray<uint8>& OutBytes);

	/** Returns the exit code recorded by the reader, or -1 for cancellation. */
	int GetReturnCode() const
	{
		return ReturnCode;
	}

	/**
	* Cancels the process. Safe to call more than once.
	*
	* @param InKillTree Whether to terminate descendants by parent process ID. A Windows job,
	*                   when enabled, ends all members regardless of this argument.
	*/
	CORE_API void Cancel(bool InKillTree = false);

	/** Limit for input that has not been sent to the process yet. */
	static CORE_API const int32 MaxPendingWriteBytes;

	// FRunnable interface

	virtual bool Init() override
	{
		return true;
	}

	CORE_API virtual uint32 Run() override;

	virtual void Stop() override
	{
		Cancel();
	}

	virtual void Exit() override { }

protected:

	/** Splits Output at newlines and passes nonempty lines to the output delegate. */
	CORE_API void ProcessOutput(const FString& Output);

	/** No-op retained for source compatibility. */
	CORE_API void SendMessageToProcessIf();

private:

	struct FImpl;

	void RunWriter();

	// Records exit so Cancel() cannot terminate a reused process ID.
	bool IsProcessRunning();

	/** On Linux, waits for a canceled process to exit, ending it if it ignores the request. */
	void WaitForCanceledProcess();

	// Reads whatever the process has written to each pipe. Returns whether anything was read.
	bool ReceiveOutput(TArray<uint8>& Buffer);
	bool ReceiveErrorOutput(TArray<uint8>& Buffer);

	void ReportOutputLine();
	void ReportErrorLine();

	FString URL;

	FString Params;

	FInteractiveProcessSettings Settings;

	FProcHandle ProcessHandle;

	FRunnableThread* Thread = nullptr;

	int ReturnCode = 0;

	FDateTime StartTime;

	FDateTime EndTime;

	TPimplPtr<FImpl> Impl;

	FSimpleDelegate CanceledDelegate;

	FOnInteractiveProcessCompleted CompletedDelegate;

	FOnInteractiveProcessOutput OutputDelegate;
};
