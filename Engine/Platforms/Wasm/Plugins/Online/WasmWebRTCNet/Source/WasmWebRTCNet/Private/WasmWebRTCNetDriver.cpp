// Copyright Epic Games, Inc. All Rights Reserved.

#include "WasmWebRTCNetDriver.h"
#include "WasmWebRTCNetConnection.h"
#include "WasmWebRTCNetLog.h"
#include "WasmWebRTCNetModule.h"
#include "InternetAddrWebRTC.h"
#include "SocketSubsystemWebRTC.h"
#include "SocketWebRTC.h"

#include "Engine/Engine.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WasmWebRTCNetDriver)

UWasmWebRTCNetDriver::UWasmWebRTCNetDriver(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	if (NetConnectionClassName.IsEmpty())
	{
		NetConnectionClassName = TEXT("/Script/WasmWebRTCNet.WasmWebRTCNetConnection");
	}
}

bool UWasmWebRTCNetDriver::IsWebRTCURL(const FURL& InURL)
{
	return InURL.Protocol.Equals(TEXT("webrtc"), ESearchCase::IgnoreCase)
		|| InURL.Host.StartsWith(TEXT("webrtc://"), ESearchCase::IgnoreCase)
		|| InURL.Host.StartsWith(TEXT("webrtc:"), ESearchCase::IgnoreCase)
		|| InURL.HasOption(TEXT("webrtc"));
}

bool UWasmWebRTCNetDriver::IsAvailable() const
{
	if (IsRunningDedicatedServer())
	{
		return false;
	}
	return ISocketSubsystem::Get(WASM_WEBRTC_SOCKETSUBSYSTEM) != nullptr;
}

ISocketSubsystem* UWasmWebRTCNetDriver::GetSocketSubsystem()
{
	if (bIsPassthrough)
	{
		return ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	}
	return ISocketSubsystem::Get(WASM_WEBRTC_SOCKETSUBSYSTEM);
}

bool UWasmWebRTCNetDriver::IsNetResourceValid()
{
	FSocket* CurSocket = GetSocket();
	if (CurSocket == nullptr)
	{
		return false;
	}
	if (bIsPassthrough)
	{
		return true;
	}
	return CurSocket->GetConnectionState() != SCS_ConnectionError;
}

int UWasmWebRTCNetDriver::GetClientPort()
{
	if (bIsPassthrough)
	{
		return Super::GetClientPort();
	}
	// Let FSocketWebRTC::Bind assign an ephemeral virtual port.
	return 0;
}

bool UWasmWebRTCNetDriver::InitBase(bool bInitAsClient, FNetworkNotify* InNotify, const FURL& URL, bool bReuseAddressAndPort, FString& Error)
{
	if (!bIsPassthrough)
	{
		SetSupportsRecreateSocket(false);
	}
	return Super::InitBase(bInitAsClient, InNotify, URL, bReuseAddressAndPort, Error);
}

bool UWasmWebRTCNetDriver::InitConnect(FNetworkNotify* InNotify, const FURL& ConnectURL, FString& Error)
{
	const bool bUseWebRTC = IsAvailable() && (IsWebRTCURL(ConnectURL) || bUseWebRTCByDefault) && !ConnectURL.HasOption(TEXT("bUseGateway"));
	bIsPassthrough = !bUseWebRTC;

	if (bIsPassthrough)
	{
		UE_LOG(LogWasmWebRTCNet, Verbose, TEXT("WasmWebRTCNetDriver passing through InitConnect to platform socket subsystem (%s)"), *ConnectURL.ToString());
		return Super::InitConnect(InNotify, ConnectURL, Error);
	}

	UE_LOG(LogWasmWebRTCNet, Log, TEXT("WasmWebRTCNetDriver initializing WebRTC client connection (%s)"), *ConnectURL.ToString());
	return Super::InitConnect(InNotify, ConnectURL, Error);
}

bool UWasmWebRTCNetDriver::InitListen(FNetworkNotify* InNotify, FURL& LocalURL, bool bReuseAddressAndPort, FString& Error)
{
	const bool bUseWebRTC = IsAvailable() && !LocalURL.HasOption(TEXT("bUseGateway")) && !LocalURL.HasOption(TEXT("bIsLanMatch"));
	bIsPassthrough = !bUseWebRTC;

	if (bIsPassthrough)
	{
		UE_LOG(LogWasmWebRTCNet, Verbose, TEXT("WasmWebRTCNetDriver passing through InitListen to platform socket subsystem (%s)"), *LocalURL.ToString());
		return Super::InitListen(InNotify, LocalURL, bReuseAddressAndPort, Error);
	}

	UE_LOG(LogWasmWebRTCNet, Log, TEXT("WasmWebRTCNetDriver initializing browser P2P listen server (%s)"), *LocalURL.ToString());

	if (!Super::InitListen(InNotify, LocalURL, bReuseAddressAndPort, Error))
	{
		return false;
	}

	FSocket* CurSocket = GetSocket();
	if (CurSocket == nullptr)
	{
		Error = TEXT("WasmWebRTCNetDriver: missing bound socket after InitListen");
		return false;
	}

	FSocketWebRTC* WebRTCSocket = static_cast<FSocketWebRTC*>(CurSocket);
	const TCHAR* RoomOpt = LocalURL.GetOption(TEXT("room="), nullptr);
	FString ResolvedRoom = RoomOpt ? FString(RoomOpt) : DefaultRoomId;
	if (ResolvedRoom.IsEmpty())
	{
		ResolvedRoom = FString::Printf(TEXT("room-%d"), LocalURL.Port);
	}
	WebRTCSocket->SetRoomId(ResolvedRoom);

	if (!WebRTCSocket->Listen(64))
	{
		Error = FString::Printf(TEXT("WasmWebRTCNetDriver: failed to start WebRTC listen server for room '%s'"), *ResolvedRoom);
		UE_LOG(LogWasmWebRTCNet, Warning, TEXT("%s"), *Error);
		return false;
	}

	UE_LOG(LogWasmWebRTCNet, Log, TEXT("WasmWebRTCNetDriver browser P2P listen server active (room='%s', port=%d)"), *ResolvedRoom, LocalURL.Port);
	return true;
}

void UWasmWebRTCNetDriver::Shutdown()
{
	if (!bIsPassthrough)
	{
		if (UWasmWebRTCNetConnection* WebRTCServerConn = Cast<UWasmWebRTCNetConnection>(ServerConnection))
		{
			WebRTCServerConn->DestroyWebRTCConnection();
		}
		for (UNetConnection* Client : ClientConnections)
		{
			if (UWasmWebRTCNetConnection* WebRTCClient = Cast<UWasmWebRTCNetConnection>(Client))
			{
				WebRTCClient->DestroyWebRTCConnection();
			}
		}
	}

	Super::Shutdown();
}
