// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2ERPCDispatchTests.h"

#include "E2EAcceptanceTests.h"

#include "E2E/MTFBuiltInOps.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFRoles.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "UObject/Script.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(E2ERPCDispatchTests)

AMTFAcc_RPCTestActor::AMTFAcc_RPCTestActor()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);
	PrimaryActorTick.bCanEverTick = false;
}

void AMTFAcc_RPCTestActor::ClientReceivePing_Implementation(int32 Payload)
{
	ClientPingPayload = Payload;
}

void AMTFAcc_RPCTestActor::MulticastReceivePing_Implementation(int32 Payload)
{
	MulticastPingPayload = Payload;
}

void AMTFAcc_RPCTestActor::ServerReceivePing_Implementation(int32 Payload)
{
	ServerPingPayload = Payload;
}

void UMTFAcc_RPC_OwnedActor_ClientRPCArrives::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	UMTFBuiltInClientOps* ClientOps = RequireClientOps<UMTFBuiltInClientOps>(Client);
	if (HasFatalFailure())
	{
		return;
	}

	const bool bHasPC = Env->TickUntil(TEXT("server has player controller for client"),
		[ServerOps]() { return ServerOps->GetFirstPlayerController().IsValid(); });
	TEST_REQUIRE_TRUE(TEXT("Server saw a PlayerController for the connected client"), bHasPC);

	const FActorHandle OwningPC = ServerOps->GetFirstPlayerController();

	// FActorSpawnParameters::Owner is what gives the spawned actor a NetConnection to route Client RPCs through.
	const FActorHandle Target = Server->RunInline(MTF_OP(TEXT("SpawnRPCActorOwnedByPC")),
		[](UWorld* World, FActorHandle OwnerHandle) -> FActorHandle
		{
			AActor* OwnerActor = OwnerHandle.Resolve<AActor>(World);
			if (OwnerActor == nullptr)
			{
				return FActorHandle();
			}

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Params.Owner = OwnerActor;

			AActor* Spawned = World->SpawnActor(AMTFAcc_RPCTestActor::StaticClass(), &FTransform::Identity, Params);
			return FActorHandle::FromActor(Spawned, EMTFRoleMask::Server | EMTFRoleMask::Client);
		}, OwningPC);
	TEST_REQUIRE_TRUE(TEXT("Server spawned RPC actor owned by the client PC"), Target.IsValid());

	ON_SCOPE_EXIT
	{
		ServerOps->DestroyActor(Target);
	};

	const bool bReplicated = Env->TickUntil(TEXT("rpc actor replicated to client"),
		[ClientOps, &Target]() { return ClientOps->HasReplicated(Target); });
	TEST_REQUIRE_TRUE(TEXT("RPC actor replicated to client"), bReplicated);

	const int32 Callspace = Server->RunInline(MTF_OP(TEXT("FireClientPingOnOwnedActor")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			if (Actor == nullptr)
			{
				return -1;
			}

			UFunction* Function = Actor->FindFunction(TEXT("ClientReceivePing"));
			if (Function == nullptr)
			{
				return -1;
			}

			const int32 Resolved = Actor->GetFunctionCallspace(Function, nullptr);
			Actor->ClientReceivePing(4242);

			return Resolved;
		}, Target);
	TEST_REQUIRE_TRUE(TEXT("Resolved the Client RPC callspace on the owned actor"), Callspace != -1);
	TEST_ASSERT_TRUE(TEXT("Client RPC on an owned actor routes Remote"), (Callspace & FunctionCallspace::Remote) != 0);

	const bool bClientPingArrived = Env->TickUntilInline(Client, MTF_OP(TEXT("ClientPingArrived")),
		[](UWorld* World, FActorHandle Handle) -> bool
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr && Actor->ClientPingPayload == 4242;
		}, Target);
	TEST_ASSERT_TRUE(TEXT("Client RPC arrived on the client with its payload"), bClientPingArrived);

	// A Client RPC routes Remote-only, so the authority copy must still read zero; guards against a resolve that handed back the server actor.
	const int32 ServerSidePayload = Server->RunInline(MTF_OP(TEXT("ReadServerCopyClientPing")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr ? Actor->ClientPingPayload : -1;
		}, Target);
	TEST_ASSERT_EQUAL_INT(TEXT("Server copy never ran the Client RPC body"), ServerSidePayload, 0);
}

void UMTFAcc_RPC_EngineClientRPC_OnPlayerController::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const bool bHasPC = Env->TickUntil(TEXT("server has player controller for client"),
		[ServerOps]() { return ServerOps->GetFirstPlayerController().IsValid(); });
	TEST_REQUIRE_TRUE(TEXT("Server saw a PlayerController for the connected client"), bHasPC);

	const FActorHandle ClientPC = ServerOps->GetFirstPlayerController();

	const int32 Callspace = Server->RunInline(MTF_OP(TEXT("FireEngineClientIgnoreMoveInput")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			APlayerController* Controller = Handle.Resolve<APlayerController>(World);
			if (Controller == nullptr)
			{
				return -1;
			}

			UFunction* Function = Controller->FindFunction(TEXT("ClientIgnoreMoveInput"));
			if (Function == nullptr)
			{
				return -1;
			}

			const int32 Resolved = Controller->GetFunctionCallspace(Function, nullptr);
			Controller->ClientIgnoreMoveInput(true);
			Controller->ClientIgnoreLookInput(true);

			return Resolved;
		}, ClientPC);
	TEST_REQUIRE_TRUE(TEXT("Resolved the engine Client RPC callspace on the PlayerController"), Callspace != -1);
	TEST_ASSERT_TRUE(TEXT("Engine Client RPC on a PlayerController routes Remote with no owner wiring"), (Callspace & FunctionCallspace::Remote) != 0);

	const bool bBothArrived = Env->TickUntilInline(Client, MTF_OP(TEXT("EngineClientRPCsApplied")),
		[](UWorld* World, FActorHandle Handle) -> bool
		{
			APlayerController* Controller = Handle.Resolve<APlayerController>(World);
			return Controller != nullptr && Controller->IsMoveInputIgnored() && Controller->IsLookInputIgnored();
		}, ClientPC);
	TEST_ASSERT_TRUE(TEXT("Both engine Client RPCs applied their effect on the client"), bBothArrived);

	// Client RPCs route Remote-only, so the authority copy must never have run either body.
	const bool bServerUntouched = Server->RunInline(MTF_OP(TEXT("ReadServerPCInputFlags")),
		[](UWorld* World, FActorHandle Handle) -> bool
		{
			APlayerController* Controller = Handle.Resolve<APlayerController>(World);
			return Controller != nullptr && !Controller->IsMoveInputIgnored() && !Controller->IsLookInputIgnored();
		}, ClientPC);
	TEST_ASSERT_TRUE(TEXT("Server copy of the PlayerController never ran either RPC body"), bServerUntouched);

	// SetIgnoreMoveInput/LookInput stack, so the increments above must be unwound or they persist for the rest of the suite.
	Server->RunInline(MTF_OP(TEXT("ClearEngineClientIgnoreInput")),
		[](UWorld* World, FActorHandle Handle)
		{
			APlayerController* Controller = Handle.Resolve<APlayerController>(World);
			if (Controller != nullptr)
			{
				Controller->ClientIgnoreMoveInput(false);
				Controller->ClientIgnoreLookInput(false);
			}
		}, ClientPC);

	const bool bCleared = Env->TickUntilInline(Client, MTF_OP(TEXT("EngineClientRPCsCleared")),
		[](UWorld* World, FActorHandle Handle) -> bool
		{
			APlayerController* Controller = Handle.Resolve<APlayerController>(World);
			return Controller != nullptr && !Controller->IsMoveInputIgnored() && !Controller->IsLookInputIgnored();
		}, ClientPC);
	TEST_ASSERT_TRUE(TEXT("Unwound both ignore-input counters on the client"), bCleared);
}

void UMTFAcc_RPC_SpawnActor_Unowned_ClientRPCRunsLocal::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	UMTFBuiltInClientOps* ClientOps = RequireClientOps<UMTFBuiltInClientOps>(Client);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = ServerOps->SpawnActor(AMTFAcc_RPCTestActor::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Server spawned an ownerless RPC actor"), Target.IsValid());

	ON_SCOPE_EXIT
	{
		ServerOps->DestroyActor(Target);
	};

	const bool bReplicated = Env->TickUntil(TEXT("unowned rpc actor replicated to client"),
		[ClientOps, &Target]() { return ClientOps->HasReplicated(Target); });
	TEST_REQUIRE_TRUE(TEXT("Unowned RPC actor replicated to client"), bReplicated);

	// -1 rather than Absorbed: Absorbed is 0 and would satisfy the no-Remote assert below, so a lookup miss would pass silently.
	const int32 Callspace = Server->RunInline(MTF_OP(TEXT("FireClientPingOnUnownedActor")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			if (Actor == nullptr)
			{
				return -1;
			}

			UFunction* Function = Actor->FindFunction(TEXT("ClientReceivePing"));
			if (Function == nullptr)
			{
				return -1;
			}

			const int32 Resolved = Actor->GetFunctionCallspace(Function, nullptr);
			Actor->ClientReceivePing(4242);

			return Resolved;
		}, Target);
	TEST_REQUIRE_TRUE(TEXT("Resolved the Client RPC callspace on the ownerless actor"), Callspace != -1);
	TEST_ASSERT_TRUE(TEXT("Client RPC on an ownerless actor does not route Remote"), (Callspace & FunctionCallspace::Remote) == 0);

	// Local routing means the authority ran the body itself instead of sending it.
	const int32 ServerSidePayload = Server->RunInline(MTF_OP(TEXT("ReadServerCopyUnownedClientPing")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr ? Actor->ClientPingPayload : -1;
		}, Target);
	TEST_ASSERT_EQUAL_INT(TEXT("Server ran the Client RPC body on its own copy"), ServerSidePayload, 4242);

	Server->RunInline(MTF_OP(TEXT("FireMulticastPingOnUnownedActor")),
		[](UWorld* World, FActorHandle Handle)
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			if (Actor != nullptr)
			{
				Actor->MulticastReceivePing(99);
			}
		}, Target);

	const bool bMulticastArrived = Env->TickUntilInline(Client, MTF_OP(TEXT("MulticastPingArrived")),
		[](UWorld* World, FActorHandle Handle) -> bool
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr && Actor->MulticastPingPayload == 99 && Actor->ClientPingPayload == 0;
		}, Target);
	TEST_ASSERT_TRUE(TEXT("Multicast arrives on a client copy that never ran the Client RPC"), bMulticastArrived);

	const int32 ServerMulticastPayload = Server->RunInline(MTF_OP(TEXT("ReadServerCopyMulticastPing")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr ? Actor->MulticastPingPayload : -1;
		}, Target);
	TEST_ASSERT_EQUAL_INT(TEXT("Multicast body also ran on the authority"), ServerMulticastPayload, 99);
}

void UMTFAcc_RPC_OwnedActor_ServerRPCArrives::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const bool bHasPC = Env->TickUntil(TEXT("server has player controller for client"),
		[ServerOps]() { return ServerOps->GetFirstPlayerController().IsValid(); });
	TEST_REQUIRE_TRUE(TEXT("Server saw a PlayerController for the connected client"), bHasPC);

	const FActorHandle OwningPC = ServerOps->GetFirstPlayerController();

	const FActorHandle Target = Server->RunInline(MTF_OP(TEXT("SpawnServerRPCActorOwnedByPC")),
		[](UWorld* World, FActorHandle OwnerHandle) -> FActorHandle
		{
			AActor* OwnerActor = OwnerHandle.Resolve<AActor>(World);
			if (OwnerActor == nullptr)
			{
				return FActorHandle();
			}

			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Params.Owner = OwnerActor;

			AActor* Spawned = World->SpawnActor(AMTFAcc_RPCTestActor::StaticClass(), &FTransform::Identity, Params);
			return FActorHandle::FromActor(Spawned, EMTFRoleMask::Server | EMTFRoleMask::Client);
		}, OwningPC);
	TEST_REQUIRE_TRUE(TEXT("Server spawned RPC actor owned by the client PC"), Target.IsValid());

	ON_SCOPE_EXIT
	{
		ServerOps->DestroyActor(Target);
	};

	// The client resolves its send connection through the replicated Owner chain, so the RPC cannot dispatch until the client copy can reach one.
	const bool bClientHasConnection = Env->TickUntilInline(Client, MTF_OP(TEXT("ClientCopyHasNetConnection")),
		[](UWorld* World, FActorHandle Handle) -> bool
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr && Actor->GetNetConnection() != nullptr;
		}, Target);
	TEST_REQUIRE_TRUE(TEXT("Client copy replicated with a net connection to send through"), bClientHasConnection);

	const int32 Callspace = Client->RunInline(MTF_OP(TEXT("FireServerPingOnOwnedActor")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			if (Actor == nullptr)
			{
				return -1;
			}

			UFunction* Function = Actor->FindFunction(TEXT("ServerReceivePing"));
			if (Function == nullptr)
			{
				return -1;
			}

			const int32 Resolved = Actor->GetFunctionCallspace(Function, nullptr);
			Actor->ServerReceivePing(2424);

			return Resolved;
		}, Target);
	TEST_REQUIRE_TRUE(TEXT("Resolved the Server RPC callspace on the owned actor"), Callspace != -1);
	TEST_ASSERT_TRUE(TEXT("Server RPC on an owned actor routes Remote from the client"), (Callspace & FunctionCallspace::Remote) != 0);

	const bool bServerPingArrived = Env->TickUntilInline(Server, MTF_OP(TEXT("ServerPingArrived")),
		[](UWorld* World, FActorHandle Handle) -> bool
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr && Actor->ServerPingPayload == 2424;
		}, Target);
	TEST_ASSERT_TRUE(TEXT("Server RPC arrived on the authority with its payload"), bServerPingArrived);

	// A Server RPC routes Remote-only from the client, so the client copy must still read zero.
	const int32 ClientSidePayload = Client->RunInline(MTF_OP(TEXT("ReadClientCopyServerPing")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr ? Actor->ServerPingPayload : -1;
		}, Target);
	TEST_ASSERT_EQUAL_INT(TEXT("Client copy never ran the Server RPC body"), ClientSidePayload, 0);
}

void UMTFAcc_RPC_SpawnActor_Unowned_ServerRPCDropped::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	UMTFBuiltInClientOps* ClientOps = RequireClientOps<UMTFBuiltInClientOps>(Client);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = ServerOps->SpawnActor(AMTFAcc_RPCTestActor::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Server spawned an ownerless RPC actor"), Target.IsValid());

	ON_SCOPE_EXIT
	{
		ServerOps->DestroyActor(Target);
	};

	const bool bReplicated = Env->TickUntil(TEXT("unowned rpc actor replicated to client"),
		[ClientOps, &Target]() { return ClientOps->HasReplicated(Target); });
	TEST_REQUIRE_TRUE(TEXT("Unowned RPC actor replicated to client"), bReplicated);

	const int32 Callspace = Client->RunInline(MTF_OP(TEXT("FireServerPingOnUnownedActor")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			if (Actor == nullptr)
			{
				return -1;
			}

			UFunction* Function = Actor->FindFunction(TEXT("ServerReceivePing"));
			if (Function == nullptr)
			{
				return -1;
			}

			if (Actor->GetNetConnection() != nullptr)
			{
				return -2;
			}

			const int32 Resolved = Actor->GetFunctionCallspace(Function, nullptr);
			Actor->ServerReceivePing(2424);

			return Resolved;
		}, Target);
	TEST_REQUIRE_TRUE(TEXT("Resolved the Server RPC callspace on the ownerless actor"), Callspace != -1);
	TEST_REQUIRE_TRUE(TEXT("Ownerless client copy has no net connection, so the send must drop"), Callspace != -2);
	TEST_ASSERT_TRUE(TEXT("Server RPC on an ownerless actor still routes Remote from the client"), (Callspace & FunctionCallspace::Remote) != 0);

	const int32 ClientSidePayload = Client->RunInline(MTF_OP(TEXT("ReadClientCopyUnownedServerPing")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr ? Actor->ServerPingPayload : -1;
		}, Target);
	TEST_ASSERT_EQUAL_INT(TEXT("Client copy never ran the Server RPC body"), ClientSidePayload, 0);

	// The net driver drops the RPC synchronously inside the client-side call, so nothing is in flight and the authority read cannot race an arrival.
	const int32 ServerSidePayload = Server->RunInline(MTF_OP(TEXT("ReadServerCopyUnownedServerPing")),
		[](UWorld* World, FActorHandle Handle) -> int32
		{
			AMTFAcc_RPCTestActor* Actor = Handle.Resolve<AMTFAcc_RPCTestActor>(World);
			return Actor != nullptr ? Actor->ServerPingPayload : -1;
		}, Target);
	TEST_ASSERT_EQUAL_INT(TEXT("Authority never received the dropped Server RPC"), ServerSidePayload, 0);
}
