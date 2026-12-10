// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/InteractiveProcess.h"

#include <atomic>

#include "Async/Mutex.h"
#include "Async/UniqueLock.h"
#include "HAL/Event.h"
#include "HAL/PlatformTime.h"
#include "HAL/RunnableThread.h"
#include "HAL/Thread.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/InteractiveProcessOutputQueue.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#if PLATFORM_UNIX || PLATFORM_MAC
#include <errno.h>
#include <fcntl.h>
#endif

#if PLATFORM_UNIX
#include <pthread.h>
#include <signal.h>
#endif

#if PLATFORM_MAC
#include <objc/message.h>
#include <objc/runtime.h>
#endif

DEFINE_LOG_CATEGORY(LogInteractiveProcess);

namespace UE::Private::InteractiveProcess
{
	constexpr float IdleSleepInSeconds = 0.005f;

	// A descendant can keep writing after the process exits. Limit the final reads so that
	// descendant cannot delay the exit report indefinitely.
	constexpr int32 MaxBytesAfterExit = 16 * 1024 * 1024;

	constexpr int32 MaxErrorLineBytes = 4 * 1024;

	constexpr int32 MaxOutputLineBytes = 1024 * 1024;

#if PLATFORM_UNIX
	// How long a canceled process has to act on SIGTERM before it gets SIGKILL.
	constexpr double SecondsBeforeKill = 1.0;
#endif

	std::atomic<uint32> NextThreadIndex = 0;

#if PLATFORM_UNIX || PLATFORM_MAC
	int GetPipeDescriptor(void* Pipe)
	{
#if PLATFORM_MAC
		// The pipe is an NSFileHandle. Sending the message through the runtime keeps Cocoa out of
		// this file, because remote build workers compile it without the Cocoa framework.
		using FFileDescriptorMessage = int (*)(void*, SEL);
		return reinterpret_cast<FFileDescriptorMessage>(&objc_msgSend)(
			Pipe, sel_registerName("fileDescriptor"));
#else
		return static_cast<FPipeHandle*>(Pipe)->GetHandle();
#endif
	}
#endif

	// On Unix, prevent later children from inheriting pipe ends that would delay EOF. The process
	// gets separate copies through its standard handles. Windows supplies an explicit handle list,
	// and Mac uses POSIX_SPAWN_CLOEXEC_DEFAULT.
	void KeepFromLaterChildren(void* Pipe)
	{
#if PLATFORM_UNIX
		if (Pipe != nullptr)
		{
			(void)fcntl(GetPipeDescriptor(Pipe), F_SETFD, FD_CLOEXEC);
		}
#endif
	}

#if PLATFORM_WINDOWS
	// Job membership identifies processes without relying on reusable parent process IDs. Closing
	// the last job handle terminates its members, including when this process crashes.
	// Descendants started before assignment or with CREATE_BREAKAWAY_FROM_JOB can escape.
	HANDLE CreateJob(FProcHandle& Process)
	{
		HANDLE Job = ::CreateJobObjectW(nullptr, nullptr);
		if (Job == nullptr)
		{
			return nullptr;
		}
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = {};
		// Allow descendants that explicitly request CREATE_BREAKAWAY_FROM_JOB to start.
		Limits.BasicLimitInformation.LimitFlags =
			JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
		if (!::SetInformationJobObject(
				Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) ||
			!::AssignProcessToJobObject(Job, Process.Get()))
		{
			::CloseHandle(Job);
			return nullptr;
		}
		return Job;
	}
#endif

	FString DecodeLine(TConstArrayView<uint8> Bytes)
	{
		if (!Bytes.IsEmpty() && Bytes.Last() == '\r')
		{
			Bytes.LeftChopInline(1);
		}
		return FString::ConstructFromPtrSize(
			reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
	}

#if PLATFORM_WINDOWS
	// Return how many bytes at the end of a line start a UTF-8 character without finishing it.
	int32 NumBytesOfUnfinishedCharacter(TConstArrayView<uint8> Bytes)
	{
		// A character has one lead byte, then at most three continuation bytes.
		for (int32 NumBytes = 1; NumBytes <= 3 && NumBytes <= Bytes.Num(); ++NumBytes)
		{
			const uint8 Byte = Bytes[Bytes.Num() - NumBytes];
			if ((Byte & 0xC0) != 0x80)
			{
				const int32 NumBytesInCharacter = Byte >= 0xF0 ? 4 : Byte >= 0xE0 ? 3 : Byte >= 0xC0 ? 2 : 1;
				return NumBytes < NumBytesInCharacter ? NumBytes : 0;
			}
		}
		return 0;
	}

	// Return whether a standard error line is UTF-8. The length limit can cut the last character
	// of a line, so the bytes of an unfinished character at the end of such a line do not count.
	// Those bytes can also be OEM characters, and reading them as UTF-8 loses only them.
	bool IsUtf8ErrorLine(TConstArrayView<uint8> Bytes)
	{
		if (Bytes.Num() == MaxErrorLineBytes)
		{
			Bytes.LeftChopInline(NumBytesOfUnfinishedCharacter(Bytes));
		}
		return Bytes.IsEmpty() ||
			::MultiByteToWideChar(
				CP_UTF8, MB_ERR_INVALID_CHARS,
				reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num(), nullptr, 0) > 0;
	}
#endif

	// Decode a standard error line. cmd.exe writes its own messages to a pipe in the code page
	// of its console. The child of a process that has no console gets a new console, which uses
	// the OEM code page. So on Windows a line with any invalid UTF-8 is read in that code page.
	FString DecodeErrorLine(TConstArrayView<uint8> Bytes)
	{
#if PLATFORM_WINDOWS
		if (!IsUtf8ErrorLine(Bytes))
		{
			const char* Data = reinterpret_cast<const char*>(Bytes.GetData());
			TArray<WIDECHAR> Characters;
			Characters.SetNumUninitialized(::MultiByteToWideChar(CP_OEMCP, 0, Data, Bytes.Num(), nullptr, 0));
			const int32 NumCharacters = ::MultiByteToWideChar(
				CP_OEMCP, 0, Data, Bytes.Num(), Characters.GetData(), Characters.Num());
			FString Line = FString::ConstructFromPtrSize(Characters.GetData(), NumCharacters);
			Line.RemoveFromEnd(TEXT("\r"));
			return Line;
		}
#endif
		return DecodeLine(Bytes);
	}

	// FGenericPlatformProcess::ClosePipe logs a fatal error, even for null handles. Without this
	// check, MSVC finds no path through ~FInteractiveProcess that returns on a platform without
	// pipes, and raises C4722.
	void ClosePipeIfOpen(void* ReadPipe, void* WritePipe)
	{
		if (ReadPipe != nullptr || WritePipe != nullptr)
		{
			FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
		}
	}
}

void UE::Private::FInteractiveProcessOutputQueue::Append(TConstArrayView<uint8> Bytes)
{
	UE::TUniqueLock Lock(Mutex);
	QueuedBytes.Append(Bytes.GetData(), Bytes.Num());
}

bool UE::Private::FInteractiveProcessOutputQueue::HasRoom()
{
	UE::TUniqueLock Lock(Mutex);
	return QueuedBytes.Num() - NumReadBytes < MaxQueuedBytes;
}

void UE::Private::FInteractiveProcessOutputQueue::RecordExit(int32 ReturnCode)
{
	UE::TUniqueLock Lock(Mutex);
	ExitCode = ReturnCode;
}

TOptional<int32> UE::Private::FInteractiveProcessOutputQueue::Read(int32 MaxBytes, TArray<uint8>& OutBytes)
{
	UE::TUniqueLock Lock(Mutex);
	const int32 NumBytes = FMath::Clamp(MaxBytes, 0, QueuedBytes.Num() - NumReadBytes);
	OutBytes.Append(QueuedBytes.GetData() + NumReadBytes, NumBytes);
	NumReadBytes += NumBytes;
	// Release the capacity that a burst of output left behind.
	if (NumReadBytes == QueuedBytes.Num())
	{
		QueuedBytes.Empty();
		NumReadBytes = 0;
	}
	// Compact after consuming most of the array to amortize copying across reads.
	else if (NumReadBytes > QueuedBytes.Num() / 2)
	{
		QueuedBytes.RemoveAt(0, NumReadBytes, EAllowShrinking::No);
		NumReadBytes = 0;
	}
	if (NumReadBytes < QueuedBytes.Num())
	{
		return {};
	}
	return ExitCode;
}

struct FInteractiveProcess::FImpl
{
	explicit FImpl(int32 MaxQueuedOutputBytes)
		: Output(MaxQueuedOutputBytes)
	{
	}

	void* OutputReadPipe = nullptr;
	void* OutputWritePipeChild = nullptr;
	void* InputWritePipe = nullptr;
	void* InputReadPipeChild = nullptr;
	// Created only when OnErrorLine is set.
	void* ErrorReadPipe = nullptr;
	void* ErrorWritePipeChild = nullptr;

	void* Job = nullptr;

	FThread WriterThread;

	UE::Private::FInteractiveProcessOutputQueue Output;

	// PendingWritesMutex guards the queue and the count of unsent bytes in the writer's payload.
	UE::FMutex PendingWritesMutex;
	TArray<uint8> PendingWrites;
	int32 NumBytesBeingWritten = 0;
	// Wakes the writer for new bytes and for the end of the process.
	FEventRef WritesPending;

	// Reader thread only.
	TArray<uint8> PartialOutputLine;
	TArray<uint8> PartialErrorLine;

	// Cancel() and the reader clear this flag to stop both I/O loops.
	std::atomic<bool> bRunning = false;
	// Set when the process stops accepting input, or has ended.
	std::atomic<bool> bInputClosed = false;
	// Cancel() sets this flag to stop the final reads and the wait for queue space.
	std::atomic<bool> bCanceled = false;
	std::atomic<bool> bWriterFinished = false;
	std::atomic<bool> bLaunched = false;
	// Set once the reader has finished with the process, before it calls the delegates.
	std::atomic<bool> bReaderFinished = false;
	// CancelSynchronousIo requires a Windows thread handle with THREAD_TERMINATE access.
	std::atomic<void*> WriterThreadHandle = nullptr;

	// Serializes exit detection and termination to prevent Cancel() from targeting a reused PID.
	UE::FMutex ProcessMutex;
	bool bExited = false;

	void CloseChildPipes()
	{
		UE::Private::InteractiveProcess::ClosePipeIfOpen(nullptr, OutputWritePipeChild);
		UE::Private::InteractiveProcess::ClosePipeIfOpen(InputReadPipeChild, nullptr);
		UE::Private::InteractiveProcess::ClosePipeIfOpen(nullptr, ErrorWritePipeChild);
		OutputWritePipeChild = nullptr;
		InputReadPipeChild = nullptr;
		ErrorWritePipeChild = nullptr;
	}

	void ClosePipes()
	{
		CloseChildPipes();
		UE::Private::InteractiveProcess::ClosePipeIfOpen(OutputReadPipe, InputWritePipe);
		UE::Private::InteractiveProcess::ClosePipeIfOpen(ErrorReadPipe, nullptr);
		OutputReadPipe = nullptr;
		InputWritePipe = nullptr;
		ErrorReadPipe = nullptr;
	}
};

const int32 FInteractiveProcess::MaxPendingWriteBytes = 16 * 1024 * 1024;

FInteractiveProcess::FInteractiveProcess(const FString& InURL, const FString& InParams, bool InHidden, bool LongTime)
	: FInteractiveProcess(InURL, InParams, FString(), InHidden, LongTime)
{
}

FInteractiveProcess::FInteractiveProcess(const FString& InURL, const FString& InParams, const FString& InWorkingDir, bool InHidden, bool LongTime)
	: FInteractiveProcess(InURL, InParams, FInteractiveProcessSettings{ .WorkingDirectory = InWorkingDir, .bHidden = InHidden })
{
}

FInteractiveProcess::FInteractiveProcess(const FString& InURL, const FString& InParams, const FInteractiveProcessSettings& InSettings)
	: URL(InURL)
	, Params(InParams)
	, Settings(InSettings)
	, StartTime(0)
	, EndTime(0)
	, Impl(MakePimpl<FImpl>(InSettings.MaxQueuedOutputBytes))
{
}

FInteractiveProcess::~FInteractiveProcess()
{
	Cancel(false);
	if (Thread != nullptr)
	{
		Thread->WaitForCompletion();
		delete Thread;
		Thread = nullptr;
	}
#if PLATFORM_WINDOWS
	// A descendant outside the job, or one the tree kill missed, can keep the input pipe open
	// without reading it, so ending the process does not release a blocked write. Cancel the
	// write until the writer ends.
	while (Impl->WriterThread.IsJoinable() && !Impl->bWriterFinished)
	{
		if (void* Handle = Impl->WriterThreadHandle.load())
		{
			(void)::CancelSynchronousIo(Handle);
		}
		FPlatformProcess::Sleep(UE::Private::InteractiveProcess::IdleSleepInSeconds);
	}
#endif
	// Cancel() must run before joining a writer blocked on the process's input pipe.
	if (Impl->WriterThread.IsJoinable())
	{
		Impl->WriterThread.Join();
	}
#if PLATFORM_WINDOWS
	if (void* Handle = Impl->WriterThreadHandle.exchange(nullptr))
	{
		(void)::CloseHandle(Handle);
	}
#endif
	if (ProcessHandle.IsValid())
	{
		FPlatformProcess::CloseProc(ProcessHandle);
	}
#if PLATFORM_WINDOWS
	if (Impl->Job != nullptr)
	{
		::CloseHandle(Impl->Job);
		Impl->Job = nullptr;
	}
#endif
	Impl->ClosePipes();
}

FTimespan FInteractiveProcess::GetDuration() const
{
	if (IsRunning() == true)
	{
		return (FDateTime::UtcNow() - StartTime);
	}

	return (EndTime - StartTime);
}

bool FInteractiveProcess::IsRunning() const
{
	return Impl->bLaunched && !Impl->bReaderFinished;
}

bool FInteractiveProcess::Launch()
{
	using namespace UE::Private::InteractiveProcess;

	if (!FPlatformProcess::SupportsMultithreading())
	{
		UE_LOGF(LogInteractiveProcess, Error, "An interactive process needs threads, which are unavailable.");
		return false;
	}
	if (Impl->bLaunched || Impl->bCanceled)
	{
		UE_LOGF(LogInteractiveProcess, Warning, "The process was already launched or canceled");
		return false;
	}
	if (URL.IsEmpty())
	{
		UE_LOGF(LogInteractiveProcess, Error, "There is no program to run.");
		return false;
	}
	// Windows asserts on a quoted program name, and a path copied from Explorer has quotes.
	if (URL.Contains(TEXT("\"")))
	{
		UE_LOGF(LogInteractiveProcess, Error, "The program's path has quotes in it. Name the program without them, even when its path has spaces.");
		return false;
	}

	if (!FPlatformProcess::CreatePipe(Impl->OutputReadPipe, Impl->OutputWritePipeChild) ||
		// bWritePipeLocal prevents the process from inheriting a write end that would delay EOF.
		!FPlatformProcess::CreatePipe(Impl->InputReadPipeChild, Impl->InputWritePipe, true /* bWritePipeLocal */) ||
		(Settings.OnErrorLine && !FPlatformProcess::CreatePipe(Impl->ErrorReadPipe, Impl->ErrorWritePipeChild)))
	{
		UE_LOGF(LogInteractiveProcess, Error, "Failed to create pipes for the process");
		Impl->ClosePipes();
		return false;
	}
	for (void* Pipe : { Impl->OutputReadPipe, Impl->OutputWritePipeChild, Impl->InputReadPipeChild,
			Impl->InputWritePipe, Impl->ErrorReadPipe, Impl->ErrorWritePipeChild })
	{
		KeepFromLaterChildren(Pipe);
	}
#if PLATFORM_UNIX || PLATFORM_MAC
	// Non-blocking writes let the writer observe cancellation even if a descendant keeps stdin open.
	const int InputDescriptor = GetPipeDescriptor(Impl->InputWritePipe);
	(void)fcntl(InputDescriptor, F_SETFL, fcntl(InputDescriptor, F_GETFL) | O_NONBLOCK);
#endif

	{
		UE::TUniqueLock Lock(Impl->ProcessMutex);
		ProcessHandle = FPlatformProcess::CreateProc(*URL, *Params, false, Settings.bHidden, Settings.bHidden, nullptr, 0,
			Settings.WorkingDirectory.IsEmpty() ? nullptr : *Settings.WorkingDirectory,
			Impl->OutputWritePipeChild, Impl->InputReadPipeChild,
			Settings.OnErrorLine ? Impl->ErrorWritePipeChild : Impl->OutputWritePipeChild);
	}
	// Retaining the child's pipe ends would prevent EOF and broken-pipe detection.
	Impl->CloseChildPipes();
	if (!ProcessHandle.IsValid())
	{
#if PLATFORM_WINDOWS
		// Windows searches for bare commands as .exe files. npm launchers use .cmd files.
		const TCHAR* Hint = TEXT(" A .cmd or .bat script has to be named by its full path, extension included.");
#else
		const TCHAR* Hint = TEXT("");
#endif
		UE_LOGF(LogInteractiveProcess, Error, "Could not start \"%ls\".%ls", *URL, Hint);
		Impl->ClosePipes();
		return false;
	}
#if PLATFORM_WINDOWS
	if (Settings.bEndDescendantsWithOwner)
	{
		Impl->Job = CreateJob(ProcessHandle);
		if (Impl->Job == nullptr)
		{
			UE_LOGF(LogInteractiveProcess, Warning, "Could not put \"%ls\" in a job, so canceling it uses the process tree kill instead. Windows error %u.", *URL, ::GetLastError());
		}
	}
#endif

	StartTime = FDateTime::UtcNow();
	Impl->bRunning = true;
	Impl->bLaunched = true;
	const uint32 ThreadIndex = NextThreadIndex++;
	Impl->WriterThread = FThread(*FString::Printf(TEXT("FInteractiveProcess %u Writer"), ThreadIndex), [this]() -> void
	{
		RunWriter();
		Impl->bWriterFinished = true;
	});
	Thread = FRunnableThread::Create(this, *FString::Printf(TEXT("FInteractiveProcess %u"), ThreadIndex));
	if (Thread == nullptr)
	{
		UE_LOGF(LogInteractiveProcess, Error, "Failed to create process thread!");
		Cancel(true);
		WaitForCanceledProcess();
		Impl->bReaderFinished = true;
		return false;
	}

	UE_LOGF(LogInteractiveProcess, Verbose, "Started \"%ls\"", *URL);
	return true;
}

void FInteractiveProcess::SendWhenReady(const FString& Message)
{
	FTCHARToUTF8 Converted(*Message, Message.Len());
	TArray<uint8> Data(reinterpret_cast<const uint8*>(Converted.Get()), Converted.Length());
	Data.Add('\n');
	Write(Data);
}

void FInteractiveProcess::SendWhenReady(const TArray<uint8>& Data)
{
	Write(Data);
}

bool FInteractiveProcess::Write(TConstArrayView<uint8> Data)
{
	if (Impl->bCanceled || Impl->bInputClosed)
	{
		return false;
	}
	int32 NumPendingBytes = 0;
	bool bQueued = false;
	{
		UE::TUniqueLock Lock(Impl->PendingWritesMutex);
		NumPendingBytes = Impl->PendingWrites.Num() + Impl->NumBytesBeingWritten;
		if (Data.Num() <= MaxPendingWriteBytes - NumPendingBytes)
		{
			Impl->PendingWrites.Append(Data.GetData(), Data.Num());
			bQueued = true;
		}
	}
	if (bQueued)
	{
		Impl->WritesPending->Trigger();
		return true;
	}

	UE_LOGF(LogInteractiveProcess, Error, "Canceling a process, because %d more bytes of input would pass the limit of %d bytes waiting for it. %d bytes were already waiting.",
		Data.Num(), MaxPendingWriteBytes, NumPendingBytes);
	Cancel(true);
	return false;
}

TOptional<int32> FInteractiveProcess::ReadOutput(int32 MaxBytes, TArray<uint8>& OutBytes)
{
	return Impl->Output.Read(MaxBytes, OutBytes);
}

void FInteractiveProcess::Cancel(bool InKillTree)
{
	Impl->bCanceled = true;
	Impl->bRunning = false;
	Impl->WritesPending->Trigger();
	UE::TUniqueLock Lock(Impl->ProcessMutex);
#if PLATFORM_WINDOWS
	// The job can contain descendants after the direct child exits.
	if (Impl->Job != nullptr)
	{
		(void)::TerminateJobObject(Impl->Job, 1);
		return;
	}
#endif
	// Windows retains the process ID while its handle is open. Other platforms can reuse the ID
	// after IsProcRunning observes an exit, so skip termination then.
	if (ProcessHandle.IsValid() && (PLATFORM_WINDOWS || !Impl->bExited))
	{
		FPlatformProcess::TerminateProc(ProcessHandle, InKillTree);
	}
}

uint32 FInteractiveProcess::Run()
{
	using namespace UE::Private::InteractiveProcess;

	TArray<uint8> Buffer;
	while (Impl->bRunning)
	{
		// Keep reading stderr when stdout is paused, so the child cannot block on a full stderr pipe.
		const bool bReceivedOutput = (!Settings.bQueueOutput || Impl->Output.HasRoom()) && ReceiveOutput(Buffer);
		const bool bReceivedErrorOutput = ReceiveErrorOutput(Buffer);
		if (!IsProcessRunning())
		{
			break;
		}
		if (!bReceivedOutput && !bReceivedErrorOutput)
		{
			FPlatformProcess::Sleep(IdleSleepInSeconds);
		}
	}

	// Read buffered output before reporting the exit. Cancel() stops these reads and the wait for
	// queue space, because the caller has stopped consuming output.
	int32 NumBytesAfterExit = 0;
	while (!Impl->bCanceled && NumBytesAfterExit < MaxBytesAfterExit)
	{
		if (Settings.bQueueOutput && !Impl->Output.HasRoom())
		{
			FPlatformProcess::Sleep(IdleSleepInSeconds);
			continue;
		}
		if (!ReceiveOutput(Buffer))
		{
			break;
		}
		NumBytesAfterExit += Buffer.Num();
	}
	NumBytesAfterExit = 0;
	while (!Impl->bCanceled && NumBytesAfterExit < MaxBytesAfterExit && ReceiveErrorOutput(Buffer))
	{
		NumBytesAfterExit += Buffer.Num();
	}
	// The final line need not end with a newline.
	ReportOutputLine();
	ReportErrorLine();

	// Wake the writer even when its input queue is empty.
	Impl->bInputClosed = true;
	Impl->bRunning = false;
	Impl->WritesPending->Trigger();

	if (Impl->bCanceled)
	{
		WaitForCanceledProcess();
	}

	int32 ExitCode = -1;
	bool bWasCanceled = false;
	{
		UE::TUniqueLock Lock(Impl->ProcessMutex);
		// Report cancellation as -1, including when the reader observes the exit after Cancel().
		// Keep -1 if the platform cannot retrieve a return code.
		bWasCanceled = Impl->bCanceled;
		if (bWasCanceled || (Impl->bExited && !FPlatformProcess::GetProcReturnCode(ProcessHandle, &ExitCode)))
		{
			ExitCode = -1;
		}
	}
	ReturnCode = ExitCode;
	EndTime = FDateTime::UtcNow();
	Impl->Output.RecordExit(ExitCode);
	Impl->bReaderFinished = true;

	if (bWasCanceled)
	{
		CanceledDelegate.ExecuteIfBound();
	}
	else
	{
		CompletedDelegate.ExecuteIfBound(ExitCode, false);
	}
	return 0;
}

void FInteractiveProcess::ProcessOutput(const FString& Output)
{
	TArray<FString> LogLines;
	Output.ParseIntoArray(LogLines, TEXT("\n"), true);
	for (const FString& LogLine : LogLines)
	{
		OutputDelegate.ExecuteIfBound(LogLine);
		UE_LOGF(LogInteractiveProcess, Verbose, "Child Process  -> %ls", *LogLine);
	}
}

void FInteractiveProcess::SendMessageToProcessIf()
{
}

void FInteractiveProcess::WaitForCanceledProcess()
{
#if PLATFORM_UNIX
	using namespace UE::Private::InteractiveProcess;

	// Unix CloseProc waits for exit. Reap here and escalate SIGTERM to SIGKILL if needed.
	const double KillTime = FPlatformTime::Seconds() + SecondsBeforeKill;
	bool bKilled = false;
	while (IsProcessRunning())
	{
		if (!bKilled && FPlatformTime::Seconds() >= KillTime)
		{
			UE::TUniqueLock Lock(Impl->ProcessMutex);
			if (!Impl->bExited)
			{
				(void)kill(ProcessHandle.GetProcessInfo()->GetProcessId(), SIGKILL);
			}
			bKilled = true;
		}
		FPlatformProcess::Sleep(IdleSleepInSeconds);
	}
#endif
}

bool FInteractiveProcess::IsProcessRunning()
{
	UE::TUniqueLock Lock(Impl->ProcessMutex);
	Impl->bExited = !FPlatformProcess::IsProcRunning(ProcessHandle);
	return !Impl->bExited;
}

bool FInteractiveProcess::ReceiveOutput(TArray<uint8>& Buffer)
{
	Buffer.Reset();
	if (!FPlatformProcess::ReadPipeToArray(Impl->OutputReadPipe, Buffer) || Buffer.IsEmpty())
	{
		return false;
	}
	if (Settings.bQueueOutput)
	{
		Impl->Output.Append(Buffer);
		return true;
	}
	for (const uint8 Byte : Buffer)
	{
		if (Byte == '\n')
		{
			ReportOutputLine();
			continue;
		}
		// Pass on a long unfinished line where the next character starts, so no character is split.
		// A UTF-8 character has at most three continuation bytes, so invalid input is cut after those.
		constexpr int32 MaxLineBytes = UE::Private::InteractiveProcess::MaxOutputLineBytes;
		const int32 NumLineBytes = Impl->PartialOutputLine.Num();
		if (NumLineBytes >= MaxLineBytes && ((Byte & 0xC0) != 0x80 || NumLineBytes >= MaxLineBytes + 3))
		{
			ReportOutputLine();
		}
		Impl->PartialOutputLine.Add(Byte);
	}
	return true;
}

bool FInteractiveProcess::ReceiveErrorOutput(TArray<uint8>& Buffer)
{
	using namespace UE::Private::InteractiveProcess;

	Buffer.Reset();
	if (Impl->ErrorReadPipe == nullptr || !FPlatformProcess::ReadPipeToArray(Impl->ErrorReadPipe, Buffer) || Buffer.IsEmpty())
	{
		return false;
	}
	for (const uint8 Byte : Buffer)
	{
		if (Byte == '\n')
		{
			ReportErrorLine();
		}
		else if (Impl->PartialErrorLine.Num() < MaxErrorLineBytes)
		{
			Impl->PartialErrorLine.Add(Byte);
		}
	}
	return true;
}

void FInteractiveProcess::ReportOutputLine()
{
	const FString Line = UE::Private::InteractiveProcess::DecodeLine(Impl->PartialOutputLine);
	Impl->PartialOutputLine.Reset();
	if (!Line.IsEmpty())
	{
		OutputDelegate.ExecuteIfBound(Line);
		UE_LOGF(LogInteractiveProcess, Verbose, "Child Process  -> %ls", *Line);
	}
}

void FInteractiveProcess::ReportErrorLine()
{
	const FString Line = UE::Private::InteractiveProcess::DecodeErrorLine(Impl->PartialErrorLine);
	Impl->PartialErrorLine.Reset();
	if (!Line.IsEmpty() && Settings.OnErrorLine)
	{
		Settings.OnErrorLine(Line);
	}
}

void FInteractiveProcess::RunWriter()
{
	using namespace UE::Private::InteractiveProcess;

#if PLATFORM_UNIX
	// Block SIGPIPE on the writer thread so a broken pipe returns an error without terminating
	// this process. Mac ignores SIGPIPE process-wide in FMacPlatformMisc::PlatformPreInit.
	sigset_t Signals;
	sigemptyset(&Signals);
	sigaddset(&Signals, SIGPIPE);
	(void)pthread_sigmask(SIG_BLOCK, &Signals, nullptr);
#endif

#if PLATFORM_WINDOWS
	HANDLE ThreadHandle = nullptr;
	if (!::DuplicateHandle(::GetCurrentProcess(), ::GetCurrentThread(), ::GetCurrentProcess(),
			&ThreadHandle, THREAD_TERMINATE, false /* bInheritHandle */, 0))
	{
		// Without this handle the destructor cannot cancel a blocked write, so send no input.
		UE_LOGF(LogInteractiveProcess, Error, "Cannot send input to the process. Windows error %u.", ::GetLastError());
		Impl->bInputClosed = true;
		return;
	}
	Impl->WriterThreadHandle = ThreadHandle;
#endif

	TArray<uint8> Payload;
	while (Impl->bRunning)
	{
		{
			UE::TUniqueLock Lock(Impl->PendingWritesMutex);
			Payload = MoveTemp(Impl->PendingWrites);
			Impl->PendingWrites.Reset();
			Impl->NumBytesBeingWritten = Payload.Num();
		}
		if (Payload.IsEmpty())
		{
			Impl->WritesPending->Wait();
			continue;
		}

		// Release PendingWritesMutex before blocking so Write() can continue to queue input.
		int32 NumWritten = 0;
		while (NumWritten < Payload.Num())
		{
			int32 NumWrittenThisPass = 0;
			// Unix WritePipe returns false for a partial write, so count the bytes written.
			(void)FPlatformProcess::WritePipe(Impl->InputWritePipe, Payload.GetData() + NumWritten,
				Payload.Num() - NumWritten, &NumWrittenThisPass);
#if PLATFORM_UNIX || PLATFORM_MAC
			if (NumWrittenThisPass < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && Impl->bRunning)
			{
				FPlatformProcess::Sleep(IdleSleepInSeconds);
				continue;
			}
#endif
			if (NumWrittenThisPass <= 0)
			{
				// Cancel() clears bRunning before termination interrupts a pending write.
				if (Impl->bRunning)
				{
					UE_LOGF(LogInteractiveProcess, Error, "Lost %d bytes on the way to a process, which stopped accepting input.", Payload.Num() - NumWritten);
				}
				Impl->bInputClosed = true;
				return;
			}
			NumWritten += NumWrittenThisPass;
			{
				UE::TUniqueLock Lock(Impl->PendingWritesMutex);
				Impl->NumBytesBeingWritten -= NumWrittenThisPass;
			}
		}
	}
}
