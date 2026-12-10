// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "Templates/UniquePtr.h"

#include <atomic>
#include <string>

class FSocket;

/**
 * Plumbing shared by the stdio proxy and the daemon: the per-user state directory, the state file
 * that tells proxies where the daemon listens, and newline-delimited JSON over loopback TCP.
 *
 * A connection starts with one hello line from the proxy and one reply line from the daemon (see
 * FHello); after that, both directions carry the MCP JSON-RPC lines unchanged. The state file, which
 * only the user can read, holds two per-daemon tokens: the hello carries the first, and the daemon's
 * welcome the second, so each side proves it read the same state file. Without the second, a stale
 * state file (a crashed daemon whose pid was reused) could send a proxy to whatever process, of any
 * user, has since bound the port.
 */
namespace McpHost
{
	/** Version of the hello exchange. A daemon rejects any other version. */
	constexpr int32 HelloProtocolVersion = 1;

	/** Longest hello or hello reply line either side reads. */
	constexpr int64 MaxHelloLineBytes = 64 * 1024;

	/**
	 * Per-user directory for the daemon state files and the daemon log: under %LOCALAPPDATA% on
	 * Windows, ~/.config/Epic on Linux, ~/Library/Application Support/Epic on Mac.
	 * UNREAL_INSIGHTS_MCP_STATE_DIR overrides it (tests use it to get an isolated daemon); it should be
	 * an absolute path to a directory only the user can read, since it holds the daemon's tokens. On
	 * Linux and Mac both the proxy and the daemon refuse any other (EnsurePrivateDirectory); on Windows
	 * the directory's access control list is not checked.
	 */
	FString GetStateDirectory();

	/**
	 * Creates the directory if needed; on Linux and Mac one created here is accessible to the user only.
	 * One that exists is never changed. On Linux and Mac it must belong to the user, with mode 0700
	 * (full access for the user, none for others); false if it is not a directory, or not such a directory.
	 */
	bool EnsurePrivateDirectory(const FString& Directory);

	/**
	 * Identifies this executable file by its path, size and modification time. Each build gets its
	 * own daemon and state file, so a rebuilt or relocated executable never talks to an old daemon.
	 */
	FString ComputeBuildId();

	FString GetStateFilePath(const FString& StateDirectory, const FString& BuildId);

	/** Name of the lock that allows one daemon per state directory and build. */
	FString GetSingleInstanceName(const FString& StateDirectory, const FString& BuildId);
	/** Name of the lock that daemons of every build take to rotate the log they share. */
	FString GetLogRotationLockName(const FString& StateDirectory);
	FString GetDaemonLogPath(const FString& StateDirectory);

	/** Random hex token that a proxy must present; from the platform GUID generators (OS random sources). */
	FString CreateToken();

	/** Exact comparison that takes the same time wherever the tokens differ. */
	bool TokensMatch(const FString& Token, const FString& Expected);

	/** Seconds the daemon stays up without connections, and keeps a conversation's session without clients. */
	double GetIdleShutdownSeconds();

	/** What a proxy needs to reach the daemon of its build. */
	struct FDaemonState
	{
		uint32 ProcessId = 0;
		int32 Port = 0;
		/** Sent by the proxy in its hello. */
		FString Token;
		/** Sent by the daemon in its welcome. */
		FString DaemonToken;
		FString BuildId;
	};

	/** The proxy's first line on a connection: who it is and which daemon it expects. */
	struct FHello
	{
		int32 ProtocolVersion = HelloProtocolVersion;
		FString Token;
		FString BuildId;
		uint32 ProcessId = 0;
		/** Owns loaded traces and scopes default listings in the session registry; logged until then. */
		FString WorkspaceKey;
		/** Clients with the same conversation key share the current trace session. */
		FString ConversationKey;
		/** UNREAL_INSIGHTS_MCP_EAGER_TOOLS of the proxy. */
		bool bEagerTools = false;
	};

	FString MakeHelloLine(const FHello& Hello);
	bool ParseHelloLine(const FString& Line, FHello& OutHello);

	/**
	 * The daemon's reply to a hello. An empty Error accepts the connection with a welcome that carries
	 * DaemonToken; otherwise the daemon closes it.
	 */
	FString MakeHelloReplyLine(const FString& BuildId, uint32 ProcessId, const FString& DaemonToken, const FString& Error);
	/** True for a welcome that carries ExpectedDaemonToken. */
	bool ParseHelloReplyLine(const FString& Line, const FString& ExpectedDaemonToken, FString& OutError);

	/**
	 * Writes the state file through a temporary file, created readable by the user only on Linux and Mac,
	 * and renamed over the old state file in one step. On Linux and Mac, ReadStateFile ignores a state
	 * file that another user owns or that others can open.
	 */
	bool WriteStateFile(const FString& Path, const FDaemonState& State);
	bool ReadStateFile(const FString& Path, FDaemonState& OutState);

	/** Linux and Mac: a write to a closed socket or pipe fails instead of killing the process with SIGPIPE. */
	void IgnoreBrokenPipeSignal();

	/** A connected loopback TCP socket that carries newline-delimited UTF-8 lines. */
	class FLineSocket
	{
	public:
		/** Takes ownership of the socket. */
		explicit FLineSocket(FSocket* InSocket);
		~FLineSocket();

		FLineSocket(const FLineSocket&) = delete;
		FLineSocket& operator=(const FLineSocket&) = delete;

		/** Connects to 127.0.0.1:Port. Null on failure. */
		static TUniquePtr<FLineSocket> Connect(int32 Port);

		/**
		 * Reads one line, without the newline. TimeoutSeconds <= 0 waits indefinitely, and the timeout
		 * holds even while data keeps arriving; MaxLineBytes <= 0 allows any length. Returns false at EOF,
		 * on an error, on timeout, after Shutdown, or when the line is longer than MaxLineBytes. Only one
		 * thread may read.
		 */
		bool ReadLine(std::string& OutLine, double TimeoutSeconds = 0.0, int64 MaxLineBytes = 0);

		/** Whether the last ReadLine returned false because the line was longer than its MaxLineBytes. */
		bool WasLineTooLong() const
		{
			return bLineTooLong;
		}

		/**
		 * Writes the line and a newline; waits while the peer is not reading. Returns false on an error or
		 * after Shutdown. Thread-safe: concurrent lines are never interleaved.
		 */
		bool WriteLine(const ANSICHAR* Utf8, int32 Length);
		bool WriteLine(const FString& Line);

		/** Sends EOF to the peer; this side can still read. */
		void ShutdownWrite();

		/** Ends both directions. A ReadLine or WriteLine waiting on another thread returns false within 0.25 s. */
		void Shutdown();

	private:
		bool SendAll(const uint8* Data, int32 Length);

		FSocket* Socket;
		FCriticalSection WriteLock;
		std::atomic<bool> bShutdown = false;
		// Bytes received after the last line returned, and how far they were already searched for a newline.
		std::string ReadBuffer;
		size_t SearchedLength = 0;
		bool bLineTooLong = false;
	};

	/** A socket listening on 127.0.0.1, on a port the system picks. */
	class FLineSocketListener
	{
	public:
		static TUniquePtr<FLineSocketListener> Create();
		~FLineSocketListener();

		FLineSocketListener(const FLineSocketListener&) = delete;
		FLineSocketListener& operator=(const FLineSocketListener&) = delete;

		int32 GetPort() const { return Port; }

		/** Waits up to TimeoutSeconds for a connection. Null if none arrived. */
		TUniquePtr<FLineSocket> Accept(double TimeoutSeconds);

	private:
		FLineSocketListener(FSocket* InSocket, int32 InPort);

		FSocket* Socket;
		int32 Port;
	};
}
