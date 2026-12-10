// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Async/Future.h"
#include "Containers/Map.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"

#if PLATFORM_DESKTOP

class FEvent;

namespace UE::MediaToolsetVideo::Ffmpeg
{
	/**
	 * Resolves the ffmpeg executable named by r.MediaToolsetVideo.FfmpegPath to an absolute path. OutError names
	 * what was looked for when it cannot be found.
	 */
	bool ResolveFfmpegExecutable(FString& OutPath, FString& OutError);

	/** Resolves ffprobe: next to the resolved ffmpeg first, then on PATH. */
	bool ResolveFfprobeExecutable(FString& OutPath, FString& OutError);

	/**
	 * Resolves NameOrPath to an existing executable. A value containing a path separator is used as a path; a
	 * bare name is searched for on PATH, with the platform's executable extension added where it has one.
	 */
	bool ResolveExecutable(const FString& NameOrPath, FString& OutPath);

	/**
	 * Prefixes an absolute filesystem path with "file:" so that ffmpeg never reads part of it as a protocol
	 * name, as it would the "C" of "C:\" or any name containing a colon.
	 */
	FString MakeFfmpegFileUrl(const FString& FilesystemPath);

	/**
	 * Whether ExecutablePath starts and exits cleanly with -version. Checked once per executable and remembered either
	 * way, until the file's size or modification time changes.
	 */
	bool CanLaunchFfmpegTool(const FString& ExecutablePath, FString& OutError);

	/**
	 * Outcomes of probing executables by running them, remembered per path together with the file's size and
	 * modification time when the probe began. A failure is remembered as well as a success, so a broken or hung tool
	 * costs one probe rather than one per check, yet a replaced or repaired file is probed again without a restart.
	 */
	class FFfmpegProbeCache
	{
	public:
		struct FOutcome
		{
			bool bSucceeded = false;
			/** What the probe found on success, or why it failed. */
			FString Value;
		};

		/** The executable's identity to pass to Find and Add, read before probing. */
		static FFileStatData StatExecutable(const FString& ExecutablePath);

		/** The outcome remembered for ExecutablePath, if the file still matches Stat. */
		TOptional<FOutcome> Find(const FString& ExecutablePath, const FFileStatData& Stat);

		void Add(const FString& ExecutablePath, const FFileStatData& Stat, const FOutcome& Outcome);

	private:
		struct FEntry
		{
			FFileStatData Stat;
			FOutcome Outcome;
		};

		FCriticalSection Lock;
		TMap<FString, FEntry> Entries;
	};

#if WITH_DEV_AUTOMATION_TESTS
	/** How many probes every FFfmpegProbeCache has recorded, so tests can tell a remembered outcome from a new probe. */
	int32 GetProbeCountForTesting();
#endif

	/**
	 * A child process with its stdin, stdout and stderr each on a separate pipe. Used from one thread at a time,
	 * apart from Abort and the watchdog thread that runs while stdin is being written, which only ever end the child
	 * and cancel the write.
	 */
	class FFfmpegProcess
	{
	public:
		FFfmpegProcess() = default;
		FFfmpegProcess(const FFfmpegProcess&) = delete;
		FFfmpegProcess& operator=(const FFfmpegProcess&) = delete;

		/** Kills the process if it is still running. */
		~FFfmpegProcess();

		/** Starts ExecutablePath with Arguments, each quoted as needed. False with OutError if it cannot start. */
		bool Launch(const FString& ExecutablePath, TConstArrayView<FString> Arguments, FString& OutError);

		/**
		 * Kills the child from the watchdog thread when one stdin write makes no progress for Seconds, so a hung
		 * child fails WriteStdIn rather than blocking it forever. 0 or less disables it. Call before writing.
		 */
		void SetStallTimeout(double Seconds)
		{
			StallTimeoutSeconds = Seconds;
		}

		/**
		 * Writes all of Data to the child's stdin, blocking while the pipe is full. That block is the
		 * backpressure a producer relies on. Fails once the child has exited or closed its stdin, or when the
		 * stall watchdog kills it.
		 */
		bool WriteStdIn(TConstArrayView<uint8> Data, FString& OutError);

		/** Closes the child's stdin, which it reads as end of input. */
		void CloseStdIn();

		/**
		 * Any thread, including while the owner is blocked in WriteStdIn. Ends the child at once and makes the write
		 * in flight, and every later one, fail. On Windows the write is also cancelled outright, since killing the
		 * child does not break the pipe while another process holds an inherited copy of its read end. The owner
		 * still reaps and destroys the process.
		 */
		void Abort();

		/**
		 * Reads exactly OutData.Num() bytes from the child's stdout, polling ShouldAbort while it waits. Fails if
		 * the child exits first, if TimeoutSeconds passes, or if ShouldAbort returns true, which sets bOutAborted.
		 */
		bool ReadStdOut(TArrayView<uint8> OutData, double TimeoutSeconds, TFunctionRef<bool()> ShouldAbort, bool& bOutAborted, FString& OutError);

		/**
		 * Waits for the child to exit, draining stdout into the buffer GetCapturedStdOut returns and stderr into
		 * GetStdErrText, so that a child blocked on a full pipe still finishes. False on timeout.
		 */
		bool WaitForExit(double TimeoutSeconds, int32& OutReturnCode);

		/**
		 * Forcibly ends the child if it is running, without letting it finish its output, and waits for it to be
		 * gone. Only for abandoning work; a child meant to finish gets CloseStdIn and WaitForExit.
		 */
		void Kill();

		bool IsRunning();

		/** The child's process id, or 0 before a successful Launch. */
		uint32 GetProcessId() const
		{
			return ProcessId;
		}

		/** Stdout drained by WaitForExit. ReadStdOut consumes stdout directly and leaves this empty. */
		const TArray<uint8>& GetCapturedStdOut() const
		{
			return CapturedStdOut;
		}

		/** Everything the child has written to stderr so far, trimmed, as text. */
		FString GetStdErrText();

	private:
		/** Moves whatever stderr holds into CapturedStdErr without blocking. */
		void DrainStdErr();

		/** Moves whatever stdout holds into CapturedStdOut without blocking. True if anything was read. */
		bool DrainStdOut();

		void ClosePipes();

		/** Ends the child at once without reaping it: TerminateProcess on Windows, SIGKILL elsewhere. */
		void ForceKillChild();

		void StartWatchdog();
		void StopWatchdog();
		void RunWatchdog();

		/** With WatchdogLock held. Cancels a stdin write in flight where the platform can; Windows only. */
		void CancelWriteInFlight();

#if PLATFORM_WINDOWS
		/** With WatchdogLock held. Keeps a handle to the thread about to write, which CancelWriteInFlight needs. */
		void RememberWritingThread();
#endif

		FProcHandle ProcessHandle;
		uint32 ProcessId = 0;
		void* StdInWrite = nullptr;
		void* StdOutRead = nullptr;
		void* StdErrRead = nullptr;
		TArray<uint8> CapturedStdOut;
		TArray<uint8> CapturedStdErr;

		/** Stdout bytes read past the end of an earlier ReadStdOut request. */
		TArray<uint8> PendingStdOut;
		bool bExited = false;
		int32 ExitCode = 0;

		double StallTimeoutSeconds = 0.0;

		/**
		 * Guards the fields below, and bExited's writes, so that the watchdog and Abort kill only a child that has
		 * not been reaped, whose process id is therefore still the child's.
		 */
		FCriticalSection WatchdogLock;

		/** When the write in flight began, or 0 when none is. */
		double WriteStartedSeconds = 0.0;
		bool bWatchdogStopping = false;
		bool bKilledByWatchdog = false;
		bool bAbortRequested = false;
		FEvent* WatchdogWakeEvent = nullptr;
		TFuture<void> Watchdog;

#if PLATFORM_WINDOWS
		/** The thread that last wrote to stdin, opened for CancelSynchronousIo. */
		void* WritingThread = nullptr;
		uint32 WritingThreadId = 0;
#endif

#if WITH_DEV_AUTOMATION_TESTS
	public:
		/**
		 * Hands this process's copy of the child's stdin read end to Handler at Launch, which then owns it and must
		 * close it with FPlatformProcess::ClosePipe. While it stays open, killing the child does not break the pipe,
		 * as when an unrelated process inherited a copy, and the test can see what is waiting in the pipe.
		 */
		void SetChildStdInReadHandlerForTesting(TFunction<void(void* ChildStdInRead)> Handler)
		{
			ChildStdInReadHandlerForTesting = MoveTemp(Handler);
		}

	private:
		TFunction<void(void* ChildStdInRead)> ChildStdInReadHandlerForTesting;
#endif
	};

	/** Runs a process to completion, capturing its stdout and stderr. False with OutError if it cannot start or times out. */
	bool RunProcess(const FString& ExecutablePath, TConstArrayView<FString> Arguments, double TimeoutSeconds,
		TArray<uint8>& OutStdOut, FString& OutStdErr, int32& OutReturnCode, FString& OutError);

	/** Decodes UTF-8 process output to a string. */
	FString ProcessOutputToString(TConstArrayView<uint8> Bytes);
}

#endif // PLATFORM_DESKTOP
