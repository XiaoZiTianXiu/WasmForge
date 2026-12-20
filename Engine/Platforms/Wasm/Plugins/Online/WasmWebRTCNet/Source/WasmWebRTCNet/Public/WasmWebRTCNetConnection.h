// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IpConnection.h"
#include "WasmWebRTCNetConnection.generated.h"

#define UE_API WASMWEBRTCNET_API

/**
 * NetConnection paired with UWasmWebRTCNetDriver for client and browser P2P listen server peers.
 */
UCLASS(MinimalAPI, Transient, Config=Engine)
class UWasmWebRTCNetConnection : public UIpConnection
{
	GENERATED_BODY()

public:
	UE_API explicit UWasmWebRTCNetConnection(const FObjectInitializer& ObjectInitializer);

	//~ Begin UNetConnection Interface
	UE_API virtual void InitLocalConnection(UNetDriver* InDriver, FSocket* InSocket, const FURL& InURL, EConnectionState InState, int32 InMaxPacket = 0, int32 InPacketOverhead = 0) override;
	UE_API virtual void InitRemoteConnection(UNetDriver* InDriver, FSocket* InSocket, const FURL& InURL, const FInternetAddr& InRemoteAddr, EConnectionState InState, int32 InMaxPacket = 0, int32 InPacketOverhead = 0) override;
	UE_API virtual void CleanUp() override;
	//~ End UNetConnection Interface

	/** Closes the underlying WebRTC peer connection associated with this NetConnection. */
	UE_API void DestroyWebRTCConnection();

public:
	bool bIsPassthrough = false;

protected:
	bool bHasWebRTCSession = false;
};

#undef UE_API
