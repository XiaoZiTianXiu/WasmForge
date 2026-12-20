// Copyright Epic Games, Inc. All Rights Reserved.

#include "WasmWebRTCNetConnection.h"
#include "WasmWebRTCNetDriver.h"
#include "WasmWebRTCNetLog.h"
#include "InternetAddrWebRTC.h"
#include "SocketWebRTC.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WasmWebRTCNetConnection)

UWasmWebRTCNetConnection::UWasmWebRTCNetConnection(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UWasmWebRTCNetConnection::InitLocalConnection(UNetDriver* InDriver, FSocket* InSocket, const FURL& InURL, EConnectionState InState, int32 InMaxPacket, int32 InPacketOverhead)
{
	const UWasmWebRTCNetDriver* WebRTCDriver = Cast<UWasmWebRTCNetDriver>(InDriver);
	bIsPassthrough = WebRTCDriver ? WebRTCDriver->bIsPassthrough : !UWasmWebRTCNetDriver::IsWebRTCURL(InURL);
	bHasWebRTCSession = !bIsPassthrough;

	if (bHasWebRTCSession)
	{
		DisableAddressResolution();
	}

	Super::InitLocalConnection(InDriver, InSocket, InURL, InState, InMaxPacket, InPacketOverhead);

	if (bHasWebRTCSession && InSocket != nullptr && RemoteAddr.IsValid())
	{
		// Start WebRTC signaling & SDP offer immediately instead of waiting for the first handshake packet.
		InSocket->Connect(*RemoteAddr);
	}
}

void UWasmWebRTCNetConnection::InitRemoteConnection(UNetDriver* InDriver, FSocket* InSocket, const FURL& InURL, const FInternetAddr& InRemoteAddr, EConnectionState InState, int32 InMaxPacket, int32 InPacketOverhead)
{
	const UWasmWebRTCNetDriver* WebRTCDriver = Cast<UWasmWebRTCNetDriver>(InDriver);
	bIsPassthrough = WebRTCDriver ? WebRTCDriver->bIsPassthrough : true;
	bHasWebRTCSession = !bIsPassthrough;

	if (bHasWebRTCSession)
	{
		DisableAddressResolution();
	}

	Super::InitRemoteConnection(InDriver, InSocket, InURL, InRemoteAddr, InState, InMaxPacket, InPacketOverhead);
}

void UWasmWebRTCNetConnection::CleanUp()
{
	// Capture socket & remote address before UIpConnection::CleanUp resets SocketPrivate.
	FSocket* CurSocket = GetSocket();
	TSharedPtr<FInternetAddr> SavedRemoteAddr = RemoteAddr;
	const bool bShouldCloseWebRTC = bHasWebRTCSession;
	bHasWebRTCSession = false;

	Super::CleanUp();

	if (bShouldCloseWebRTC && CurSocket != nullptr && SavedRemoteAddr.IsValid())
	{
		static_cast<FSocketWebRTC*>(CurSocket)->ClosePeer(*SavedRemoteAddr);
	}
}

void UWasmWebRTCNetConnection::DestroyWebRTCConnection()
{
	if (!bHasWebRTCSession)
	{
		return;
	}
	bHasWebRTCSession = false;

	FSocket* CurSocket = GetSocket();
	if (CurSocket != nullptr && RemoteAddr.IsValid())
	{
		static_cast<FSocketWebRTC*>(CurSocket)->ClosePeer(*RemoteAddr);
	}
}
