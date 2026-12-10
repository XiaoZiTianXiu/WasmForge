// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "HAL/Runnable.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#include <atomic>

class FRunnableThread;
class FSocket;
class IFileHandle;

namespace UE::Trace
{
	class FDirectSocketStream;
}

namespace UE::InsightsMCP::LiveTrace
{
	/** Where a recorder trace is (trace_start's destination recorder). */
	enum class ERecorderState : uint8
	{
		/** Waiting for the target's connection. */
		Listening,
		/** The trace streams in and is written to the file. */
		Connected,
		/** The stream ended; the file is being closed. */
		Closing,
		/** The file is closed and holds every byte received. */
		Complete,
		/** The file is closed and holds fewer bytes than were received: a write failed, for example on a full disk. */
		Truncated,
		/**
		 * No connection came before the recorder was abandoned, or the recorder could not take the one that came (its
		 * file could not be opened). A file the recorder created is deleted; an existing one it was to overwrite is left
		 * as it was unless the connection had come.
		 */
		Failed,
	};

	/** The state's name in tool results: listening, connected, closing, complete, truncated or failed. */
	const TCHAR* LexToString(ERecorderState State);

	/** What a recorder reports at one moment: a copy of what its thread updates, taken under its lock (GetStatus). */
	struct FRecorderStatus
	{
		ERecorderState State = ERecorderState::Listening;
		FString FilePath;

		/** Where it listens: 127.0.0.1 for a target on this computer, 0.0.0.0 (every interface) otherwise. */
		FString ListenAddress;
		uint16 Port = 0;

		/** Bytes read from the connection so far. */
		uint64 BytesReceived = 0;

		/** The file's size once it is closed; -1 before. */
		int64 FileSize = -1;

		/** Why the recorder failed or the file is short; empty otherwise. */
		FString Error;

		/** FPlatformTime::Seconds of the start, the connection and the end of the stream; 0 until they happen. */
		double StartSeconds = 0.0;
		double ConnectedSeconds = 0.0;
		double EndSeconds = 0.0;

		bool IsFinished() const
		{
			return State == ERecorderState::Complete || State == ERecorderState::Truncated || State == ERecorderState::Failed;
		}
	};

	/**
	 * Records the trace a target sends to it into a local .utrace file. It listens with a socket of its own and takes the
	 * first connection only:
	 * - For a target on this computer on 127.0.0.1 only, on a port the system picks. Nothing is opened to the network, so
	 *   a firewall has nothing to ask about, and the port cannot be one that Unreal Insights listens on for every
	 *   interface (from 1986).
	 * - For a target on another computer on every interface, on the first free port from 1986 to 2001. Any computer that
	 *   reaches the port can connect first, and nothing checks who it is: the daemon records a target on another computer
	 *   only when UNREAL_INSIGHTS_MCP_ALLOW_REMOTE_RECORDING allows it (LiveTrace.h).
	 * When the connection comes, a thread of its own opens the file (only then is an existing one overwritten) and hands
	 * the connection to a UE::Trace::FDirectSocketStream constructed with a writer for the file
	 * (BindToExistingConnection), so the stream copies to the file what it reads. The thread reads the stream to its end,
	 * so the target's trace worker never waits on this process. Once the stream ends it closes the file and compares its
	 * size with the bytes read, since the stream stops copying without a word when a write fails.
	 */
	class FTraceRecorder : public FRunnable, public TSharedFromThis<FTraceRecorder>
	{
	public:
		/**
		 * Starts listening: on 127.0.0.1 only with bLoopbackOnly (a target on this computer), on every interface otherwise.
		 * Without bOverwrite it creates the file (and its folder) at once, in one step that fails when the file exists, and
		 * keeps it open for the recording, so that no other file can take its place; with bOverwrite it opens the file to
		 * append and keeps that open, and an existing one keeps its contents until the connection comes. Fails, with OutError, when the file
		 * exists and bOverwrite is false, when it cannot be created or written, or when the recorder cannot listen (for
		 * every interface: no port from 1986 to 2001 free).
		 */
		static TSharedPtr<FTraceRecorder> Start(const FString& FilePath, bool bOverwrite, bool bLoopbackOnly, FString& OutError);

		virtual ~FTraceRecorder() override;

		uint16 GetPort() const
		{
			return Port;
		}

		FRecorderStatus GetStatus() const;

		/**
		 * Stops waiting for a connection: the recorder ends Failed with Reason, and a file it created is deleted; a
		 * connection that comes after this is closed. Returns false, and does nothing, once the recorder is taking a
		 * connection (or has taken one, or has finished): only the end of its stream ends it then.
		 */
		bool Abandon(const FString& Reason);

		/**
		 * Whether the recorder's thread has returned, so the recorder can be destroyed. A recorder whose connection never
		 * ends (a target computer gone without closing it) keeps its thread reading.
		 */
		bool HasThreadReturned() const
		{
			return bThreadReturned;
		}

	private:
		FTraceRecorder() = default;

		// FRunnable
		virtual uint32 Run() override;

		/**
		 * Ends a recorder that took no connection, or could not take the one that came: closes the listener and the
		 * stream, deletes the file if the recorder created it, and fails with Error.
		 */
		void Fail(const FString& Error);

		void DestroyListener();

		/** Created by the thread once the connection has come. */
		TUniquePtr<UE::Trace::FDirectSocketStream> Stream;
		TUniquePtr<FRunnableThread> Thread;
		uint16 Port = 0;

		/** The listener, until it has accepted the connection. */
		FSocket* Listener = nullptr;

		/** Whether Start created the file: only then is it deleted when the recording fails. */
		bool bCreatedFile = false;

		/**
		 * The file Start opened (created, without overwrite), open from then on, until the connection's stream takes it:
		 * a path opened again could name another file by then.
		 */
		TUniquePtr<IFileHandle> ReservedFile;

		/** Set by Abandon, under Lock, while the recorder listens; the thread takes a connection under Lock only without it. */
		std::atomic<bool> bAbandoned = false;

		/** Set under Lock once the thread takes the connection, before its stream has it; Abandon refuses from then on. */
		bool bTakingConnection = false;
		std::atomic<bool> bThreadReturned = false;

		mutable FCriticalSection Lock;
		FRecorderStatus Status;
		FString AbandonReason;
	};

} // namespace UE::InsightsMCP::LiveTrace
