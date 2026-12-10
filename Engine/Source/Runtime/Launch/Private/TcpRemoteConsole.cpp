// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TcpRemoteConsole.h"

#if WITH_TCP_REMOTE_CONSOLE

#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "Common/TcpListener.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/ThreadSafeCounter.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "IPAddress.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "SocketTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogTcpRemoteConsole, Log, All);

static constexpr uint16 GDefaultRemoteConsolePort = 4600;
static constexpr double GHandshakeReadTimeoutSeconds = 5.0;
static constexpr double GSendTimeoutSeconds = 2.0;
static constexpr double GSendRetryIntervalSeconds = 0.05;
static constexpr double GListenerAcceptPollSeconds = 0.5;
static constexpr double GWorkerDrainTimeoutSeconds = 2.0;
static constexpr double GWorkerDrainPollSeconds = 0.01;
static constexpr int32 GHandshakeReadBufferSize = 2048;

/** Active client sockets. */
static FCriticalSection GActiveSocketsLock;
static TSet<FSocket*> GActiveSockets;

/** In-flight worker count. */
static FThreadSafeCounter GActiveWorkerCount;

static FTcpListener* GTcpListener = nullptr;

static void RegisterActiveSocket(FSocket* Socket)
{
	FScopeLock Lock(&GActiveSocketsLock);
	GActiveSockets.Add(Socket);
}

static void UnregisterActiveSocket(FSocket* Socket)
{
	FScopeLock Lock(&GActiveSocketsLock);
	GActiveSockets.Remove(Socket);
}

static void ShutdownActiveSockets()
{
	TArray<FSocket*> Sockets;
	{
		FScopeLock Lock(&GActiveSocketsLock);
		Sockets = GActiveSockets.Array();
		GActiveSockets.Reset();
	}
	for (FSocket* Socket : Sockets)
	{
		Socket->Shutdown(ESocketShutdownMode::ReadWrite);
	}
}

FTcpRemoteConsoleTransport::FTcpRemoteConsoleTransport(FSocket* InSocket)
	: Socket(InSocket)
{
	check(InSocket != nullptr);
}

void FTcpRemoteConsoleTransport::PushBack(const char* Buffer, int32 BufferSize)
{
	if (Buffer != nullptr && BufferSize > 0)
	{
		PushBackData.Append(Buffer, BufferSize);
	}
}

bool FTcpRemoteConsoleTransport::Send(const char* Buffer, int32 BufferSize)
{
	if (!IsValid())
	{
		return false;
	}
	if (Buffer == nullptr || BufferSize <= 0)
	{
		return BufferSize == 0;
	}

	const double Deadline = FPlatformTime::Seconds() + GSendTimeoutSeconds;

	int32 TotalSent = 0;
	while (TotalSent < BufferSize)
	{
		int32 Sent = 0;
		const bool bOk = Socket->Send(reinterpret_cast<const uint8*>(Buffer) + TotalSent,
			BufferSize - TotalSent, Sent);
		if (!bOk)
		{
			return false;
		}
		if (Sent > 0)
		{
			TotalSent += Sent;
			continue;
		}
		// Sent == 0 on a non-blocking socket means buffer full; wait briefly and retry.
		if (FPlatformTime::Seconds() >= Deadline)
		{
			return false;
		}
		Socket->Wait(ESocketWaitConditions::WaitForWrite, FTimespan::FromSeconds(GSendRetryIntervalSeconds));
	}
	return true;
}

int32 FTcpRemoteConsoleTransport::Recv(char* Buffer, int32 BufferSize, int32 TimeoutMs)
{
	if (!IsValid() || Buffer == nullptr || BufferSize <= 0)
	{
		return -1;
	}

	if (PushBackData.Num() > 0)
	{
		const int32 ToRead = FMath::Min(BufferSize, PushBackData.Num());
		FMemory::Memcpy(Buffer, PushBackData.GetData(), ToRead);
		PushBackData.RemoveAt(0, ToRead);
		return ToRead;
	}

	if (TimeoutMs >= 0)
	{
		const FTimespan WaitTime = FTimespan::FromSeconds(TimeoutMs / 1000.0);
		if (!Socket->Wait(ESocketWaitConditions::WaitForRead, WaitTime))
		{
			if (Socket->GetConnectionState() != SCS_Connected)
			{
				return -1;
			}
			return 0; // Timed out / no data.
		}
	}

	int32 BytesRead = 0;
	const bool bOk = Socket->Recv(reinterpret_cast<uint8*>(Buffer), BufferSize, BytesRead);
	if (!bOk)
	{
		return -1; // Hard error / connection closed.
	}
	if (BytesRead == 0)
	{
		return -1;
	}
	return BytesRead;
}

static void RunRemoteConsoleConnection(FSocket* ClientSocket, TArray<char> InitialData)
{
	ON_SCOPE_EXIT
	{
		ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		UnregisterActiveSocket(ClientSocket);
		ClientSocket->Close(); // Idempotent.
		if (SocketSubsystem != nullptr)
		{
			SocketSubsystem->DestroySocket(ClientSocket);
		}
	};

	FTcpRemoteConsoleTransport Transport(ClientSocket);
	if (InitialData.Num() > 0)
	{
		Transport.PushBack(InitialData.GetData(), InitialData.Num());
	}
	FRemoteConsoleServer::HandleConnection(Transport);
}

/** FTcpListener delegate. Called on the listener thread. */
static bool OnConnectionAccepted(FSocket* ClientSocket, const FIPv4Endpoint& RemoteEndpoint)
{
	ClientSocket->SetNonBlocking(false);

	// Peek bytes until we see a newline (handshake terminator) or hit the buffer/timeout.
	uint8 PeekBuf[GHandshakeReadBufferSize];
	int32 PeekedBytes = 0;
	bool bSawNewline = false;
	const double PeekDeadline = FPlatformTime::Seconds() + GHandshakeReadTimeoutSeconds;

	while (PeekedBytes < (int32)sizeof(PeekBuf))
	{
		const double RemainingSeconds = PeekDeadline - FPlatformTime::Seconds();
		if (RemainingSeconds <= 0.0)
		{
			UE_LOG(LogTcpRemoteConsole, Verbose,
				TEXT("Client %s: handshake read timed out, dropping."), *RemoteEndpoint.ToString());
			return false;
		}
		const FTimespan WaitTime = FTimespan::FromSeconds(RemainingSeconds);
		if (!ClientSocket->Wait(ESocketWaitConditions::WaitForRead, WaitTime))
		{
			UE_LOG(LogTcpRemoteConsole, Verbose,
				TEXT("Client %s: handshake wait failed, dropping."), *RemoteEndpoint.ToString());
			return false;
		}

		int32 Got = 0;
		if (!ClientSocket->Recv(PeekBuf + PeekedBytes, sizeof(PeekBuf) - PeekedBytes, Got) || Got <= 0)
		{
			UE_LOG(LogTcpRemoteConsole, Verbose,
				TEXT("Client %s: empty/failed handshake read, dropping."), *RemoteEndpoint.ToString());
			return false;
		}

		for (int32 i = PeekedBytes; i < PeekedBytes + Got; ++i)
		{
			if (PeekBuf[i] == '\n')
			{
				bSawNewline = true;
				break;
			}
		}
		PeekedBytes += Got;
		if (bSawNewline)
		{
			break;
		}
	}

	if (!bSawNewline)
	{
		UE_LOG(LogTcpRemoteConsole, Verbose,
			TEXT("Client %s: handshake exceeded %d bytes without newline, dropping."),
			*RemoteEndpoint.ToString(), GHandshakeReadBufferSize);
		return false;
	}

	FAnsiStringView PeekView(reinterpret_cast<const char*>(PeekBuf), PeekedBytes);
	if (!FRemoteConsoleServer::IsHandshake(PeekView))
	{
		UE_LOG(LogTcpRemoteConsole, Verbose,
			TEXT("Client %s: not a JSON handshake, dropping."), *RemoteEndpoint.ToString());
		return false;
	}

	// Hand off to a background thread that will block for the connection lifetime.
	TArray<char> InitialData;
	InitialData.Append(reinterpret_cast<const char*>(PeekBuf), PeekedBytes);

	RegisterActiveSocket(ClientSocket);

	GActiveWorkerCount.Increment();

	AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask,
		[ClientSocket, InitialData = MoveTemp(InitialData)]() mutable
		{
			ON_SCOPE_EXIT { GActiveWorkerCount.Decrement(); };
			RunRemoteConsoleConnection(ClientSocket, MoveTemp(InitialData));
		});

	UE_LOG(LogTcpRemoteConsole, Log,
		TEXT("Bidirectional remote console client connected from %s."), *RemoteEndpoint.ToString());

	return true; // We own the socket now.
}

static void StartListener()
{
	const TCHAR* CmdLine = FCommandLine::Get();
	// -RemoteConsoleIP=<addr|all> picks the bind address and flips RemoteConsole.Enable on.
	// Without it, the CVar's default (or .ini override) decides.
	FIPv4Address BindAddress(127, 0, 0, 1);
	{
		FString IPArg;
		if (FParse::Value(CmdLine, TEXT("-RemoteConsoleIP="), IPArg) && !IPArg.IsEmpty())
		{
			if (IPArg.Equals(TEXT("all"), ESearchCase::IgnoreCase))
			{
				BindAddress = FIPv4Address::Any;
			}
			else if (!FIPv4Address::Parse(IPArg, BindAddress))
			{
				UE_LOG(LogTcpRemoteConsole, Warning,
					TEXT("-RemoteConsoleIP=%s is not a valid IPv4 address; not starting."), *IPArg);
				return;
			}

			if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("RemoteConsole.Enable")))
			{
				CVar->Set(TEXT("1"), ECVF_SetByCommandline);
			}
		}
	}

	if (!FRemoteConsoleServer::IsEnabled())
	{
		UE_LOG(LogTcpRemoteConsole, Verbose,
			TEXT("Disabled (RemoteConsole.Enable=false; pass -RemoteConsoleIP=<addr> to enable)."));
		return;
	}

	uint16 Port = GDefaultRemoteConsolePort;
	{
		int32 PortArg = 0;
		if (FParse::Value(CmdLine, TEXT("-RemoteConsolePort="), PortArg) && PortArg > 0 && PortArg < 65536)
		{
			Port = static_cast<uint16>(PortArg);
		}
	}

	const FIPv4Endpoint Endpoint(BindAddress, Port);

	GTcpListener = new FTcpListener(Endpoint, FTimespan::FromSeconds(GListenerAcceptPollSeconds), /*bReusable=*/ true);

	if (GTcpListener->GetSocket() == nullptr)
	{
		UE_LOG(LogTcpRemoteConsole, Warning,
			TEXT("Failed to bind remote console listener on %s:%u (port in use?)."),
			*BindAddress.ToString(), Port);
		delete GTcpListener;
		GTcpListener = nullptr;
		return;
	}
	GTcpListener->OnConnectionAccepted().BindStatic(&OnConnectionAccepted);

	UE_LOG(LogTcpRemoteConsole, Log,
		TEXT("Listening on %s:%u (-RemoteConsoleIP=<addr|all> to bind elsewhere, -RemoteConsolePort=N to override)."),
		*BindAddress.ToString(), Port);

#if PLATFORM_ANDROID
	if (BindAddress == FIPv4Address(127, 0, 0, 1))
	{
		UE_LOG(LogTcpRemoteConsole, Log,
			TEXT("Loopback bind: connect from the host via 'adb forward tcp:%u tcp:%u'."), Port, Port);
	}
#endif
}

static void StopListener()
{
	if (GTcpListener != nullptr)
	{
		delete GTcpListener;
		GTcpListener = nullptr;
	}
	ShutdownActiveSockets();

	// Drain in-flight workers so DestroySocket runs while the socket subsystem is still alive.
	const double DrainDeadline = FPlatformTime::Seconds() + GWorkerDrainTimeoutSeconds;
	while (GActiveWorkerCount.GetValue() > 0 && FPlatformTime::Seconds() < DrainDeadline)
	{
		FPlatformProcess::Sleep(static_cast<float>(GWorkerDrainPollSeconds));
	}
	const int32 Stragglers = GActiveWorkerCount.GetValue();
	if (Stragglers > 0)
	{
		UE_LOG(LogTcpRemoteConsole, Warning,
			TEXT("%d remote console worker(s) still active after %.1fs drain timeout."),
			Stragglers, GWorkerDrainTimeoutSeconds);
	}
}

static struct FTcpRemoteConsoleLifecycle
{
	FTcpRemoteConsoleLifecycle()
	{
		FCoreDelegates::GetOnPostEngineInit().AddStatic(&StartListener);
		FCoreDelegates::OnPreExit.AddStatic(&StopListener);
	}
} GTcpRemoteConsoleLifecycle;

#endif // WITH_TCP_REMOTE_CONSOLE
