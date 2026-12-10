// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "E2EAcceptanceTests.h"

#include "E2ERPCDispatchTests.generated.h"

// Real UE RPCs (not MTF ops) so the owned-spawn tests can prove UActorChannel dispatch.
UCLASS()
class AMTFAcc_RPCTestActor : public AActor
{
	GENERATED_BODY()

public:
	AMTFAcc_RPCTestActor();

	UFUNCTION(Client, Reliable)
	void ClientReceivePing(int32 Payload);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastReceivePing(int32 Payload);

	UFUNCTION(Server, Reliable)
	void ServerReceivePing(int32 Payload);

	int32 ClientPingPayload = 0;
	int32 MulticastPingPayload = 0;
	int32 ServerPingPayload = 0;
};

// Drives APlayerController::ClientIgnoreMoveInput / ClientIgnoreLookInput, which the engine already declares; a PlayerController is its own net owner, so no owner wiring is needed.
UCLASS()
class UMTFAcc_RPC_EngineClientRPC_OnPlayerController : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_RPC_OwnedActor_ClientRPCArrives : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

// Without an owner the same Client RPC runs on the authority instead of sending, while its multicast still lands.
UCLASS()
class UMTFAcc_RPC_SpawnActor_Unowned_ClientRPCRunsLocal : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_RPC_OwnedActor_ServerRPCArrives : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

// Ownership for client-to-server sends is enforced by the net driver, not the callspace: the RPC still routes Remote and is dropped unsent.
UCLASS()
class UMTFAcc_RPC_SpawnActor_Unowned_ServerRPCDropped : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};
