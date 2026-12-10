// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HttpListener.h"
#include "HttpConnection.h"
#include "HttpRequestHandler.h"
#include "HttpRouter.h"
#include "HttpServerConfig.h"

#include "Sockets.h"
#include "Stats/Stats.h"
#include "IPAddress.h"
#include "Templates/UnrealTemplate.h"

DEFINE_LOG_CATEGORY(LogHttpListener)

FHttpListener::FHttpListener(uint32 InListenPort)
{ 
	check(InListenPort > 0);
	ListenPort = InListenPort;
	Router = MakeShared<FHttpRouter>();
}

FHttpListener::~FHttpListener() 
{ 
	check(!ListenSocket);
	check(!bIsListening);

	const bool bRequestGracefulExit = false;
	for (const auto& Connection : Connections)
	{
		Connection->RequestDestroy(bRequestGracefulExit);
	}
	Connections.Empty();
}

// --------------------------------------------------------------------------------------------
// Public Interface
// --------------------------------------------------------------------------------------------
bool FHttpListener::StartListening()
{
	check(!ListenSocket);
	check(!bIsListening);

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (nullptr == SocketSubsystem)
	{
		UE_LOGF(LogHttpListener, Error, 
			"HttpListener - SocketSubsystem Initialization Failed");
		return false;
	}

	TSharedRef<FInternetAddr> BindAddress = SocketSubsystem->CreateInternetAddr();
	Config = FHttpServerConfig::GetListenerConfig(ListenPort);
	if (0 == Config.BindAddress.Compare(TEXT("any"), ESearchCase::IgnoreCase))
	{
		BindAddress->SetAnyAddress();
	}
	else if (0 == Config.BindAddress.Compare(TEXT("localhost"), ESearchCase::IgnoreCase))
	{
		BindAddress->SetLoopbackAddress();
	}
	else
	{
		bool bIsValidAddress = false;
		BindAddress->SetIp(*(Config.BindAddress), bIsValidAddress);
		if (!bIsValidAddress)
		{
			UE_LOGF(LogHttpListener, Error,
				"HttpListener detected invalid bind address (%ls:%u)",
				*Config.BindAddress, ListenPort);
			return false;
		}
	}

	if (!BindAddress->IsPortValid(ListenPort))
	{
		UE_LOGF(LogHttpListener, Error,
			"HttpListener detected invalid port %u",
			ListenPort);
		return false;
	}
	BindAddress->SetPort(ListenPort);

	FUniqueSocket NewSocket = SocketSubsystem->CreateUniqueSocket(NAME_Stream, TEXT("HttpListenerSocket"),
		BindAddress->GetProtocolType());
	if (!NewSocket)
	{
		UE_LOGF(LogHttpListener, Error,
			"HttpListener - Unable to allocate stream socket");
		return false;
	}

	NewSocket->SetNonBlocking(true);

	if (Config.bReuseAddressAndPort)
	{
		NewSocket->SetReuseAddr(true);
	}

	if (!NewSocket->Bind(*BindAddress))
	{
		UE_LOGF(LogHttpListener, Error, 
		"HttpListener unable to bind to %ls",
			*BindAddress->ToString(true));
		return false;
	}

	int32 ActualBufferSize;
	NewSocket->SetSendBufferSize(Config.BufferSize, ActualBufferSize);
	if (ActualBufferSize < Config.BufferSize)
	{
		UE_LOGF(LogHttpListener, Log, 
			"HttpListener unable to set desired buffer size (%d): Limited to %d",
			Config.BufferSize, ActualBufferSize);
	}

	if (!NewSocket->Listen(Config.ConnectionsBacklogSize))
	{
		UE_LOGF(LogHttpListener, Error, 
			"HttpListener unable to listen on socket");
		return false;
	}

	bIsListening = true;
	ListenSocket = MoveTemp(NewSocket);
	UE_LOGF(LogHttpListener, Log, 
		"Created new HttpListener on %ls", 
		*BindAddress->ToString(true));
	return true;
}

void FHttpListener::StopListening(bool bDeferActiveConnectionClose)
{
	// Tear down our top-level listener first
	if (ListenSocket)
	{
		UE_LOGF(LogHttpListener, Log,
			"HttpListener stopping listening on Port %u", ListenPort);

		ListenSocket.Reset();
	}
	bIsListening = false;

	for (const auto& Connection : Connections)
	{
		Connection->RequestDestroy(bDeferActiveConnectionClose);
	}
	if (!bDeferActiveConnectionClose && TickDepth == 0)
	{
		Connections.Empty();
	}
}

void FHttpListener::Tick(float DeltaTime)
{
	if (!bIsListening)
	{
		return;
	}

	TGuardValue<int32> TickDepthGuard(TickDepth, TickDepth + 1);

	// Accept new connections
	AcceptConnections();

	// Tick Connections
	TickConnections(DeltaTime);

	// Only the outermost frame may delete. The pool holds the sole strong reference, so a nested reap frees a connection whose own Tick may be on the stack, and its swap-remove would also move an untested element behind the outer walk's cursor.
	if (TickDepth == 1)
	{
		RemoveDestroyedConnections();
	}
}

bool FHttpListener::HasPendingConnections() const 
{
	for (const auto& Connection : Connections)
	{
		switch (Connection->GetState())
		{
		case EHttpConnectionState::Reading:
		case EHttpConnectionState::AwaitingProcessing:
		case EHttpConnectionState::Writing:
			return true;
		}
	}
	return false;
}

// --------------------------------------------------------------------------------------------
// Private Implementation
// --------------------------------------------------------------------------------------------
void FHttpListener::AcceptConnections()
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpListener_AcceptConnections);
	check(ListenSocket);

	for (int32 i = 0; i < Config.MaxConnectionsAcceptPerFrame; ++i)
	{
		// Check pending prior to Accept()ing
		bool bHasPendingConnection = false;
		if (!ListenSocket->HasPendingConnection(bHasPendingConnection))
		{
			UE_LOGF(LogHttpListener, 
				Error, "ListenSocket failed to query pending connection");
			return;
		}

		if (bHasPendingConnection)
		{
			FSocket* IncomingConnection = ListenSocket->Accept(TEXT("HttpRequest"));

			if (nullptr == IncomingConnection)
			{
				ESocketErrors ErrorCode = ESocketErrors::SE_NO_ERROR;
				FString ErrorStr = "SocketSubsystem Unavialble";

				ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
				if (SocketSubsystem)
				{
					ErrorCode = SocketSubsystem->GetLastErrorCode();
					ErrorStr = SocketSubsystem->GetSocketError();
				}
				UE_LOGF(LogHttpListener, Error,
					"Error accepting expected connection [%d] %ls", (int32)ErrorCode, *ErrorStr);
				return;
			}

			IncomingConnection->SetNonBlocking(true);
			TSharedPtr<FHttpConnection> Connection = 
				MakeShared<FHttpConnection>(IncomingConnection, Router, ListenPort, NumConnectionsAccepted++);
			Connections.Add(Connection);
		}
	}
}

void FHttpListener::TickConnections(float DeltaTime)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpListener_TickConnections);

	// Indexed rather than ranged-for, and holding a raw pointer rather than a reference, because a handler that pumps the engine loop re-enters here and appends, which reallocates.
	for (int32 ConnectionIndex = 0; ConnectionIndex < Connections.Num(); ++ConnectionIndex)
	{
		FHttpConnection* Connection = Connections[ConnectionIndex].Get();
		check(Connection != nullptr);

		switch (Connection->GetState())
		{
		case EHttpConnectionState::AwaitingRead:
		case EHttpConnectionState::Reading:
		// Ticked so an opted-in route's parked handler learns the peer left, which no write would reveal here.
		case EHttpConnectionState::AwaitingProcessing:
			Connection->Tick(DeltaTime);
			break;
		}
	}

	for (int32 ConnectionIndex = 0; ConnectionIndex < Connections.Num(); ++ConnectionIndex)
	{
		FHttpConnection* Connection = Connections[ConnectionIndex].Get();
		check(Connection != nullptr);

		switch (Connection->GetState())
		{
		case EHttpConnectionState::Writing:
			Connection->Tick(DeltaTime);
			break;
		}
	}
}

void FHttpListener::RemoveDestroyedConnections()
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpListener_RemoveDestroyedConnections);

	// Enforced rather than assumed, because reaping from a nested tick frees a connection whose own Tick is on the stack below the handler that pumped.
	check(TickDepth == 1);

	// Not shrinking, because the pool oscillates and a realloc on every sweep would cost more than the slack.
	Connections.RemoveAllSwap([](const TSharedPtr<FHttpConnection>& Connection)
	{
		return EHttpConnectionState::Destroyed == Connection->GetState();
	}, EAllowShrinking::No);
}
