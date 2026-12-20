// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IpNetDriver.h"
#include "WasmWebRTCNetDriver.generated.h"

#define UE_API WASMWEBRTCNET_API

class ISocketSubsystem;

/**
 * NetDriver providing unreliable RTCDataChannel client transport and Browser P2P Listen Server hosting on Wasm.
 * Falls back transparently to the platform socket subsystem for non-WebRTC URLs.
 */
UCLASS(MinimalAPI, Transient, Config=Engine)
class UWasmWebRTCNetDriver : public UIpNetDriver
{
	GENERATED_BODY()

public:
	UE_API UWasmWebRTCNetDriver(const FObjectInitializer& ObjectInitializer);

	//~ Begin UNetDriver Interface
	UE_API virtual bool IsAvailable() const override;
	UE_API virtual bool InitBase(bool bInitAsClient, FNetworkNotify* InNotify, const FURL& URL, bool bReuseAddressAndPort, FString& Error) override;
	UE_API virtual bool InitConnect(FNetworkNotify* InNotify, const FURL& ConnectURL, FString& Error) override;
	UE_API virtual bool InitListen(FNetworkNotify* InNotify, FURL& LocalURL, bool bReuseAddressAndPort, FString& Error) override;
	UE_API virtual ISocketSubsystem* GetSocketSubsystem() override;
	UE_API virtual bool IsNetResourceValid() override;
	UE_API virtual int GetClientPort() override;
	UE_API virtual void Shutdown() override;
	//~ End UNetDriver Interface

	/** Returns true when URL targets the WebRTC transport (webrtc://, webrtc:, or ?webrtc). */
	static UE_API bool IsWebRTCURL(const FURL& InURL);

public:
	/** True when this driver is passing through to the default platform socket subsystem. */
	UPROPERTY()
	bool bIsPassthrough = false;

	/** When true, connects and listens use WebRTC even without an explicit webrtc:// scheme. */
	UPROPERTY(Config)
	bool bUseWebRTCByDefault = false;

	/** Default room identifier used when hosting a browser P2P listen server without a ?room= URL option. */
	UPROPERTY(Config)
	FString DefaultRoomId;
};

#undef UE_API
