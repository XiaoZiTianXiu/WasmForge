// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Ffmpeg/FfmpegProcess.h"

#if PLATFORM_DESKTOP

#include "Async/Async.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "HAL/UnrealMemory.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "MediaToolsetVideoLog.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "StringCVarSnapshot.h"

#include <atomic>

#if PLATFORM_UNIX || PLATFORM_MAC
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#endif

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

/** Read through this, since video readers resolve ffmpeg on worker threads. */
static UE::MediaToolsetVideo::FStringCVarSnapshot FfmpegPathSetting(TEXT("ffmpeg"));

static TAutoConsoleVariable<FString> CVarMediaToolsetVideoFfmpegPath(
	TEXT("r.MediaToolsetVideo.FfmpegPath"),
	TEXT("ffmpeg"),
	TEXT("The ffmpeg executable the ffmpeg video backends launch: a name looked up on PATH, or a path to the executable. ffprobe is looked for next to it, then on PATH."),
	FConsoleVariableDelegate::CreateLambda([](IConsoleVariable* Variable)
	{
		FfmpegPathSetting.Refresh(*Variable);
	}));

static const bool bFfmpegPathSettingRead = (FfmpegPathSetting.Refresh(*CVarMediaToolsetVideoFfmpegPath.AsVariable()), true);

namespace UE::MediaToolsetVideo::Ffmpeg
{
namespace
{
	/** Between stderr drains while writing, so a child that logs heavily cannot fill that pipe and stall. */
	constexpr int32 StdInChunkBytes = 1 << 20;

	/** For -version, which answers at once. */
	constexpr double ToolCheckTimeoutSeconds = 30.0;

	/** How often the watchdog re-cancels a write after an abort, covering one that began just as the abort landed. */
	constexpr uint32 AbortRetryMilliseconds = 5;

	const TCHAR* const AbandonedWriteError = TEXT("The write was abandoned.");

	/** Probes recorded by every FFfmpegProbeCache; read only by tests. */
	std::atomic<int32> FfmpegProbeCount{0};

	/**
	 * Quotes Argument for FPlatformProcess::CreateProc. Windows passes the command line to the child to split
	 * by the Microsoft C runtime's rules; Unix splits it in CreateProc, honouring double quotes but no escapes.
	 * Neither can carry a double quote or a line break through that, so such an argument is refused, with
	 * OutReason saying why. Mac's CreateProc also splits on every space and rejoins a quoted argument's pieces
	 * with one space, so there an argument with repeated, leading or trailing spaces would arrive changed.
	 */
	bool QuoteFfmpegArgument(const FString& Argument, FString& OutQuoted, FString& OutReason)
	{
		int32 Unused = INDEX_NONE;
		if (Argument.FindChar(TEXT('"'), Unused) || Argument.FindChar(TEXT('\n'), Unused) || Argument.FindChar(TEXT('\r'), Unused))
		{
			OutReason = TEXT("arguments cannot contain double quotes or line breaks");
			return false;
		}
#if PLATFORM_MAC
		if (Argument.Contains(TEXT("  ")) || Argument.StartsWith(TEXT(" ")) || Argument.EndsWith(TEXT(" ")))
		{
			OutReason = TEXT("on Mac, arguments cannot contain repeated spaces or start or end with one");
			return false;
		}
#endif
		if (!Argument.IsEmpty() && !Argument.Contains(TEXT(" ")) && !Argument.Contains(TEXT("\t")))
		{
			OutQuoted = Argument;
			return true;
		}
		OutQuoted = TEXT("\"");
		OutQuoted += Argument;
#if PLATFORM_WINDOWS
		// Backslashes are literal except before a quote, where each pair becomes one; doubling a trailing
		// run keeps "C:\Some Dir\" from escaping the closing quote.
		for (int32 Index = Argument.Len() - 1; Index >= 0 && Argument[Index] == TEXT('\\'); --Index)
		{
			OutQuoted += TEXT('\\');
		}
#endif
		OutQuoted += TEXT('"');
		return true;
	}

	/** Whether Path is a file this process may execute. Unix PATH lookup skips files without the execute bit. */
	bool IsExecutableFile(const FString& Path)
	{
		if (!FPaths::FileExists(Path))
		{
			return false;
		}
#if PLATFORM_UNIX || PLATFORM_MAC
		return ::access(TCHAR_TO_UTF8(*Path), X_OK) == 0;
#else
		return true;
#endif
	}

	void AddExecutableCandidates(const FString& Base, TArray<FString>& OutCandidates)
	{
		OutCandidates.Add(Base);
#if PLATFORM_WINDOWS
		if (FPaths::GetExtension(Base).IsEmpty())
		{
			OutCandidates.Add(Base + TEXT(".exe"));
		}
#endif
	}

#if PLATFORM_UNIX
	/**
	 * Unix pipes are created inheritable, and posix_spawn passes every inheritable descriptor to every child,
	 * including children other threads start meanwhile. A stray copy of either stdin end keeps that pipe open: of
	 * the write end, past CloseStdIn, so ffmpeg never sees end of input; of the read end, past ffmpeg's death, so a
	 * write blocked on a full pipe is never released. CreateProc hands ffmpeg its ends with
	 * posix_spawn_file_actions_adddup2, and a duplicated descriptor never carries FD_CLOEXEC, so marking the child's
	 * ends too still gives ffmpeg its stdin, stdout and stderr.
	 */
	void MarkFfmpegPipeCloseOnExec(void* Pipe)
	{
		const int Descriptor = static_cast<FPipeHandle*>(Pipe)->GetHandle();
		::fcntl(Descriptor, F_SETFD, ::fcntl(Descriptor, F_GETFD) | FD_CLOEXEC);
	}
#endif
}

bool ResolveExecutable(const FString& NameOrPath, FString& OutPath)
{
	const FString Trimmed = NameOrPath.TrimStartAndEnd().TrimQuotes();
	if (Trimmed.IsEmpty())
	{
		return false;
	}

	TArray<FString> Candidates;
	int32 SeparatorIndex = INDEX_NONE;
	const bool bHasSeparator = Trimmed.FindChar(TEXT('/'), SeparatorIndex) || (PLATFORM_WINDOWS && Trimmed.FindChar(TEXT('\\'), SeparatorIndex));
	if (bHasSeparator)
	{
		AddExecutableCandidates(FPaths::ConvertRelativePathToFull(Trimmed), Candidates);
	}
	else
	{
		TArray<FString> Directories;
		FPlatformMisc::GetEnvironmentVariable(TEXT("PATH")).ParseIntoArray(Directories, FPlatformMisc::GetPathVarDelimiter(), true);
		for (const FString& Directory : Directories)
		{
			const FString CleanDirectory = Directory.TrimStartAndEnd().TrimQuotes();
			if (!CleanDirectory.IsEmpty())
			{
				AddExecutableCandidates(FPaths::Combine(CleanDirectory, Trimmed), Candidates);
			}
		}
	}

	for (const FString& Candidate : Candidates)
	{
		if (IsExecutableFile(Candidate))
		{
			OutPath = FPaths::ConvertRelativePathToFull(Candidate);
			return true;
		}
	}
	return false;
}

bool ResolveFfmpegExecutable(FString& OutPath, FString& OutError)
{
	const FString Configured = FfmpegPathSetting.Get();
	if (ResolveExecutable(Configured, OutPath))
	{
		return true;
	}
	OutError = FString::Printf(TEXT("ffmpeg was not found: r.MediaToolsetVideo.FfmpegPath is '%s', which is neither an existing file nor a program on PATH."), *Configured);
	return false;
}

bool ResolveFfprobeExecutable(FString& OutPath, FString& OutError)
{
	FString FfmpegPath;
	FString FfmpegError;
	if (ResolveFfmpegExecutable(FfmpegPath, FfmpegError))
	{
		TArray<FString> Candidates;
		AddExecutableCandidates(FPaths::Combine(FPaths::GetPath(FfmpegPath), TEXT("ffprobe")), Candidates);
		for (const FString& Candidate : Candidates)
		{
			if (IsExecutableFile(Candidate))
			{
				OutPath = Candidate;
				return true;
			}
		}
	}
	if (ResolveExecutable(TEXT("ffprobe"), OutPath))
	{
		return true;
	}
	OutError = TEXT("ffprobe was not found next to ffmpeg or on PATH.");
	return false;
}

FString MakeFfmpegFileUrl(const FString& FilesystemPath)
{
	return TEXT("file:") + FPaths::ConvertRelativePathToFull(FilesystemPath);
}

FFileStatData FFfmpegProbeCache::StatExecutable(const FString& ExecutablePath)
{
	return IFileManager::Get().GetStatData(*ExecutablePath);
}

TOptional<FFfmpegProbeCache::FOutcome> FFfmpegProbeCache::Find(const FString& ExecutablePath, const FFileStatData& Stat)
{
	FScopeLock ScopeLock(&Lock);
	const FEntry* Entry = Entries.Find(ExecutablePath);
	if (!Entry || !Stat.bIsValid || !Entry->Stat.bIsValid || Entry->Stat.FileSize != Stat.FileSize || Entry->Stat.ModificationTime != Stat.ModificationTime)
	{
		return {};
	}
	return Entry->Outcome;
}

void FFfmpegProbeCache::Add(const FString& ExecutablePath, const FFileStatData& Stat, const FOutcome& Outcome)
{
	FfmpegProbeCount.fetch_add(1);
	FScopeLock ScopeLock(&Lock);
	Entries.Add(ExecutablePath, FEntry{ Stat, Outcome });
}

#if WITH_DEV_AUTOMATION_TESTS
int32 GetProbeCountForTesting()
{
	return FfmpegProbeCount.load();
}
#endif

bool CanLaunchFfmpegTool(const FString& ExecutablePath, FString& OutError)
{
	static FFfmpegProbeCache Cache;
	const FFileStatData Stat = FFfmpegProbeCache::StatExecutable(ExecutablePath);
	if (const TOptional<FFfmpegProbeCache::FOutcome> Cached = Cache.Find(ExecutablePath, Stat))
	{
		OutError = Cached->bSucceeded ? FString() : Cached->Value;
		return Cached->bSucceeded;
	}
	const FString Arguments[] = { TEXT("-hide_banner"), TEXT("-version") };
	TArray<uint8> StdOut;
	FString StdErr;
	int32 ReturnCode = 0;
	FFfmpegProbeCache::FOutcome Outcome;
	if (!RunProcess(ExecutablePath, Arguments, ToolCheckTimeoutSeconds, StdOut, StdErr, ReturnCode, Outcome.Value))
	{
		Outcome.bSucceeded = false;
	}
	else if (ReturnCode != 0)
	{
		Outcome.Value = FString::Printf(TEXT("%s -version failed with exit code %d: %s"), *ExecutablePath, ReturnCode, *StdErr);
	}
	else
	{
		Outcome.bSucceeded = true;
	}
	Cache.Add(ExecutablePath, Stat, Outcome);
	OutError = Outcome.bSucceeded ? FString() : Outcome.Value;
	return Outcome.bSucceeded;
}

FFfmpegProcess::~FFfmpegProcess()
{
	Kill();
	StopWatchdog();
	ClosePipes();
	if (ProcessHandle.IsValid())
	{
		FPlatformProcess::CloseProc(ProcessHandle);
	}
#if PLATFORM_WINDOWS
	if (WritingThread)
	{
		::CloseHandle(WritingThread);
	}
#endif
}

bool FFfmpegProcess::Launch(const FString& ExecutablePath, TConstArrayView<FString> Arguments, FString& OutError)
{
	if (ProcessHandle.IsValid())
	{
		OutError = TEXT("This process has already been launched.");
		return false;
	}

	FString Parameters;
	for (const FString& Argument : Arguments)
	{
		FString Quoted;
		FString Reason;
		if (!QuoteFfmpegArgument(Argument, Quoted, Reason))
		{
			OutError = FString::Printf(TEXT("Cannot pass '%s' to %s: %s."), *Argument, *FPaths::GetCleanFilename(ExecutablePath), *Reason);
			return false;
		}
		if (!Parameters.IsEmpty())
		{
			Parameters += TEXT(' ');
		}
		Parameters += Quoted;
	}

	// The child's ends are inheritable and ours are not, which only matters on Windows; see MarkFfmpegPipeCloseOnExec.
	void* StdInRead = nullptr;
	void* StdOutWrite = nullptr;
	void* StdErrWrite = nullptr;
	const bool bPipesCreated = FPlatformProcess::CreatePipe(StdInRead, StdInWrite, true)
		&& FPlatformProcess::CreatePipe(StdOutRead, StdOutWrite, false)
		&& FPlatformProcess::CreatePipe(StdErrRead, StdErrWrite, false);
	if (bPipesCreated)
	{
#if PLATFORM_UNIX
		for (void* Pipe : { StdInRead, StdInWrite, StdOutRead, StdOutWrite, StdErrRead, StdErrWrite })
		{
			MarkFfmpegPipeCloseOnExec(Pipe);
		}
#endif
		// Detached and really hidden, so Windows opens no console window for a console program.
		ProcessHandle = FPlatformProcess::CreateProc(*ExecutablePath, *Parameters, true, true, true, &ProcessId, 0, nullptr, StdOutWrite, StdInRead, StdErrWrite);
	}

#if WITH_DEV_AUTOMATION_TESTS
	if (ChildStdInReadHandlerForTesting && ProcessHandle.IsValid())
	{
		ChildStdInReadHandlerForTesting(StdInRead);
		StdInRead = nullptr;
	}
#endif
	// The child holds its own copies now. Ours would keep each pipe open after the child exits, so reads
	// would never reach end of file and writes would never see the pipe break.
	FPlatformProcess::ClosePipe(StdInRead, nullptr);
	FPlatformProcess::ClosePipe(nullptr, StdOutWrite);
	FPlatformProcess::ClosePipe(nullptr, StdErrWrite);

	if (!ProcessHandle.IsValid())
	{
		ClosePipes();
		ProcessId = 0;
		OutError = bPipesCreated
			? FString::Printf(TEXT("Could not start %s."), *ExecutablePath)
			: FString::Printf(TEXT("Could not create the pipes to start %s."), *ExecutablePath);
		return false;
	}
	return true;
}

void FFfmpegProcess::ClosePipes()
{
	FPlatformProcess::ClosePipe(nullptr, StdInWrite);
	FPlatformProcess::ClosePipe(StdOutRead, nullptr);
	FPlatformProcess::ClosePipe(StdErrRead, nullptr);
	StdInWrite = nullptr;
	StdOutRead = nullptr;
	StdErrRead = nullptr;
}

bool FFfmpegProcess::WriteStdIn(TConstArrayView<uint8> Data, FString& OutError)
{
	if (!StdInWrite)
	{
		OutError = TEXT("The process's input is closed.");
		return false;
	}
	// Whatever the stall timeout, since on Windows the watchdog is also what finishes an abort.
	StartWatchdog();
	const auto DescribeFailure = [this]()
	{
		FScopeLock Lock(&WatchdogLock);
		if (bAbortRequested)
		{
			return FString(AbandonedWriteError);
		}
		return bKilledByWatchdog
			? FString::Printf(TEXT("The process accepted no input for %.0f seconds and was stopped."), StallTimeoutSeconds)
			: FString(TEXT("The process stopped reading its input."));
	};
	int32 Offset = 0;
	while (Offset < Data.Num())
	{
		DrainStdErr();
		const int32 ChunkBytes = FMath::Min(StdInChunkBytes, Data.Num() - Offset);
		int32 BytesWritten = 0;
		bool bAborted = false;
		{
			FScopeLock Lock(&WatchdogLock);
			bAborted = bAbortRequested;
			if (!bAborted)
			{
#if PLATFORM_WINDOWS
				RememberWritingThread();
#endif
				WriteStartedSeconds = FPlatformTime::Seconds();
			}
		}
		if (bAborted)
		{
			OutError = AbandonedWriteError;
			return false;
		}
		const bool bWritten = FPlatformProcess::WritePipe(StdInWrite, Data.GetData() + Offset, ChunkBytes, &BytesWritten);
		{
			FScopeLock Lock(&WatchdogLock);
			WriteStartedSeconds = 0.0;
		}
		// Unix reports a short write, as after a signal, as a failure carrying the count that did go through.
		if (BytesWritten <= 0 || BytesWritten > ChunkBytes)
		{
			OutError = DescribeFailure();
			return false;
		}
		Offset += BytesWritten;
		if (!bWritten && BytesWritten == ChunkBytes)
		{
			OutError = DescribeFailure();
			return false;
		}
	}
	return true;
}

void FFfmpegProcess::CloseStdIn()
{
	StopWatchdog();
	FPlatformProcess::ClosePipe(nullptr, StdInWrite);
	StdInWrite = nullptr;
}

bool FFfmpegProcess::ReadStdOut(TArrayView<uint8> OutData, double TimeoutSeconds, TFunctionRef<bool()> ShouldAbort, bool& bOutAborted, FString& OutError)
{
	bOutAborted = false;
	int32 Filled = 0;
	const auto Consume = [&OutData, &Filled, this](TArray<uint8>& Bytes)
	{
		const int32 Taken = FMath::Min(Bytes.Num(), OutData.Num() - Filled);
		FMemory::Memcpy(OutData.GetData() + Filled, Bytes.GetData(), Taken);
		Filled += Taken;
		PendingStdOut.Append(Bytes.GetData() + Taken, Bytes.Num() - Taken);
	};

	if (!PendingStdOut.IsEmpty())
	{
		TArray<uint8> Pending = MoveTemp(PendingStdOut);
		PendingStdOut.Reset();
		Consume(Pending);
	}

	const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
	TArray<uint8> Chunk;
	while (Filled < OutData.Num())
	{
		// Before every read, not only when one comes back empty, so an abandoned request never waits on output.
		if (ShouldAbort())
		{
			bOutAborted = true;
			Kill();
			OutError = TEXT("Stopped because the caller abandoned the request.");
			return false;
		}
		if (StdOutRead && FPlatformProcess::ReadPipeToArray(StdOutRead, Chunk) && !Chunk.IsEmpty())
		{
			Consume(Chunk);
			continue;
		}
		DrainStdErr();
		if (!IsRunning())
		{
			// The child can write its last bytes between the read above and its exit.
			if (StdOutRead && FPlatformProcess::ReadPipeToArray(StdOutRead, Chunk) && !Chunk.IsEmpty())
			{
				Consume(Chunk);
				continue;
			}
			OutError = FString::Printf(TEXT("The process exited with code %d after writing %d of %d bytes."), ExitCode, Filled, OutData.Num());
			return false;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			Kill();
			OutError = FString::Printf(TEXT("Timed out after %.0f seconds with %d of %d bytes read."), TimeoutSeconds, Filled, OutData.Num());
			return false;
		}
		FPlatformProcess::Sleep(0.001f);
	}
	return true;
}

bool FFfmpegProcess::DrainStdOut()
{
	TArray<uint8> Chunk;
	if (StdOutRead && FPlatformProcess::ReadPipeToArray(StdOutRead, Chunk) && !Chunk.IsEmpty())
	{
		CapturedStdOut.Append(Chunk);
		return true;
	}
	return false;
}

void FFfmpegProcess::DrainStdErr()
{
	TArray<uint8> Chunk;
	while (StdErrRead && FPlatformProcess::ReadPipeToArray(StdErrRead, Chunk) && !Chunk.IsEmpty())
	{
		CapturedStdErr.Append(Chunk);
	}
}

bool FFfmpegProcess::IsRunning()
{
	if (bExited || !ProcessHandle.IsValid())
	{
		return false;
	}
	// Held across the check, which reaps an exited child on Unix, so Abort and the watchdog see bExited before the
	// process id can be reused.
	FScopeLock Lock(&WatchdogLock);
	if (FPlatformProcess::IsProcRunning(ProcessHandle))
	{
		return true;
	}
	bExited = true;
	if (!FPlatformProcess::GetProcReturnCode(ProcessHandle, &ExitCode))
	{
		ExitCode = -1;
	}
	return false;
}

bool FFfmpegProcess::WaitForExit(double TimeoutSeconds, int32& OutReturnCode)
{
	const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
	while (IsRunning())
	{
		const bool bReadAny = DrainStdOut();
		DrainStdErr();
		if (FPlatformTime::Seconds() > Deadline)
		{
			return false;
		}
		if (!bReadAny)
		{
			FPlatformProcess::Sleep(0.001f);
		}
	}
	while (DrainStdOut())
	{
	}
	DrainStdErr();
	OutReturnCode = ExitCode;
	return true;
}

void FFfmpegProcess::Kill()
{
	StopWatchdog();
	if (!IsRunning())
	{
		return;
	}

	// What the child wrote since the last drain explains why it is being killed.
	DrainStdErr();
	// Closed first, so a child blocked on one of these pipes leaves that call even before it is killed.
	ClosePipes();
	{
		FScopeLock Lock(&WatchdogLock);
		ForceKillChild();
		// Before the wait below reaps the child, so nothing signals its process id afterwards.
		bExited = true;
	}
	FPlatformProcess::WaitForProc(ProcessHandle);
}

void FFfmpegProcess::Abort()
{
	FScopeLock Lock(&WatchdogLock);
	bAbortRequested = true;
	if (ProcessHandle.IsValid() && !bExited)
	{
		ForceKillChild();
	}
	CancelWriteInFlight();
	if (WatchdogWakeEvent)
	{
		WatchdogWakeEvent->Trigger();
	}
}

void FFfmpegProcess::CancelWriteInFlight()
{
#if PLATFORM_WINDOWS
	// Fails harmlessly when the thread has not entered the write yet; the watchdog retries until the write ends.
	if (WriteStartedSeconds > 0.0 && WritingThread)
	{
		::CancelSynchronousIo(WritingThread);
	}
#endif
}

#if PLATFORM_WINDOWS
void FFfmpegProcess::RememberWritingThread()
{
	const uint32 ThreadId = ::GetCurrentThreadId();
	// Not retried for the same thread after a failure, which would log once per chunk.
	if (WritingThreadId == ThreadId)
	{
		return;
	}
	if (WritingThread)
	{
		::CloseHandle(WritingThread);
	}
	WritingThread = ::OpenThread(THREAD_TERMINATE, 0, ThreadId);
	WritingThreadId = ThreadId;
	if (!WritingThread)
	{
		UE_LOGF(LogMediaToolsetVideo, Warning, "Could not open the writing thread for cancellation (error %u), so an abort cannot cancel a write blocked on a pipe another process holds open.", static_cast<uint32>(::GetLastError()));
	}
}
#endif

void FFfmpegProcess::ForceKillChild()
{
#if PLATFORM_UNIX || PLATFORM_MAC
	// TerminateProc sends SIGTERM there, which ffmpeg answers by finishing its output first.
	::kill(static_cast<pid_t>(ProcessId), SIGKILL);
#else
	FPlatformProcess::TerminateProc(ProcessHandle, false);
#endif
}

void FFfmpegProcess::StartWatchdog()
{
	if (WatchdogWakeEvent)
	{
		return;
	}
	FEvent* WakeEvent = FPlatformProcess::GetSynchEventFromPool(false);
	{
		FScopeLock Lock(&WatchdogLock);
		WatchdogWakeEvent = WakeEvent;
		bWatchdogStopping = false;
	}
	Watchdog = Async(EAsyncExecution::Thread, [this]()
	{
		RunWatchdog();
	});
}

void FFfmpegProcess::StopWatchdog()
{
	if (!WatchdogWakeEvent)
	{
		return;
	}
	{
		FScopeLock Lock(&WatchdogLock);
		bWatchdogStopping = true;
	}
	WatchdogWakeEvent->Trigger();
	Watchdog.Wait();
	Watchdog = TFuture<void>();
	FEvent* WakeEvent = nullptr;
	{
		// Cleared under the lock, so an Abort on another thread never triggers an event already back in the pool.
		FScopeLock Lock(&WatchdogLock);
		WakeEvent = WatchdogWakeEvent;
		WatchdogWakeEvent = nullptr;
	}
	FPlatformProcess::ReturnSynchEventToPool(WakeEvent);
}

void FFfmpegProcess::RunWatchdog()
{
	const uint32 PollMilliseconds = StallTimeoutSeconds > 0.0
		? static_cast<uint32>(FMath::Clamp(StallTimeoutSeconds * 250.0, 50.0, 1000.0))
		: 1000;
	bool bAborting = false;
	for (;;)
	{
		WatchdogWakeEvent->Wait(bAborting ? AbortRetryMilliseconds : PollMilliseconds);
		FScopeLock Lock(&WatchdogLock);
		if (bWatchdogStopping)
		{
			return;
		}
		// Killing ffmpeg does not end a write whose pipe another process also holds, so after a stall kill the
		// write is cancelled until it ends, as after an abort.
		bAborting = bAbortRequested || bKilledByWatchdog;
		if (bAborting)
		{
			CancelWriteInFlight();
			continue;
		}
		if (StallTimeoutSeconds > 0.0 && !bKilledByWatchdog && !bExited && WriteStartedSeconds > 0.0
			&& FPlatformTime::Seconds() - WriteStartedSeconds > StallTimeoutSeconds)
		{
			bKilledByWatchdog = true;
			ForceKillChild();
		}
	}
}

FString FFfmpegProcess::GetStdErrText()
{
	DrainStdErr();
	return ProcessOutputToString(CapturedStdErr).TrimStartAndEnd();
}

bool RunProcess(const FString& ExecutablePath, TConstArrayView<FString> Arguments, double TimeoutSeconds,
	TArray<uint8>& OutStdOut, FString& OutStdErr, int32& OutReturnCode, FString& OutError)
{
	FFfmpegProcess Process;
	if (!Process.Launch(ExecutablePath, Arguments, OutError))
	{
		return false;
	}
	Process.CloseStdIn();
	if (!Process.WaitForExit(TimeoutSeconds, OutReturnCode))
	{
		Process.Kill();
		OutError = FString::Printf(TEXT("%s did not finish within %.0f seconds."), *FPaths::GetCleanFilename(ExecutablePath), TimeoutSeconds);
		return false;
	}
	OutStdOut = Process.GetCapturedStdOut();
	OutStdErr = Process.GetStdErrText();
	return true;
}

FString ProcessOutputToString(TConstArrayView<uint8> Bytes)
{
	return FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
}

} // namespace UE::MediaToolsetVideo::Ffmpeg

#endif // PLATFORM_DESKTOP
