// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StdioProxy.h"
#include "LocalIpc.h"
#include "McpProtocol.h"
#include "UnrealInsightsMCP.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/CriticalSection.h"
#include "HAL/Event.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Thread.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <TlHelp32.h>
#include "Windows/HideWindowsPlatformTypes.h"
#elif PLATFORM_UNIX || PLATFORM_MAC
#include <unistd.h>
#endif

#include <atomic>
#include <string>

namespace
{
	// How long the proxy waits for a daemon it started to accept a connection.
	constexpr double DaemonStartTimeoutSeconds = 20.0;
	constexpr float ConnectRetrySeconds = 0.1f;
	constexpr double HelloReplyTimeoutSeconds = 10.0;
	// After a failed attempt, the next request tries again only after this delay.
	constexpr double ConnectRetryDelaySeconds = 1.0;
	constexpr uint32 MainLoopWaitMs = 250;
	constexpr double ParentCheckIntervalSeconds = 1.0;
	// JSON-RPC implementation-defined server error.
	constexpr int32 DaemonUnavailableErrorCode = -32000;

	FString GetEnvironmentValue(const TCHAR* Name)
	{
		return FPlatformMisc::GetEnvironmentVariable(Name).TrimStartAndEnd();
	}

	/** Whether two state files name the same listener: a daemon that writes a state file gives it a new token. */
	bool IsSameDaemonState(const McpHost::FDaemonState& A, const McpHost::FDaemonState& B)
	{
		return A.ProcessId == B.ProcessId && A.Port == B.Port && A.Token.Equals(B.Token, ESearchCase::CaseSensitive);
	}

	/**
	 * Finds the id of a response from the daemon without parsing the whole line: responses can be
	 * megabytes long, and the server writes the id before the result. Returns false if there is none.
	 */
	bool TryGetResponseId(const std::string& Line, TSharedPtr<FJsonValue>& OutId)
	{
		constexpr size_t PrefixBytes = 4096;
		const size_t PrefixLength = FMath::Min(Line.size(), PrefixBytes);
		for (const size_t Length : { PrefixLength, Line.size() })
		{
			const FUTF8ToTCHAR Converted(Line.data(), static_cast<int32>(Length));
			const FString Text = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
			EJsonNotation Notation;
			int32 Depth = 0;
			while (Reader->ReadNext(Notation))
			{
				if (Notation == EJsonNotation::ObjectStart || Notation == EJsonNotation::ArrayStart)
				{
					++Depth;
				}
				else if (Notation == EJsonNotation::ObjectEnd || Notation == EJsonNotation::ArrayEnd)
				{
					--Depth;
				}
				else if (Depth == 1 && Reader->GetIdentifier() == TEXT("id"))
				{
					switch (Notation)
					{
					case EJsonNotation::String:
						OutId = MakeShared<FJsonValueString>(Reader->GetValueAsString());
						return true;
					case EJsonNotation::Number:
						OutId = MakeShared<FJsonValueNumber>(Reader->GetValueAsNumber());
						return true;
					default:
						return false;
					}
				}
			}
			// The prefix may end inside a token; then the whole line is parsed.
			if (Length == Line.size())
			{
				break;
			}
		}
		return false;
	}

	/**
	 * Notices that the process that started the proxy is gone. Claude Code has been reported to orphan
	 * stdio servers on reconnect without closing their stdin; an orphaned proxy would keep its daemon
	 * connection open, and the daemon's grace timer would never start.
	 */
	class FParentWatch
	{
	public:
		FParentWatch()
		{
#if PLATFORM_WINDOWS
			// Windows does not reparent orphans: the snapshot names the parent's pid even after it exited.
			const DWORD ParentId = FindParentProcessId();
			if (ParentId != 0)
			{
				ParentHandle = ::OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, /*bInheritHandle*/ 0, ParentId);
				if (ParentHandle == nullptr)
				{
					// No such process: the parent already exited. Other failures (access denied) leave only
					// stdin EOF to end the proxy.
					bParentGone = ::GetLastError() == ERROR_INVALID_PARAMETER;
				}
				else if (!StartedBeforeThisProcess(ParentHandle))
				{
					// The parent exited, and its pid now belongs to a newer process.
					::CloseHandle(ParentHandle);
					ParentHandle = nullptr;
					bParentGone = true;
				}
			}
#elif PLATFORM_UNIX || PLATFORM_MAC
			ParentId = getppid();
#endif
		}

		~FParentWatch()
		{
#if PLATFORM_WINDOWS
			if (ParentHandle != nullptr)
			{
				::CloseHandle(ParentHandle);
			}
#endif
		}

		bool IsParentAlive()
		{
			const double NowSeconds = FPlatformTime::Seconds();
			if (NowSeconds < NextCheckSeconds)
			{
				return true;
			}
			NextCheckSeconds = NowSeconds + ParentCheckIntervalSeconds;
#if PLATFORM_WINDOWS
			return !bParentGone && (ParentHandle == nullptr || ::WaitForSingleObject(ParentHandle, 0) == WAIT_TIMEOUT);
#elif PLATFORM_UNIX || PLATFORM_MAC
			// An orphan is reparented to init or a subreaper.
			return getppid() == ParentId;
#else
			return true;
#endif
		}

	private:
#if PLATFORM_WINDOWS
		static DWORD FindParentProcessId()
		{
			DWORD ParentId = 0;
			const HANDLE Snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
			if (Snapshot == INVALID_HANDLE_VALUE)
			{
				return 0;
			}
			PROCESSENTRY32W Entry;
			Entry.dwSize = sizeof(Entry);
			const DWORD ProcessId = ::GetCurrentProcessId();
			for (BOOL bMore = ::Process32FirstW(Snapshot, &Entry); bMore; bMore = ::Process32NextW(Snapshot, &Entry))
			{
				if (Entry.th32ProcessID == ProcessId)
				{
					ParentId = Entry.th32ParentProcessID;
					break;
				}
			}
			::CloseHandle(Snapshot);
			return ParentId;
		}

		static bool StartedBeforeThisProcess(HANDLE Process)
		{
			FILETIME Creation, Exit, Kernel, User;
			FILETIME OwnCreation, OwnExit, OwnKernel, OwnUser;
			if (!::GetProcessTimes(Process, &Creation, &Exit, &Kernel, &User)
				|| !::GetProcessTimes(::GetCurrentProcess(), &OwnCreation, &OwnExit, &OwnKernel, &OwnUser))
			{
				return true;
			}
			return ::CompareFileTime(&Creation, &OwnCreation) <= 0;
		}

		HANDLE ParentHandle = nullptr;
		bool bParentGone = false;
#elif PLATFORM_UNIX || PLATFORM_MAC
		pid_t ParentId = 0;
#endif
		double NextCheckSeconds = 0.0;
	};

	class FStdioProxy
	{
	public:
		int32 Run();

	private:
		struct FOutgoing
		{
			FString Line;
			/** Set for requests, which get a response. */
			TSharedPtr<FJsonValue> Id;
		};

		/** Stdin thread: answers initialize, queues everything else for the daemon. */
		void ReadStdin();
		/** Daemon reader thread: copies each line to stdout until the daemon closes the connection. */
		void ReadDaemon();

		/** Connects to the daemon of this build, starting one if none answers. */
		bool Connect();
		/**
		 * Connects to the daemon that the state file names, unless the file still names InOutSilent. Sets
		 * InOutSilent to that state when its listener lets the hello go unanswered for the whole timeout.
		 */
		TUniquePtr<McpHost::FLineSocket> TryConnect(FString& OutError, TOptional<McpHost::FDaemonState>& InOutSilent) const;
		bool StartDaemon();

		/** Answers each request with an error, so the MCP client does not wait for it forever. */
		void FailRequests(const TArray<TSharedPtr<FJsonValue>>& Ids, const FString& Message);

		/** Ends the process if the process that started it is gone. */
		void ExitIfOrphaned();

		FParentWatch ParentWatch;

		FString StateDirectory;
		FString StateFilePath;
		FString DaemonLogPath;
		McpHost::FHello Hello;

		FEventRef WakeEvent;

		// Guards the members below, which the stdin thread, the daemon reader thread and the main thread share.
		FCriticalSection Lock;
		TArray<FOutgoing> Outbox;
		// Ids of the requests sent to the daemon and not answered yet.
		TArray<TSharedPtr<FJsonValue>> InFlight;
		bool bStdinClosed = false;

		// Main thread only, apart from the reader thread's use of Socket.
		TUniquePtr<McpHost::FLineSocket> Socket;
		FThread DaemonReaderThread;
		std::atomic<bool> bDaemonReaderDone = false;
	};

	int32 FStdioProxy::Run()
	{
		McpHost::IgnoreBrokenPipeSignal();

		StateDirectory = McpHost::GetStateDirectory();
		Hello.BuildId = McpHost::ComputeBuildId();
		StateFilePath = McpHost::GetStateFilePath(StateDirectory, Hello.BuildId);
		DaemonLogPath = McpHost::GetDaemonLogPath(StateDirectory);
		Hello.ProcessId = FPlatformProcess::GetCurrentProcessId();
		// The workspace owns the loaded traces; the conversation has the current one. Claude Code passes
		// CLAUDE_PROJECT_DIR (documented) and CLAUDE_CODE_SESSION_ID (the conversation id, undocumented).
		// The working directory can't serve as a fallback: static initialization changes it to the
		// executable's directory, as in every UE program, before main runs.
		Hello.WorkspaceKey = GetEnvironmentValue(TEXT("UNREAL_INSIGHTS_MCP_WORKSPACE"));
		if (Hello.WorkspaceKey.IsEmpty())
		{
			Hello.WorkspaceKey = GetEnvironmentValue(TEXT("CLAUDE_PROJECT_DIR"));
		}
		Hello.ConversationKey = GetEnvironmentValue(TEXT("CLAUDE_CODE_SESSION_ID"));
		if (Hello.ConversationKey.IsEmpty())
		{
			// Without a known workspace, a key of this proxy's own: the client shares nothing with other
			// clients, and its trace lasts only for this connection plus the grace period.
			Hello.ConversationKey = !Hello.WorkspaceKey.IsEmpty()
				? Hello.WorkspaceKey
				: FString::Printf(TEXT("proxy-%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		}
		Hello.bEagerTools = (ResolveToolVisibilityFromEnv() == EToolVisibility::Eager);

		FThread StdinThread(TEXT("McpStdinReader"), [this]() { ReadStdin(); });

		// Connect at once, so a daemon that has to start does so while the client initializes.
		bool bConnectWanted = true;
		double NextConnectSeconds = 0.0;
		bool bHalfClosed = false;
		while (true)
		{
			ExitIfOrphaned();

			if (Socket.IsValid() && bDaemonReaderDone)
			{
				DaemonReaderThread.Join();
				Socket.Reset();
				TArray<TSharedPtr<FJsonValue>> Lost;
				{
					FScopeLock ScopeLock(&Lock);
					Lost = MoveTemp(InFlight);
				}
				if (!bHalfClosed || Lost.Num() > 0)
				{
					McpLog(TEXT("Proxy: lost the connection to the daemon"));
				}
				FailRequests(Lost, FString::Printf(TEXT("The UnrealInsightsMCP daemon closed the connection before answering (daemon log: %s)."), *DaemonLogPath));
				if (bHalfClosed)
				{
					break;
				}
			}

			TArray<FOutgoing> ToSend;
			bool bInputDone = false;
			{
				FScopeLock ScopeLock(&Lock);
				bInputDone = bStdinClosed && Outbox.Num() == 0;
				if (Outbox.Num() > 0)
				{
					bConnectWanted = true;
				}
			}

			if (!Socket.IsValid())
			{
				if (bInputDone)
				{
					break;
				}
				if (bConnectWanted && FPlatformTime::Seconds() >= NextConnectSeconds)
				{
					bConnectWanted = false;
					if (Connect())
					{
						bDaemonReaderDone = false;
						DaemonReaderThread = FThread(TEXT("McpDaemonReader"), [this]() { ReadDaemon(); });
					}
					else
					{
						NextConnectSeconds = FPlatformTime::Seconds() + ConnectRetryDelaySeconds;
						TArray<TSharedPtr<FJsonValue>> Failed;
						{
							FScopeLock ScopeLock(&Lock);
							for (const FOutgoing& Outgoing : Outbox)
							{
								if (Outgoing.Id.IsValid())
								{
									Failed.Add(Outgoing.Id);
								}
							}
							Outbox.Reset();
						}
						FailRequests(Failed, FString::Printf(TEXT("Could not start or reach the UnrealInsightsMCP daemon (daemon log: %s)."), *DaemonLogPath));
					}
				}
			}

			if (Socket.IsValid())
			{
				{
					FScopeLock ScopeLock(&Lock);
					ToSend = MoveTemp(Outbox);
					// Before sending, so a fast response always finds its id.
					for (const FOutgoing& Outgoing : ToSend)
					{
						if (Outgoing.Id.IsValid())
						{
							InFlight.Add(Outgoing.Id);
						}
					}
					bInputDone = bStdinClosed;
				}
				for (const FOutgoing& Outgoing : ToSend)
				{
					// On failure the reader notices the drop, and the requests in flight fail then.
					if (!Socket->WriteLine(Outgoing.Line))
					{
						break;
					}
				}
				if (bInputDone && !bHalfClosed)
				{
					// The daemon answers what it has queued, then closes the connection.
					Socket->ShutdownWrite();
					bHalfClosed = true;
				}
			}

			WakeEvent->Wait(MainLoopWaitMs);
		}

		// Every path here has seen stdin reach EOF.
		StdinThread.Join();
		return 0;
	}

	void FStdioProxy::ReadStdin()
	{
		FString Line;
		while (ReadStdinLine(Line))
		{
			if (Line.TrimStartAndEnd().IsEmpty())
			{
				continue;
			}

			TSharedPtr<FJsonObject> Message;
			FString Method;
			TSharedPtr<FJsonValue> Id;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Line);
			if (FJsonSerializer::Deserialize(Reader, Message) && Message.IsValid())
			{
				Message->TryGetStringField(TEXT("method"), Method);
				Id = Message->TryGetField(TEXT("id"));
				// Responses are matched by string and number ids only (TryGetResponseId). Requests with another
				// id are still forwarded, but not tracked: the daemon answers them, and nothing fails them later.
				if (Id.IsValid() && Id->Type != EJson::String && Id->Type != EJson::Number)
				{
					Id.Reset();
				}
			}

			if (Method == TEXT("initialize") && Id.IsValid())
			{
				// Static, so a slow daemon start never counts against the client's startup timeout.
				TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
				Response->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
				Response->SetField(TEXT("id"), Id);
				Response->SetObjectField(TEXT("result"), MakeInitializeResult());
				WriteStdoutLine(SerializeMessage(Response));
				continue;
			}
			if (Method == TEXT("notifications/initialized"))
			{
				continue;
			}

			{
				FScopeLock ScopeLock(&Lock);
				if (Method == TEXT("notifications/cancelled"))
				{
					TSharedPtr<FJsonValue> RequestId;
					const TSharedPtr<FJsonObject>* Params = nullptr;
					if (Message->TryGetObjectField(TEXT("params"), Params))
					{
						RequestId = (*Params)->TryGetField(TEXT("requestId"));
					}
					if (RequestId.IsValid())
					{
						const auto IsCancelled = [&RequestId](const TSharedPtr<FJsonValue>& RequestIdInList)
						{
							return RequestIdInList.IsValid() && IsSameRequestId(*RequestIdInList, *RequestId);
						};
						// Not sent yet: dropped here.
						if (Outbox.RemoveAll([&IsCancelled](const FOutgoing& Outgoing) { return IsCancelled(Outgoing.Id); }) > 0)
						{
							FString RequestIdText;
							RequestId->TryGetString(RequestIdText);
							McpLog(FString::Printf(TEXT("Proxy: notifications/cancelled for request %s: dropped the request before sending it"), *RequestIdText));
							continue;
						}
						// Sent: the daemon gets the cancel, and sends no response, so the request is no longer in flight.
						InFlight.RemoveAll(IsCancelled);
					}
					Outbox.Add({ Line, nullptr });
				}
				else
				{
					// Unparsable lines go to the daemon too, which answers them with a parse error.
					Outbox.Add({ Line, Method.IsEmpty() ? nullptr : Id });
				}
			}
			WakeEvent->Trigger();
		}

		{
			FScopeLock ScopeLock(&Lock);
			bStdinClosed = true;
		}
		WakeEvent->Trigger();
	}

	void FStdioProxy::ReadDaemon()
	{
		std::string Line;
		while (Socket->ReadLine(Line))
		{
			WriteStdoutUtf8Line(Line.data(), static_cast<int32>(Line.size()));

			TSharedPtr<FJsonValue> Id;
			if (TryGetResponseId(Line, Id))
			{
				FScopeLock ScopeLock(&Lock);
				const int32 Index = InFlight.IndexOfByPredicate([&Id](const TSharedPtr<FJsonValue>& InFlightId) { return IsSameRequestId(*InFlightId, *Id); });
				if (Index != INDEX_NONE)
				{
					InFlight.RemoveAt(Index);
				}
			}
		}
		bDaemonReaderDone = true;
		WakeEvent->Trigger();
	}

	bool FStdioProxy::Connect()
	{
		// Checked before the state file is read: in a directory that others can write, anyone could plant a
		// state file, with tokens of their own, that sends this proxy to their process.
		if (!McpHost::EnsurePrivateDirectory(StateDirectory))
		{
			McpLog(FString::Printf(TEXT("Proxy: the state directory %s must be a directory of this user that only this user can open"), *StateDirectory));
			return false;
		}

		FString Error;
		// Set once a listener lets a hello go unanswered for the whole timeout (see TryConnect). The retries below
		// then wait for the state file of the daemon this proxy starts instead of waiting on that listener again.
		TOptional<McpHost::FDaemonState> Silent;
		Socket = TryConnect(Error, Silent);
		if (Socket.IsValid())
		{
			return true;
		}

		if (!StartDaemon())
		{
			McpLog(FString::Printf(TEXT("Proxy: could not start the daemon (%s)"), FPlatformProcess::ExecutablePath()));
			return false;
		}

		// The daemon writes the state file once it listens. If another proxy started one at the same
		// time, ours exits and the other one's state file appears instead.
		const double DeadlineSeconds = FPlatformTime::Seconds() + DaemonStartTimeoutSeconds;
		while (FPlatformTime::Seconds() < DeadlineSeconds)
		{
			ExitIfOrphaned();
			FPlatformProcess::Sleep(ConnectRetrySeconds);
			Socket = TryConnect(Error, Silent);
			if (Socket.IsValid())
			{
				return true;
			}
		}
		McpLog(FString::Printf(TEXT("Proxy: no daemon accepted a connection within %.0f s (%s); daemon log: %s"), DaemonStartTimeoutSeconds, *Error, *DaemonLogPath));
		return false;
	}

	TUniquePtr<McpHost::FLineSocket> FStdioProxy::TryConnect(FString& OutError, TOptional<McpHost::FDaemonState>& InOutSilent) const
	{
		McpHost::FDaemonState DaemonState;
		if (!McpHost::ReadStateFile(StateFilePath, DaemonState))
		{
			OutError = TEXT("no daemon state file");
			return nullptr;
		}
		if (DaemonState.BuildId != Hello.BuildId)
		{
			OutError = FString::Printf(TEXT("the state file is for build %s"), *DaemonState.BuildId);
			return nullptr;
		}
		// Still the state file of the listener that let a hello go unanswered: the new daemon has not replaced it yet.
		if (InOutSilent.IsSet() && IsSameDaemonState(InOutSilent.GetValue(), DaemonState))
		{
			OutError = FString::Printf(TEXT("no hello reply on port %d"), DaemonState.Port);
			return nullptr;
		}
		// Left by a daemon that crashed. On Windows a connection to a closed loopback port takes about 2 s to fail.
		if (!FPlatformProcess::IsApplicationRunning(DaemonState.ProcessId))
		{
			OutError = FString::Printf(TEXT("the daemon of the state file (process %u) is gone"), DaemonState.ProcessId);
			return nullptr;
		}

		TUniquePtr<McpHost::FLineSocket> NewSocket = McpHost::FLineSocket::Connect(DaemonState.Port);
		if (!NewSocket.IsValid())
		{
			OutError = FString::Printf(TEXT("nothing listens on port %d"), DaemonState.Port);
			return nullptr;
		}

		McpHost::FHello ConnectionHello = Hello;
		ConnectionHello.Token = DaemonState.Token;
		std::string Reply;
		const double HelloSentSeconds = FPlatformTime::Seconds();
		if (!NewSocket->WriteLine(McpHost::MakeHelloLine(ConnectionHello)) || !NewSocket->ReadLine(Reply, HelloReplyTimeoutSeconds, McpHost::MaxHelloLineBytes))
		{
			// A daemon of this build answers at once, from a thread of the connection's own, also while it runs a
			// long request. A listener that lets the whole timeout pass is something else (a crashed daemon's port,
			// taken by another program), and the caller does not wait on it again; one that closes the connection
			// sooner (a daemon that is shutting down, say) is tried again.
			if (FPlatformTime::Seconds() - HelloSentSeconds >= HelloReplyTimeoutSeconds - 1.0)
			{
				InOutSilent = DaemonState;
			}
			OutError = FString::Printf(TEXT("no hello reply on port %d"), DaemonState.Port);
			return nullptr;
		}
		if (!McpHost::ParseHelloReplyLine(UTF8_TO_TCHAR(Reply.c_str()), DaemonState.DaemonToken, OutError))
		{
			OutError = FString::Printf(TEXT("hello rejected: %s"), *OutError);
			return nullptr;
		}
		return NewSocket;
	}

	bool FStdioProxy::StartDaemon()
	{

		UE::HAL::FProcessStartInfo StartInfo;
		StartInfo.Uri = FPlatformProcess::ExecutablePath();
		StartInfo.Arguments = TEXT("-mcp-daemon");
		StartInfo.WorkingDirectory = *StateDirectory;
		// Detached, hidden and without inherited handles, so it outlives the proxy and holds none of the client's pipes.
		StartInfo.bDetached = true;
		StartInfo.bHidden = true;
		// Windows: outside the client's job object, if it has one that allows it.
		StartInfo.bBreakawayFromJob = true;
		TTuple<FProcHandle, UE::HAL::EProcessId> Process = FPlatformProcess::CreateProc(StartInfo);
		if (!Process.Get<0>().IsValid())
		{
			StartInfo.bBreakawayFromJob = false;
			Process = FPlatformProcess::CreateProc(StartInfo);
		}

		FProcHandle& Handle = Process.Get<0>();
		if (!Handle.IsValid())
		{
			return false;
		}
		McpLog(FString::Printf(TEXT("Proxy: started daemon process %u"), static_cast<uint32>(Process.Get<1>())));
		FPlatformProcess::CloseProc(Handle);
		return true;
	}

	void FStdioProxy::ExitIfOrphaned()
	{
		if (!ParentWatch.IsParentAlive())
		{
			McpLog(TEXT("Proxy: the process that started it is gone; exiting"));
			// The stdin thread may be blocked in a read that never returns.
			FPlatformMisc::RequestExit(/*Force*/ true, TEXT("UnrealInsightsMCP proxy orphaned"));
		}
	}

	void FStdioProxy::FailRequests(const TArray<TSharedPtr<FJsonValue>>& Ids, const FString& Message)
	{
		for (const TSharedPtr<FJsonValue>& Id : Ids)
		{
			WriteStdoutLine(SerializeMessage(MakeErrorResponse(Id, DaemonUnavailableErrorCode, Message)));
		}
	}
}

int32 RunStdioProxy()
{
	FStdioProxy Proxy;
	return Proxy.Run();
}
