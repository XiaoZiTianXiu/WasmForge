// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineBeaconClient.h"
#include "TestBeaconClient.generated.h"

#define UE_API ONLINESUBSYSTEMUTILS_API

/**
 * A beacon client used for making reservations with an existing game session
 */
UCLASS(MinimalAPI, transient, notplaceable, config=Engine)
class ATestBeaconClient : public AOnlineBeaconClient
{
	GENERATED_UCLASS_BODY()

	//~ Begin AOnlineBeaconClient Interface
	UE_DEPRECATED_OVERRIDE(5.7, "Deprecated - Move to OnFailure(FBeaconFailureContext).")
	UE_API virtual void OnFailure() override;
	//~ End AOnlineBeaconClient Interface

	/** Send a ping RPC to the client */
	UFUNCTION(client, reliable)
	UE_API virtual void ClientPing();

	/** Send a pong RPC to the host */
	UFUNCTION(server, reliable, WithValidation)
	UE_API virtual void ServerPong();
};

#undef UE_API
