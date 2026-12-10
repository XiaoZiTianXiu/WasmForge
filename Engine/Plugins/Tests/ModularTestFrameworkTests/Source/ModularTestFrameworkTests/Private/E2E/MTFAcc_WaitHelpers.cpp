// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_WaitHelpers.h"

#include "E2E/MTFActorHandle.h"
#include "E2E/MTFBuiltInOps.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFObjectHandle.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFRoles.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/DefaultPawn.h"

void UMTFAcc_WaitHelpers_WaitForReplication_Succeeds::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 50.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned replicated pawn"), Pawn.NetID.IsValid());

	FMTFObjectHandle Handle = Server->RunInline(MTF_OP(TEXT("ServerHandle_WaitForReplication")),
		[](UWorld* World, FActorHandle ActorHandle) -> FMTFObjectHandle
		{
			AActor* Actor = ActorHandle.Resolve<AActor>(World);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server);
		}, Pawn);

	TEST_REQUIRE_TRUE(TEXT("Server-side object handle has NetID"), Handle.NetID.IsValid());

	const bool bMirrored = Env->WaitForReplication(Client, Handle);
	TEST_ASSERT_TRUE(TEXT("Client mirrored server-spawned pawn"), bMirrored);
}

void UMTFAcc_WaitHelpers_WaitForUnreplication_Succeeds::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 50.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned replicated pawn"), Pawn.NetID.IsValid());

	FMTFObjectHandle Handle = Server->RunInline(MTF_OP(TEXT("ServerHandle_WaitForUnreplication")),
		[](UWorld* World, FActorHandle ActorHandle) -> FMTFObjectHandle
		{
			AActor* Actor = ActorHandle.Resolve<AActor>(World);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server);
		}, Pawn);

	const bool bMirrored = Env->WaitForReplication(Client, Handle);
	TEST_REQUIRE_TRUE(TEXT("Client mirrored pawn pre-destroy"), bMirrored);

	const bool bDestroyed = ServerOps->DestroyActor(Pawn);
	TEST_REQUIRE_TRUE(TEXT("Server destroyed pawn"), bDestroyed);

	const bool bUnreplicated = Env->WaitForUnreplication(Client, Handle);
	TEST_ASSERT_TRUE(TEXT("Client un-mirrored destroyed pawn"), bUnreplicated);
}

void UMTFAcc_WaitHelpers_RefreshHandle_RestoresClearedNetID::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 50.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned replicated pawn"), Pawn.NetID.IsValid());

	FMTFObjectHandle Handle = Server->RunInline(MTF_OP(TEXT("ServerHandle_RefreshHandle")),
		[](UWorld* World, FActorHandle ActorHandle) -> FMTFObjectHandle
		{
			AActor* Actor = ActorHandle.Resolve<AActor>(World);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server);
		}, Pawn);

	TEST_REQUIRE_TRUE(TEXT("FromObject populated NetID"), Handle.NetID.IsValid());

	Handle.NetID = UE::Net::FNetIDVariant{};
	TEST_REQUIRE_TRUE(TEXT("NetID cleared for test setup"), !Handle.NetID.IsValid());

	const FMTFObjectHandle Refreshed = ServerOps->RefreshHandle(Handle);
	TEST_ASSERT_TRUE(TEXT("RefreshHandle restored NetID via op handler"), Refreshed.NetID.IsValid());
}

void UMTFAcc_WaitHelpers_WaitForReplicationBindAware_Succeeds::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 50.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned replicated pawn"), Pawn.NetID.IsValid());

	FMTFObjectHandle Handle = Server->RunInline(MTF_OP(TEXT("ServerHandle_BindAware")),
		[](UWorld* World, FActorHandle ActorHandle) -> FMTFObjectHandle
		{
			AActor* Actor = ActorHandle.Resolve<AActor>(World);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server);
		}, Pawn);

	const bool bMirrored = Env->WaitForReplicationBindAware(Server, Client, Handle);
	TEST_ASSERT_TRUE(TEXT("Client mirrored handle via bind-aware path"), bMirrored);
	TEST_ASSERT_TRUE(TEXT("Handle still valid post-bind-aware wait"), Handle.NetID.IsValid());
}
