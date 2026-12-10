// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IpConnection.h"
#include "PlayFabPartyNetConnection.generated.h"

//class FInternetAddr;

UCLASS(Transient, Config=Engine)
class UPlayFabPartyNetConnection
	: public UIpConnection
{
	GENERATED_BODY()

public:
	explicit UPlayFabPartyNetConnection(const FObjectInitializer& ObjectInitializer);

	//~ Begin NetConnection Interface
	virtual void InitLocalConnection(UNetDriver* InDriver, FSocket* InSocket, const FURL& InURL, EConnectionState InState, int32 InMaxPacket = 0, int32 InPacketOverhead = 0) override;
	virtual void InitRemoteConnection(UNetDriver* InDriver, FSocket* InSocket, const FURL& InURL, const FInternetAddr& InRemoteAddr, EConnectionState InState, int32 InMaxPacket = 0, int32 InPacketOverhead = 0) override;
	//~ End NetConnection Interface
};
