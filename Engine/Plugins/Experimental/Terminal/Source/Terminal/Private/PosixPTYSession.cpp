// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PosixPTYSession.h"

#if PLATFORM_UNIX || PLATFORM_MAC

#include "Async/Async.h"
#include "Containers/Utf8String.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"

#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>

#if PLATFORM_MAC
// Forward-declare forkpty to avoid including <util.h>, which transitively
// pulls in <pwd.h>  - absent from some CI Apple SDK configurations.
extern "C" int forkpty(int*, char*, struct termios*, struct winsize*);
#else
#include <pty.h>
#endif

FPosixPTYSession::FPosixPTYSession()
{
}

FPosixPTYSession::~FPosixPTYSession()
{
	Shutdown();
}

bool FPosixPTYSession::Create(const FString& ShellPath, const FString& WorkingDirectory, int32 Columns, int32 Rows)
{
	// Set up the initial terminal window size.
	struct winsize WindowSize = {};
	WindowSize.ws_col = static_cast<unsigned short>(FMath::Clamp(Columns, 1, 32767));
	WindowSize.ws_row = static_cast<unsigned short>(FMath::Clamp(Rows, 1, 32767));

	int MasterFD = -1;
	pid_t ChildPid = forkpty(&MasterFD, nullptr, nullptr, &WindowSize);

	if (ChildPid < 0)
	{
		UE_LOGF(LogTerminal, Error, "forkpty() failed with errno %d.", errno);
		return false;
	}

	if (ChildPid == 0)
	{
		// Child process  - exec the shell.
		FString EffectiveShellPath = ShellPath;
		if (EffectiveShellPath.IsEmpty())
		{
			const char* ShellEnv = getenv("SHELL");
			if (ShellEnv && ShellEnv[0] != '\0')
			{
				EffectiveShellPath = UTF8_TO_TCHAR(ShellEnv);
			}
			else
			{
				EffectiveShellPath = TEXT("/bin/bash");
			}
		}

		if (!WorkingDirectory.IsEmpty())
		{
			const FUtf8String DirectoryUtf8(WorkingDirectory);
			if (chdir(reinterpret_cast<const char*>(*DirectoryUtf8)) != 0)
			{
				// Cannot log from the forked child; proceed in the default directory.
				// The parent will detect issues through normal shell behavior.
			}
		}

		// Set TERM so curses/readline applications behave correctly.
		setenv("TERM", "xterm-256color", 1);

		const FUtf8String ShellUtf8(EffectiveShellPath);
		const char* ShellCStr = reinterpret_cast<const char*>(*ShellUtf8);

		// Extract just the shell name for argv[0] (convention: login shells use "-bash" etc.).
		const char* ShellName = strrchr(ShellCStr, '/');
		ShellName = ShellName ? ShellName + 1 : ShellCStr;

		// execvp requires a mutable argv. Use a login-shell style argv[0].
		char LoginShellName[256];
		snprintf(LoginShellName, sizeof(LoginShellName), "-%s", ShellName);

		char* Argv[] = { LoginShellName, nullptr };
		execvp(ShellCStr, Argv);

		// exec failed  - exit the forked child.
		_exit(127);
	}

	// Parent process.
	MasterFileDescriptor = MasterFD;
	ProcessId = ChildPid;
	bAlive = MakeShared<TAtomic<bool>>(true);

	UE_LOGF(LogTerminal, VeryVerbose, "Resolved shell path: %ls (requested: %ls). Terminal size: %dx%d. PID: %d.",
		*ShellPath, ShellPath.IsEmpty() ? TEXT("<default>") : *ShellPath, Columns, Rows, static_cast<int32>(ProcessId));

	// Self-pipe used to wake the reader out of poll() at shutdown. Created after forkpty() so the
	// shell child never inherits it. pipe() reports the pair through an array, so it fills a local
	// and the members are assigned only on success; that also means they stay -1 if the call fails,
	// which matters because only Linux documents leaving the array untouched and Shutdown() would
	// otherwise close whatever was left behind.
	int WakeDescriptors[2] = { -1, -1 };
	if (pipe(WakeDescriptors) != 0)
	{
		UE_LOGF(LogTerminal, Error, "Failed to create the wake pipe for shell PID %d (errno %d).", static_cast<int32>(ProcessId), errno);
		Shutdown();
		return false;
	}

	WakeReadFileDescriptor = WakeDescriptors[0];
	WakeWriteFileDescriptor = WakeDescriptors[1];

	// Close-on-exec keeps both ends out of unrelated processes the editor spawns later, which would
	// otherwise hold the pipe open. Non-blocking keeps the shutdown write from ever stalling.
	// pipe2() would set both atomically but is absent from the BSD-derived macOS libc.
	for (const int PipeEnd : { WakeReadFileDescriptor, WakeWriteFileDescriptor })
	{
		const int StatusFlags = fcntl(PipeEnd, F_GETFL, 0);
		if (StatusFlags != -1)
		{
			fcntl(PipeEnd, F_SETFL, StatusFlags | O_NONBLOCK);
		}
		const int DescriptorFlags = fcntl(PipeEnd, F_GETFD, 0);
		if (DescriptorFlags != -1)
		{
			fcntl(PipeEnd, F_SETFD, DescriptorFlags | FD_CLOEXEC);
		}
	}

	// Start the background reader thread.
	ReaderRunnable = MakeUnique<FReaderRunnable>(this, WakeWriteFileDescriptor);
	ReaderThread = TUniquePtr<FRunnableThread>(FRunnableThread::Create(
		ReaderRunnable.Get(), TEXT("TerminalReader"), 0, TPri_Normal));

	if (!ReaderThread)
	{
		UE_LOGF(LogTerminal, Error, "Failed to create reader thread for shell PID %d.", static_cast<int32>(ProcessId));
		Shutdown();
		return false;
	}

	UE_LOGF(LogTerminal, Display, "Terminal session created with shell PID %d.", static_cast<int32>(ProcessId));
	return true;
}

void FPosixPTYSession::Shutdown()
{
	// Signal that this session is no longer alive so async callbacks are safe.
	if (bAlive)
	{
		*bAlive = false;
	}

	// Ask the reader to leave its loop. Stop() signals the wake pipe, so the reader leaves poll()
	// immediately rather than waiting out a timeout.
	if (ReaderRunnable.IsValid())
	{
		ReaderRunnable->Stop();
	}

	// Wait for the reader thread to finish so that it is no longer touching the master descriptor.
	// Timed and reported: this join is the frame UE-387043 was reported on, and without a breadcrumb
	// the next occurrence is another stack in pthread_join with nothing to say how it got there.
	if (ReaderThread.IsValid())
	{
		constexpr double SlowJoinWarningSeconds = 0.2;

		const double JoinStartSeconds = FPlatformTime::Seconds();
		ReaderThread->WaitForCompletion();
		const double JoinSeconds = FPlatformTime::Seconds() - JoinStartSeconds;

		UE_CLOGF(JoinSeconds >= SlowJoinWarningSeconds, LogTerminal, Warning, "Shutdown: joining the reader thread for shell PID %d took %.3f seconds (master FD %d).", static_cast<int32>(ProcessId), JoinSeconds, MasterFileDescriptor);
		UE_LOGF(LogTerminal, VeryVerbose, "Shutdown: reader thread joined in %.3f seconds.", JoinSeconds);

		ReaderThread.Reset();
	}
	ReaderRunnable.Reset();

	// Only now is it safe to close the master descriptor. Closing it while the reader is still
	// inside a syscall on it frees the descriptor number for reuse by any other thread, and on
	// Linux it would not wake the reader in any case: the reader's own reference keeps the open
	// file alive, so the close signals nothing to a read() already in progress.
	if (MasterFileDescriptor >= 0)
	{
		close(MasterFileDescriptor);
		MasterFileDescriptor = -1;
	}
	if (WakeReadFileDescriptor >= 0)
	{
		close(WakeReadFileDescriptor);
		WakeReadFileDescriptor = -1;
	}
	if (WakeWriteFileDescriptor >= 0)
	{
		close(WakeWriteFileDescriptor);
		WakeWriteFileDescriptor = -1;
	}

	// Reap the child. Closing the master hangs up the pseudo-terminal, which sends SIGHUP to the
	// shell's foreground process group, so the child is usually already on its way out. Poll for
	// it rather than stalling the game thread on a flat grace period.
	if (ProcessId > 0)
	{
		constexpr double ReapTimeoutSeconds = 0.1;
		constexpr double PostKillReapTimeoutSeconds = 0.02;
		constexpr float ReapPollIntervalSeconds = 0.001f;

		auto ReapWithin = [this](double TimeoutSeconds)
		{
			const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
			for (;;)
			{
				int Status = 0;
				const pid_t Result = waitpid(ProcessId, &Status, WNOHANG);
				if (Result > 0)
				{
					return true;
				}
				if (Result < 0)
				{
					// ECHILD means the reader thread's tail already reaped it, which is the normal
					// path when the shell exits on its own. EINTR leaves the child running, so it
					// has to retry rather than report success and skip the kill below.
					if (errno == ECHILD)
					{
						return true;
					}
					if (errno != EINTR)
					{
						UE_LOGF(LogTerminal, Warning, "Shutdown: waitpid(%d) failed (errno %d).", static_cast<int32>(ProcessId), errno);
						return false;
					}
				}
				if (FPlatformTime::Seconds() >= Deadline)
				{
					return false;
				}
				FPlatformProcess::Sleep(ReapPollIntervalSeconds);
			}
		};

		if (!ReapWithin(ReapTimeoutSeconds))
		{
			if (kill(ProcessId, SIGKILL) != 0)
			{
				UE_LOGF(LogTerminal, Warning, "Shutdown: kill(%d, SIGKILL) failed (errno %d).", static_cast<int32>(ProcessId), errno);
			}
			// Shorter than the grace period above: SIGKILL cannot be caught, so anything that has not
			// been reaped by now is stuck in uninterruptible sleep and waiting longer will not help.
			if (!ReapWithin(PostKillReapTimeoutSeconds))
			{
				UE_LOGF(LogTerminal, Warning, "Shutdown: shell PID %d did not exit after SIGKILL; the process entry is leaked for the lifetime of this process rather than blocking the game thread on it.", static_cast<int32>(ProcessId));
			}
		}
		ProcessId = -1;
	}
}

void FPosixPTYSession::WriteInput(TArrayView<const uint8> Data)
{
	if (MasterFileDescriptor < 0 || Data.Num() == 0)
	{
		return;
	}

	int32 Offset = 0;
	while (Offset < Data.Num())
	{
		ssize_t BytesWritten = write(MasterFileDescriptor, Data.GetData() + Offset, Data.Num() - Offset);
		if (BytesWritten <= 0)
		{
			if (BytesWritten < 0 && errno == EINTR)
			{
				continue;
			}
			UE_LOGF(LogTerminal, Warning, "WriteInput: write() returned %zd (errno %d). Attempted %d bytes.", BytesWritten, BytesWritten < 0 ? errno : 0, Data.Num() - Offset);
			break;
		}
		Offset += static_cast<int32>(BytesWritten);
	}
	UE_LOGF(LogTerminal, VeryVerbose, "WriteInput: wrote %d/%d bytes to master FD.", Offset, Data.Num());
}

void FPosixPTYSession::Resize(int32 Columns, int32 Rows)
{
	if (MasterFileDescriptor < 0)
	{
		return;
	}

	struct winsize WindowSize = {};
	WindowSize.ws_col = static_cast<unsigned short>(FMath::Clamp(Columns, 1, 32767));
	WindowSize.ws_row = static_cast<unsigned short>(FMath::Clamp(Rows, 1, 32767));
	if (ioctl(MasterFileDescriptor, TIOCSWINSZ, &WindowSize) != 0)
	{
		UE_LOGF(LogTerminal, Warning, "Resize: ioctl(TIOCSWINSZ) failed (errno %d) for %dx%d.", errno, Columns, Rows);
	}
}

TArray<uint8> FPosixPTYSession::ConsumeOutput()
{
	FScopeLock Lock(&StagingLock);
	TArray<uint8> Output = MoveTemp(StagingBuffer);
	StagingBuffer.Reset();
	return Output;
}

bool FPosixPTYSession::IsRunning() const
{
	if (ProcessId <= 0 || bSessionEnded)
	{
		return false;
	}

	// Use kill with signal 0 to check liveness without reaping the child.
	// waitpid would reap the process, racing with Shutdown() and the reader thread.
	// kill() also succeeds against a zombie, which is why bSessionEnded is checked first: the reader
	// publishes it as soon as the shell is gone, before anything has reaped the process entry.
	return kill(ProcessId, 0) == 0;
}

uint32 FPosixPTYSession::FReaderRunnable::Run()
{
	const int CachedMasterFD = Owner->MasterFileDescriptor;
	// Cached once, like the master descriptor: Shutdown() closes the wake pipe only after joining
	// this thread, so it stays valid for the whole of the reader's life.
	const int CachedWakeReadFD = Owner->WakeReadFileDescriptor;
	if (CachedMasterFD < 0)
	{
		return 0;
	}

	UE_LOGF(LogTerminal, VeryVerbose, "Reader thread started. Master FD: %d.", CachedMasterFD);

	constexpr int32 ReadBufferSize = 65536;
	constexpr int32 MaxStagingBufferSize = 16 * 1024 * 1024; // 16 MB backpressure cap.

	// The wake pipe is what ends this loop, so the timeout is not a wakeup mechanism; it only gives
	// the reader somewhere to notice that a descriptor has never produced anything. Long enough that
	// an idle terminal costs a fraction of a wakeup per second.
	constexpr int LivenessPollIntervalMilliseconds = 5000;

	TArray<uint8> ReadBuffer;
	ReadBuffer.SetNumUninitialized(ReadBufferSize);
	int64 TotalBytesRead = 0;
	bool bReportedSilentDescriptor = false;

	struct pollfd PollDescriptors[2] = {};
	PollDescriptors[0].fd = CachedMasterFD;
	// POLLPRI and POLLRDBAND are requested alongside POLLIN because some platforms only report a
	// readable descriptor against the full set of read-side events.
	PollDescriptors[0].events = POLLIN | POLLPRI | POLLRDBAND;
	PollDescriptors[1].fd = CachedWakeReadFD;
	PollDescriptors[1].events = POLLIN;

	while (!bStopRequested)
	{
		PollDescriptors[0].revents = 0;
		PollDescriptors[1].revents = 0;

		const int PollResult = poll(PollDescriptors, UE_ARRAY_COUNT(PollDescriptors), LivenessPollIntervalMilliseconds);
		if (PollResult < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}
			UE_LOGF(LogTerminal, VeryVerbose, "Reader thread: poll() failed (errno %d). Total bytes read: %lld.", errno, TotalBytesRead);
			break;
		}

		// Shutdown signalled the wake pipe; leave and let it close the descriptors.
		if (PollDescriptors[1].revents & POLLIN)
		{
			UE_LOGF(LogTerminal, VeryVerbose, "Reader thread: woken by the wake pipe. Total bytes read: %lld.", TotalBytesRead);
			break;
		}
		if (PollDescriptors[1].revents & (POLLERR | POLLHUP | POLLNVAL))
		{
			UE_LOGF(LogTerminal, Warning, "Reader thread: wake pipe FD %d is unusable (revents 0x%x); leaving the loop so shutdown is not left waiting on it.", CachedWakeReadFD, PollDescriptors[1].revents);
			break;
		}

		// Nothing at all came back within the liveness interval. A shell that has never printed so
		// much as a prompt by now is the shape a platform that cannot poll this device class takes,
		// so name it once; it is not otherwise distinguishable from an idle terminal.
		if (PollResult == 0)
		{
			if (TotalBytesRead == 0 && !bReportedSilentDescriptor)
			{
				UE_LOGF(LogTerminal, Warning, "Reader thread: master FD %d has produced no output in %d ms; poll() may not support this descriptor on this platform.", CachedMasterFD, LivenessPollIntervalMilliseconds);
				bReportedSilentDescriptor = true;
			}
			continue;
		}

		if ((PollDescriptors[0].revents & (POLLIN | POLLPRI | POLLRDBAND)) == 0)
		{
			// POLLNVAL means the descriptor is not pollable. Unlike a hangup there is nothing left to
			// drain, and falling through to a blocking read() on a descriptor the kernel has just
			// disowned would park this thread with nothing to wake it.
			if (PollDescriptors[0].revents & POLLNVAL)
			{
				UE_LOGF(LogTerminal, Warning, "Reader thread: master FD %d is not pollable (POLLNVAL). Terminal output stops here. Total bytes read: %lld.", CachedMasterFD, TotalBytesRead);
				break;
			}

			// A hangup or error does not fall out of the loop yet: bytes written before the shell
			// exited can still be buffered, and read() is what drains them. The read below returns
			// 0 or fails once the buffer is empty, which is what ends the loop.
			if ((PollDescriptors[0].revents & (POLLHUP | POLLERR)) == 0)
			{
				continue;
			}
		}

		ssize_t BytesRead = read(CachedMasterFD, ReadBuffer.GetData(), ReadBufferSize);

		if (BytesRead <= 0)
		{
			if (BytesRead < 0 && errno == EINTR)
			{
				continue;
			}
			UE_LOGF(LogTerminal, VeryVerbose, "Reader thread: read() returned %zd (errno %d). Total bytes read: %lld.",
				BytesRead, BytesRead < 0 ? errno : 0, TotalBytesRead);
			break;
		}

		TotalBytesRead += BytesRead;
		UE_LOGF(LogTerminal, VeryVerbose, "Reader thread: read() returned %zd bytes (total: %lld).", BytesRead, TotalBytesRead);

		{
			FScopeLock Lock(&Owner->StagingLock);
			const int32 Remaining = MaxStagingBufferSize - Owner->StagingBuffer.Num();
			if (Remaining > 0)
			{
				const int32 BytesToAppend = FMath::Min(static_cast<int32>(BytesRead), Remaining);
				Owner->StagingBuffer.Append(ReadBuffer.GetData(), BytesToAppend);
				if (BytesToAppend < static_cast<int32>(BytesRead))
				{
					UE_LOGF(LogTerminal, Warning, "Staging buffer backpressure: %zd of %zd bytes dropped (cap %d).",
						BytesRead - BytesToAppend, BytesRead, MaxStagingBufferSize);
				}
			}
			else
			{
				UE_LOGF(LogTerminal, Warning, "Staging buffer full: %zd bytes dropped (cap %d).", BytesRead, MaxStagingBufferSize);
			}
		}
	}

	UE_LOGF(LogTerminal, VeryVerbose, "Reader thread exiting. Total bytes read: %lld. StopRequested: %d.", TotalBytesRead, bStopRequested ? 1 : 0);

	// Leaving the loop for any reason other than a requested shutdown means this session can no
	// longer produce output, whether the shell exited or the descriptor faulted. Publish that before
	// notifying, so IsRunning() stops reporting a session the reader has abandoned.
	if (!bStopRequested)
	{
		Owner->bSessionEnded = true;
	}

	// Notify on every abnormal exit rather than only when the child is reapable. A shell closes its
	// slave descriptor before it becomes reapable, so a single WNOHANG here can miss an ordinary
	// exit; and a faulted descriptor leaves the child alive with no reader, which the widget still
	// has to hear about or it renders nothing forever. Shutdown() is skipped because it is already
	// tearing the session down and the bAlive guard would discard the task anyway.
	if (!bStopRequested && Owner->ProcessId > 0)
	{
		constexpr int32 MaxReapAttempts = 200;
		constexpr float ReapRetryIntervalSeconds = 0.001f;

		int32 ExitCode = -1;
		for (int32 Attempt = 0; Attempt < MaxReapAttempts; ++Attempt)
		{
			int Status = 0;
			const pid_t Result = waitpid(Owner->ProcessId, &Status, WNOHANG);
			if (Result > 0)
			{
				ExitCode = WIFEXITED(Status) ? WEXITSTATUS(Status) : -1;
				break;
			}
			if (Result < 0 && errno != EINTR)
			{
				break;
			}
			FPlatformProcess::Sleep(ReapRetryIntervalSeconds);
		}

		AsyncTask(ENamedThreads::GameThread, [Alive = Owner->bAlive, Delegate = Owner->OnProcessExited, ExitCode]()
		{
			if (Alive && *Alive)
			{
				Delegate.ExecuteIfBound(ExitCode);
			}
		});
	}

	return 0;
}

void FPosixPTYSession::FReaderRunnable::Stop()
{
	bStopRequested = true;

	// The flag alone is unobservable while the reader is parked in poll(), so the wake lives here
	// rather than in Shutdown(): Stop() then means what FRunnable documents it to mean, and
	// FRunnableThread::Kill(), which is Stop() followed by a join, cannot deadlock on this runnable.
	if (CachedWakeWriteFileDescriptor >= 0)
	{
		const uint8 WakeByte = 1;
		const ssize_t BytesWritten = write(CachedWakeWriteFileDescriptor, &WakeByte, 1);
		if (BytesWritten != 1)
		{
			const int WriteErrno = errno;
			UE_LOGF(LogTerminal, Error, "Failed to signal the reader wake pipe (write returned %zd, errno %d); the reader will not leave poll() and the join is about to block.", BytesWritten, WriteErrno);
		}
	}
}

#endif // PLATFORM_UNIX || PLATFORM_MAC
