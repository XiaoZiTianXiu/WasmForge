// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Daemon.h"
#include "LocalIpc.h"
#include "McpProtocol.h"
#include "UnrealInsightsMCP.h"

#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Thread.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Templates/SharedPointer.h"

#include <atomic>
#include <deque>
#include <stdio.h>
#include <string>
#if PLATFORM_WINDOWS
#include <io.h>
#include <share.h>
#endif

namespace
{
	// How long the main loop waits for a message before checking connections and the grace timer.
	constexpr uint32 DaemonPumpWaitMs = 50;
	// How often the accept thread checks whether the daemon is stopping.
	constexpr double AcceptPollSeconds = 0.25;
	// A connection that sends no hello within this time, or a longer one (McpHost::MaxHelloLineBytes), is dropped.
	constexpr double HelloTimeoutSeconds = 10.0;
	// Connections still waiting for their hello; a new one beyond this closes the oldest. Any local process
	// can connect, but a proxy sends its hello as soon as it connects, so it is never the oldest for long.
	constexpr int32 MaxPendingHellos = 16;
	// Lines a minute about rejected or closed connections; the rest are counted in the next one.
	constexpr int32 MaxConnectionLogsPerMinute = 10;
	// Until the first connection the grace is at least this long, so the proxy that started the daemon can connect.
	constexpr double MinStartupGraceSeconds = 10.0;
	// How long a starting daemon waits for the single-instance lock. A daemon that is shutting down holds it for a
	// moment after deleting its state file, and the proxy that finds no state file has already started this one.
	constexpr double SingleInstanceWaitSeconds = 10.0;
	// The log is shared by every daemon of the user; at daemon start, a larger log is copied aside and emptied.
	constexpr int64 MaxLogBytes = 8 * 1024 * 1024;
	// Responses queued for a client that does not read them; beyond this the connection is dropped.
	constexpr int64 MaxQueuedResponseBytes = 1024ll * 1024 * 1024;

	/** Logs rejected and closed connections, rate-limited: any local process can open connections, and the log is shared. */
	class FConnectionLog
	{
	public:
		void Log(const FString& Message)
		{
			FScopeLock Lock(&Mutex);
			const double NowSeconds = FPlatformTime::Seconds();
			if (NowSeconds >= WindowEndSeconds)
			{
				WindowEndSeconds = NowSeconds + 60.0;
				NumLogged = 0;
			}
			if (NumLogged >= MaxConnectionLogsPerMinute)
			{
				++NumSuppressed;
				return;
			}
			++NumLogged;
			if (NumSuppressed > 0)
			{
				McpLog(FString::Printf(TEXT("%s (%d earlier lines about connections not logged)"), *Message, NumSuppressed));
				NumSuppressed = 0;
			}
			else
			{
				McpLog(Message);
			}
		}

	private:
		FCriticalSection Mutex;
		double WindowEndSeconds = 0.0;
		int32 NumLogged = 0;
		int32 NumSuppressed = 0;
	};

	/** State the main loop shares with the connections' reader threads. */
	struct FDaemonShared
	{
		FConnectionLog ConnectionLog;
		// Held by a reader thread while it welcomes a proxy, and by the main loop while it decides to shut down,
		// so a daemon that is going away welcomes no proxy.
		FCriticalSection WelcomeLock;
		bool bShuttingDown = false;
	};

	enum class EHelloState : uint8
	{
		Pending,
		Welcomed,
		Rejected,
		// Closed by the accept thread while still pending: too many connections were waiting for their hello.
		Aborted,
	};

	/**
	 * A stdio proxy's connection. Its reader thread checks the hello, then passes each line to the
	 * server. Its writer thread sends the responses: the main thread only queues them, so a client
	 * that stops reading (a suspended or hung MCP client) stalls its own connection, never the server.
	 */
	class FDaemonConnection final : public IMcpConnection, public TSharedFromThis<FDaemonConnection>
	{
	public:
		FDaemonConnection(uint32 InId, TUniquePtr<McpHost::FLineSocket> InSocket)
			: Id(InId)
			, Socket(MoveTemp(InSocket))
		{
		}

		virtual ~FDaemonConnection() override
		{
			Stop();
		}

		void Start(FMcpServer& Server, const McpHost::FDaemonState& DaemonState, FDaemonShared& Shared)
		{
			WriterThread = FThread(*FString::Printf(TEXT("McpConnectionWriter%u"), Id), [this]() { Write(); });
			ReaderThread = FThread(*FString::Printf(TEXT("McpConnection%u"), Id), [this, &Server, DaemonState, &Shared]()
			{
				Read(Server, DaemonState, Shared);
				bReaderDone = true;
			});
		}

		/** Ends the connection, dropping unsent responses, and waits for both threads. */
		void Stop()
		{
			{
				FScopeLock Lock(&OutboxLock);
				bStopping = true;
			}
			OutboxEvent->Trigger();
			// Ends a read or write in progress, also one waiting for a client that does not read.
			Socket->Shutdown();
			if (ReaderThread.IsJoinable())
			{
				ReaderThread.Join();
			}
			if (WriterThread.IsJoinable())
			{
				WriterThread.Join();
			}
		}

		/** The reader is done, and the hello was rejected or the connection was closed after the server finished the client. */
		bool IsDone() const
		{
			return bReaderDone && (bRejected || bClosed);
		}

		uint32 GetId() const
		{
			return Id;
		}

		bool IsHelloPending() const
		{
			return HelloState == EHelloState::Pending;
		}

		/** The hello was accepted: from then on the connection keeps the daemon running. */
		bool IsWelcomed() const
		{
			return HelloState == EHelloState::Welcomed;
		}

		/** Closes the connection if it is still waiting for its hello; false if the hello was handled meanwhile. */
		bool TryAbort()
		{
			if (!LeavePendingState(EHelloState::Aborted))
			{
				return false;
			}
			Socket->Shutdown();
			return true;
		}

		virtual bool WriteLine(const FString& Line) override
		{
			const FTCHARToUTF8 Utf8(*Line);
			{
				FScopeLock Lock(&OutboxLock);
				if (bWriteFailed || bCloseRequested)
				{
					return false;
				}
				if (QueuedBytes + Utf8.Length() > MaxQueuedResponseBytes)
				{
					McpLog(FString::Printf(TEXT("Connection %u: over %lld MB of responses not read by the client; closing the connection"),
						Id, MaxQueuedResponseBytes / (1024 * 1024)));
					bWriteFailed = true;
					Outbox.clear();
					QueuedBytes = 0;
					// The proxy sees EOF and fails its requests in flight.
					Socket->Shutdown();
					return false;
				}
				Outbox.emplace_back(Utf8.Get(), Utf8.Length());
				QueuedBytes += Utf8.Length();
			}
			OutboxEvent->Trigger();
			return true;
		}

		virtual void Close() override
		{
			// The writer sends what is queued, then ends the connection. The proxy reads until EOF, so
			// that tells it every response was sent.
			{
				FScopeLock Lock(&OutboxLock);
				bCloseRequested = true;
			}
			OutboxEvent->Trigger();
		}

	private:
		void Write()
		{
			while (true)
			{
				std::string Line;
				bool bHasLine = false;
				{
					FScopeLock Lock(&OutboxLock);
					if (bStopping)
					{
						break;
					}
					if (!Outbox.empty())
					{
						Line = MoveTemp(Outbox.front());
						Outbox.pop_front();
						QueuedBytes -= static_cast<int64>(Line.size());
						bHasLine = true;
					}
					else if (bCloseRequested)
					{
						break;
					}
				}

				if (!bHasLine)
				{
					OutboxEvent->Wait();
				}
				else if (!Socket->WriteLine(Line.data(), static_cast<int32>(Line.size())))
				{
					// The client is gone: later responses are dropped.
					FScopeLock Lock(&OutboxLock);
					bWriteFailed = true;
					Outbox.clear();
					QueuedBytes = 0;
				}
			}

			Socket->Shutdown();
			bClosed = true;
		}

		/** Moves the hello state from Pending to NewState; false if it was no longer pending. */
		bool LeavePendingState(EHelloState NewState)
		{
			EHelloState Expected = EHelloState::Pending;
			return HelloState.compare_exchange_strong(Expected, NewState);
		}

		void Read(FMcpServer& Server, const McpHost::FDaemonState& DaemonState, FDaemonShared& Shared)
		{
			std::string Line;
			McpHost::FHello Hello;
			FString Error;
			if (!Socket->ReadLine(Line, HelloTimeoutSeconds, McpHost::MaxHelloLineBytes))
			{
				Error = FString::Printf(TEXT("no hello line within %.0f s, or one over %lld KB"), HelloTimeoutSeconds, McpHost::MaxHelloLineBytes / 1024);
			}
			else if (!McpHost::ParseHelloLine(UTF8_TO_TCHAR(Line.c_str()), Hello))
			{
				Error = TEXT("the first line is not a hello");
			}
			else if (Hello.ProtocolVersion != McpHost::HelloProtocolVersion)
			{
				Error = FString::Printf(TEXT("hello protocol %d, expected %d"), Hello.ProtocolVersion, McpHost::HelloProtocolVersion);
			}
			else if (!McpHost::TokensMatch(Hello.Token, DaemonState.Token))
			{
				Error = TEXT("invalid token");
			}
			else if (Hello.BuildId != DaemonState.BuildId)
			{
				Error = FString::Printf(TEXT("build %s, but this daemon runs build %s"), *Hello.BuildId, *DaemonState.BuildId);
			}

			if (Error.IsEmpty())
			{
				FScopeLock Lock(&Shared.WelcomeLock);
				if (Shared.bShuttingDown)
				{
					Error = TEXT("the daemon is shutting down");
				}
				else if (!LeavePendingState(EHelloState::Welcomed))
				{
					Error = TEXT("closed while waiting for its hello");
				}
			}
			if (!Error.IsEmpty())
			{
				LeavePendingState(EHelloState::Rejected);
			}
			Socket->WriteLine(McpHost::MakeHelloReplyLine(DaemonState.BuildId, DaemonState.ProcessId, DaemonState.DaemonToken, Error));
			if (!Error.IsEmpty())
			{
				Shared.ConnectionLog.Log(FString::Printf(TEXT("Connection %u rejected: %s"), Id, *Error));
				bRejected = true;
				Socket->Shutdown();
				return;
			}

			FMcpClientInfo Info;
			Info.Name = FString::Printf(TEXT("client %u, pid %u"), Id, Hello.ProcessId);
			Info.ConversationKey = Hello.ConversationKey;
			Info.WorkspaceKey = Hello.WorkspaceKey;
			Info.Visibility = Hello.bEagerTools ? EToolVisibility::Eager : EToolVisibility::ToolSearch;
			McpLog(FString::Printf(TEXT("[%s] Connected: conversation '%s', workspace '%s', %s tools"),
				*Info.Name, *Hello.ConversationKey, *Hello.WorkspaceKey,
				Hello.bEagerTools ? TEXT("eager") : TEXT("tool-search")));

			const TSharedRef<FMcpClient> Client = Server.AddClient(AsShared(), Info);
			while (Socket->ReadLine(Line, /*TimeoutSeconds*/ 0.0, FMcpServer::MaxRequestLineBytes))
			{
				Server.ReceiveLine(Client, UTF8_TO_TCHAR(Line.c_str()));
			}
			if (Socket->WasLineTooLong())
			{
				// Without its id, the line cannot be answered: the connection ends, and the proxy fails its requests.
				McpLog(FString::Printf(TEXT("[%s] A request line over %lld MB; closing the connection"),
					*Info.Name, FMcpServer::MaxRequestLineBytes / (1024 * 1024)));
				Socket->Shutdown();
			}
			// Messages already queued are still handled; the server then closes the connection.
			Server.CloseClientInput(Client);
			McpLog(FString::Printf(TEXT("[%s] Input closed"), *Info.Name));
		}

		const uint32 Id;
		const TUniquePtr<McpHost::FLineSocket> Socket;
		FThread ReaderThread;
		FThread WriterThread;
		std::atomic<bool> bReaderDone = false;
		std::atomic<EHelloState> HelloState = EHelloState::Pending;
		std::atomic<bool> bRejected = false;
		std::atomic<bool> bClosed = false;

		// Signalled when a response is queued, or the connection is closed or stopped.
		FEventRef OutboxEvent;
		// Guards the members below, which the main thread and the writer thread share.
		FCriticalSection OutboxLock;
		std::deque<std::string> Outbox;
		int64 QueuedBytes = 0;
		bool bWriteFailed = false;
		bool bCloseRequested = false;
		bool bStopping = false;
	};

	/** The daemon is detached: stdin and stdout go nowhere, stderr (McpLog) goes to the shared daemon log. */
	FILE* OpenLogFile(const FString& Path, const TCHAR* Mode)
	{
#if PLATFORM_WINDOWS
		// Shared: daemons of other builds may have the log open.
		return _wfsopen(*Path, Mode, _SH_DENYNO);
#else
		return fopen(TCHAR_TO_UTF8(*Path), TCHAR_TO_UTF8(Mode));
#endif
	}

	/**
	 * Copies the log aside and empties it, rather than renaming it: daemons of other builds may be writing
	 * to it. They append, so they go on at the start of the emptied file; after a rename they would write
	 * to the copy (or, after a second rename, to a deleted file), not to the log the proxies name. A line
	 * another daemon writes between the copy and the emptying is lost.
	 */
	void RotateLog(const FString& LogPath)
	{
		FILE* Source = OpenLogFile(LogPath, TEXT("rb"));
		if (Source == nullptr)
		{
			return;
		}
		bool bCopied = false;
		if (FILE* Copy = OpenLogFile(FPaths::ChangeExtension(LogPath, TEXT("prev.log")), TEXT("wb")))
		{
			TArray<uint8> Buffer;
			Buffer.SetNumUninitialized(64 * 1024);
			bCopied = true;
			size_t BytesRead;
			while ((BytesRead = fread(Buffer.GetData(), 1, Buffer.Num(), Source)) > 0)
			{
				bCopied &= fwrite(Buffer.GetData(), 1, BytesRead, Copy) == BytesRead;
			}
			bCopied &= ferror(Source) == 0;
			bCopied &= fclose(Copy) == 0;
		}
		fclose(Source);
		if (bCopied)
		{
			if (FILE* Emptied = OpenLogFile(LogPath, TEXT("w")))
			{
				fclose(Emptied);
			}
		}
	}

	void RedirectStdio(const FString& LogPath)
	{
#if PLATFORM_WINDOWS
		FILE* Reopened = nullptr;
		_wfreopen_s(&Reopened, TEXT("NUL"), TEXT("r"), stdin);
		_wfreopen_s(&Reopened, TEXT("NUL"), TEXT("w"), stdout);
		// Shared, so the log can be read while the daemon runs and daemons of other builds can append
		// to it; _wfreopen_s would open it for exclusive use.
		FILE* LogFile = _wfsopen(*LogPath, TEXT("a"), _SH_DENYNO);
		const bool bRedirected = LogFile != nullptr && _dup2(_fileno(LogFile), _fileno(stderr)) == 0;
		if (LogFile != nullptr)
		{
			fclose(LogFile);
		}
		if (!bRedirected)
		{
			_wfreopen_s(&Reopened, *LogPath, TEXT("a"), stderr);
		}
#else
		// On Linux and Mac this also closes the descriptors inherited from the proxy, including its stdout pipe.
		freopen("/dev/null", "r", stdin);
		freopen("/dev/null", "w", stdout);
		freopen(TCHAR_TO_UTF8(*LogPath), "a", stderr);
#endif
		setvbuf(stderr, nullptr, _IONBF, 0);
	}
}

int32 RunDaemon()
{
	McpHost::IgnoreBrokenPipeSignal();
	// Linux and Mac: SIGTERM/SIGINT/SIGHUP request exit (IsEngineExitRequested), and the main loop shuts down normally.
	FPlatformMisc::SetGracefulTerminationHandler();

	const FString StateDirectory = McpHost::GetStateDirectory();
	if (!McpHost::EnsurePrivateDirectory(StateDirectory))
	{
		McpLog(FString::Printf(TEXT("Daemon: the state directory %s must be a directory of this user that only this user can open"), *StateDirectory));
		return 1;
	}
	// Early, so the descriptors inherited from the proxy are closed while this daemon waits for the lock.
	const FString LogPath = McpHost::GetDaemonLogPath(StateDirectory);
	RedirectStdio(LogPath);
	SetMcpLogTimestamps(true);

	McpHost::FDaemonState DaemonState;
	DaemonState.ProcessId = FPlatformProcess::GetCurrentProcessId();
	DaemonState.BuildId = McpHost::ComputeBuildId();
	DaemonState.Token = McpHost::CreateToken();
	DaemonState.DaemonToken = McpHost::CreateToken();

	// One daemon per user, state directory and build. A proxy that lost the race connects to the winner.
#if PLATFORM_UNIX || PLATFORM_MAC
	// There the lock is a file in ApplicationSettingsDir, and taking it fails if that directory does not exist.
	IFileManager::Get().MakeDirectory(FPlatformProcess::ApplicationSettingsDir(), /*Tree*/ true);
#endif
	FSystemWideCriticalSection SingleInstance(McpHost::GetSingleInstanceName(StateDirectory, DaemonState.BuildId),
		FTimespan::FromSeconds(SingleInstanceWaitSeconds));
	if (!SingleInstance.IsValid())
	{
		McpLog(FString::Printf(TEXT("Daemon: another daemon of build %s is running; exiting"), *DaemonState.BuildId));
		return 0;
	}
	// The log is shared by the daemons of every build: one at a time rotates it, and only if it is still too
	// large once it holds the lock, since another daemon may just have rotated it.
	{
		FSystemWideCriticalSection RotationLock(McpHost::GetLogRotationLockName(StateDirectory), FTimespan::Zero());
		if (RotationLock.IsValid() && IFileManager::Get().FileSize(*LogPath) > MaxLogBytes)
		{
			RotateLog(LogPath);
		}
	}

	TUniquePtr<McpHost::FLineSocketListener> Listener = McpHost::FLineSocketListener::Create();
	if (!Listener.IsValid())
	{
		McpLog(TEXT("Daemon: cannot listen on the loopback interface"));
		return 1;
	}
	DaemonState.Port = Listener->GetPort();

	const double GraceSeconds = McpHost::GetIdleShutdownSeconds();
	const FString StateFilePath = McpHost::GetStateFilePath(StateDirectory, DaemonState.BuildId);
	bool bStateFileWritten = false;

	{
		FMcpServer Server(EMcpServerMode::Daemon, GraceSeconds, ReadSessionLimitsFromEnv());

		std::atomic<bool> bStopping = false;
		FDaemonShared Shared;
		FCriticalSection NewConnectionsLock;
		TArray<TSharedRef<FDaemonConnection>> NewConnections;
		TArray<TSharedRef<FDaemonConnection>> Connections;
		const auto AnyWelcomed = [&Connections]()
		{
			return Connections.ContainsByPredicate([](const TSharedRef<FDaemonConnection>& Connection) { return Connection->IsWelcomed(); });
		};
		const auto MergeNewConnections = [&]()
		{
			FScopeLock Lock(&NewConnectionsLock);
			Connections.Append(MoveTemp(NewConnections));
		};

		FThread AcceptThread(TEXT("McpAcceptor"), [&]()
		{
			uint32 NextConnectionId = 1;
			// Connections still waiting for their hello, oldest first.
			TArray<TSharedRef<FDaemonConnection>> PendingHellos;
			while (!bStopping)
			{
				TUniquePtr<McpHost::FLineSocket> Socket = Listener->Accept(AcceptPollSeconds);
				if (!Socket.IsValid())
				{
					continue;
				}
				PendingHellos.RemoveAll([](const TSharedRef<FDaemonConnection>& Pending) { return !Pending->IsHelloPending(); });
				while (PendingHellos.Num() >= MaxPendingHellos)
				{
					const TSharedRef<FDaemonConnection> Oldest = PendingHellos[0];
					PendingHellos.RemoveAt(0);
					if (Oldest->TryAbort())
					{
						Shared.ConnectionLog.Log(FString::Printf(TEXT("Connection %u closed: %d connections were waiting for their hello"),
							Oldest->GetId(), MaxPendingHellos));
					}
				}
				TSharedRef<FDaemonConnection> Connection = MakeShared<FDaemonConnection>(NextConnectionId++, MoveTemp(Socket));
				{
					// Added before its reader starts, so the main loop sees every connection that can be welcomed.
					FScopeLock Lock(&NewConnectionsLock);
					NewConnections.Add(Connection);
				}
				// Started here, so a busy main thread never delays the hello.
				Connection->Start(Server, DaemonState, Shared);
				PendingHellos.Add(Connection);
			}
		});

		// Written last: a proxy that reads it can connect at once.
		bStateFileWritten = McpHost::WriteStateFile(StateFilePath, DaemonState);
		if (!bStateFileWritten)
		{
			McpLog(FString::Printf(TEXT("Daemon: cannot write the state file %s"), *StateFilePath));
			FScopeLock Lock(&Shared.WelcomeLock);
			Shared.bShuttingDown = true;
			bStopping = true;
		}
		else
		{
			McpLog(FString::Printf(TEXT("Daemon started: build %s (%s), port %d, idle shutdown after %.0f s, state directory %s; trace session caps: %s"),
				*DaemonState.BuildId, FPlatformProcess::ExecutablePath(), DaemonState.Port, GraceSeconds, *StateDirectory, *Server.GetSessionLimits().Describe()));
		}

		// The grace timer also runs from the start until the first connection.
		double IdleSinceSeconds = FPlatformTime::Seconds();
		bool bHadConnection = false;
		while (!bStopping)
		{
			Server.Pump(DaemonPumpWaitMs);

			MergeNewConnections();
			Connections.RemoveAll([](const TSharedRef<FDaemonConnection>& Connection) { return Connection->IsDone(); });

			const double NowSeconds = FPlatformTime::Seconds();
			if (IsEngineExitRequested())
			{
				FScopeLock Lock(&Shared.WelcomeLock);
				Shared.bShuttingDown = true;
				McpLog(TEXT("Daemon: termination requested"));
				break;
			}
			// Only welcomed connections count: any local process can open connections that send no valid hello.
			if (AnyWelcomed())
			{
				IdleSinceSeconds = NowSeconds;
				bHadConnection = true;
			}
			else if (NowSeconds - IdleSinceSeconds >= (bHadConnection ? GraceSeconds : FMath::Max(GraceSeconds, MinStartupGraceSeconds)))
			{
				// Decided under the lock that readers take to welcome a proxy: one welcomed since the check above
				// keeps the daemon running, and later hellos are rejected.
				FScopeLock Lock(&Shared.WelcomeLock);
				MergeNewConnections();
				if (!AnyWelcomed())
				{
					Shared.bShuttingDown = true;
					McpLog(FString::Printf(TEXT("Daemon: no connection for %.0f s; shutting down"), GraceSeconds));
					break;
				}
			}
		}

		// Hellos are rejected from here on. The state file goes first, so proxies start a new daemon instead, and
		// the lock is released once this daemon accepts no more connections, before it frees its sessions, so
		// that new daemon starts at once.
		McpHost::FDaemonState WrittenState;
		if (McpHost::ReadStateFile(StateFilePath, WrittenState) && WrittenState.ProcessId == DaemonState.ProcessId)
		{
			IFileManager::Get().Delete(*StateFilePath, /*RequireExists*/ false, /*EvenReadOnly*/ false, /*Quiet*/ true);
		}

		bStopping = true;
		AcceptThread.Join();
		Listener.Reset();
		SingleInstance.Release();

		// The reader threads use the server, so they are joined before it is destroyed.
		Connections.Append(MoveTemp(NewConnections));
		for (const TSharedRef<FDaemonConnection>& Connection : Connections)
		{
			Connection->Stop();
		}
	}

	McpLog(TEXT("Daemon stopped"));

	// Without its state file no proxy could reach it: a failed start, like the others above.
	return bStateFileWritten ? 0 : 1;
}
