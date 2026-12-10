// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ITerminalSession.h"

#if PLATFORM_UNIX || PLATFORM_MAC

#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/CriticalSection.h"

#include <atomic>

/**
 * Manages a POSIX PTY session on Linux and macOS.
 *
 * Creates a pseudo-terminal via forkpty(), spawns a shell process, and
 * runs asynchronous I/O on a background thread with staged dispatch to
 * the game thread  - mirroring the FConPTYSession pattern on Windows.
 */
class FPosixPTYSession : public ITerminalSession
{
public:

	FPosixPTYSession();
	virtual ~FPosixPTYSession() override;

	FPosixPTYSession(const FPosixPTYSession&) = delete;
	FPosixPTYSession& operator=(const FPosixPTYSession&) = delete;

	virtual bool Create(const FString& ShellPath, const FString& WorkingDirectory, int32 Columns, int32 Rows) override;
	virtual void Shutdown() override;
	virtual void WriteInput(TArrayView<const uint8> Data) override;
	virtual void Resize(int32 Columns, int32 Rows) override;
	virtual TArray<uint8> ConsumeOutput() override;
	virtual bool IsRunning() const override;

private:

	/** Background I/O reader thread. */
	class FReaderRunnable : public FRunnable
	{
	public:
		FReaderRunnable(FPosixPTYSession* InOwner, int InWakeWriteFileDescriptor)
			: Owner(InOwner)
			, CachedWakeWriteFileDescriptor(InWakeWriteFileDescriptor)
		{
		}
		virtual uint32 Run() override;
		virtual void Stop() override;
	private:
		FPosixPTYSession* Owner = nullptr;
		/** Own copy of the wake pipe's write end, so Stop() never reads owner state from a caller thread. */
		int CachedWakeWriteFileDescriptor = -1;
		TAtomic<bool> bStopRequested{false};
	};

	/** Master file descriptor of the pseudo-terminal. */
	int MasterFileDescriptor = -1;

	/**
	 * Ends of the self-pipe used to wake the reader out of poll() at shutdown. The reader polls the
	 * read end; FReaderRunnable::Stop() signals the write end.
	 *
	 * Lifetime: created in Create() and closed in Shutdown() only after the reader has been joined,
	 * so both stay valid for the reader's entire life. The reader caches the read end once, and the
	 * runnable is handed its own copy of the write end at construction.
	 */
	int WakeReadFileDescriptor = -1;
	int WakeWriteFileDescriptor = -1;

	/** PID of the child shell process. */
	pid_t ProcessId = -1;

	/**
	 * Set by the reader thread once it stops for any reason other than a requested shutdown, so the
	 * session reports itself dead as soon as the shell is gone or the descriptor faults. Needed
	 * because kill(ProcessId, 0) succeeds against a zombie and so cannot answer this on its own.
	 */
	std::atomic<bool> bSessionEnded{false};

	/** Shared alive flag for safe async callback dispatch after destruction. */
	TSharedPtr<TAtomic<bool>> bAlive;

	/** Output staging buffer  - filled by the reader thread, drained by ConsumeOutput() on the game thread. */
	TArray<uint8> StagingBuffer;
	FCriticalSection StagingLock;

	TUniquePtr<FReaderRunnable> ReaderRunnable;
	TUniquePtr<FRunnableThread> ReaderThread;
};

#endif // PLATFORM_UNIX || PLATFORM_MAC
