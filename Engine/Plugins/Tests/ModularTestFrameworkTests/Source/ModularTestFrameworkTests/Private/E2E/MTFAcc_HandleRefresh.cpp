// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_HandleRefresh.h"

#include "E2E/MTFActorHandle.h"
#include "E2E/MTFBuiltInOps.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFObjectHandle.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFRoles.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/DefaultPawn.h"

void UMTFAcc_HandleRefresh_RestoresClearedNetID::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 50.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn with valid NetID"), Pawn.NetID.IsValid());

	Pawn.NetID = UE::Net::FNetIDVariant();
	TEST_REQUIRE_TRUE(TEXT("NetID cleared for test setup"), !Pawn.NetID.IsValid());

	// Refresh runs on the world owning the actor; in MultiProcess that is the worker process and the return value is the value-marshalled fresh handle. In InProcess the lambda runs in the same process and the same path applies.
	Pawn = Server->RunInline(MTF_OP(TEXT("RefreshRestoresClearedNetID")),
		[](UWorld* World, FActorHandle WorkerCopy) -> FActorHandle
		{
			WorkerCopy.Refresh(World);
			return WorkerCopy;
		}, Pawn);

	TEST_REQUIRE_TRUE(TEXT("Refresh repopulated NetID on caller-side handle"), Pawn.NetID.IsValid());

	// Downstream op proves the refreshed NetID survives a subsequent wire round-trip and still resolves to the same actor.
	const bool bResolvedAfterRefresh = Server->RunInline(MTF_OP(TEXT("ResolveAfterNetIDRestore")),
		[](UWorld* World, FActorHandle WorkerCopy) -> bool
		{
			return WorkerCopy.Resolve<AActor>(World) != nullptr;
		}, Pawn);

	TEST_ASSERT_TRUE(TEXT("Refreshed handle resolves on subsequent op"), bResolvedAfterRefresh);
}

void UMTFAcc_HandleRefresh_ClearsStaleSubComponentFallback::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 50.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn with valid NetID"), Pawn.NetID.IsValid());

	FMTFObjectHandle Handle = Server->RunInline(MTF_OP(TEXT("BuildObjectHandleFromSpawnedPawn")),
		[](UWorld* World, FActorHandle ActorHandle) -> FMTFObjectHandle
		{
			AActor* Actor = ActorHandle.Resolve<AActor>(World);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server);
		}, Pawn);

	TEST_REQUIRE_TRUE(TEXT("FromObject populated NetID for Iris-registered actor"), Handle.NetID.IsValid());
	TEST_REQUIRE_TRUE(TEXT("FromObject left ParentNetID empty for object with own NetID"), !Handle.ParentNetID.IsValid());
	TEST_REQUIRE_TRUE(TEXT("FromObject left SubComponentClassPath empty for object with own NetID"), !Handle.SubComponentClassPath.IsValid());

	// Simulate the corrupted state where FromObject ran before Iris registered the object: ParentNetID + SubComponentClassPath get populated as the sub-component fallback. Refresh must clear them once NetID becomes valid; otherwise ResolveBase falls through to sub-component traversal on remote-world lookups and returns the wrong UObject (the first outer-child matching the recorded leaf class).
	Handle.ParentNetID = Handle.NetID;
	Handle.SubComponentClassPath = FSoftClassPath(AActor::StaticClass());

	Handle = Server->RunInline(MTF_OP(TEXT("RefreshClearsStaleSubComponentFallback")),
		[](UWorld* World, FMTFObjectHandle WorkerCopy) -> FMTFObjectHandle
		{
			WorkerCopy.Refresh(World);
			return WorkerCopy;
		}, Handle);

	TEST_REQUIRE_TRUE(TEXT("Refresh kept NetID valid for Iris-registered actor"), Handle.NetID.IsValid());
	TEST_ASSERT_FALSE(TEXT("Refresh cleared stale ParentNetID"), Handle.ParentNetID.IsValid());
	TEST_ASSERT_FALSE(TEXT("Refresh cleared stale SubComponentClassPath"), Handle.SubComponentClassPath.IsValid());
}

void UMTFAcc_HandleRefresh_ResolveBeforeAndAfterRefresh::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 50.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn with valid NetID"), Pawn.NetID.IsValid());

	FMTFObjectHandle Handle = Server->RunInline(MTF_OP(TEXT("BuildObjectHandleForResolveScenario")),
		[](UWorld* World, FActorHandle ActorHandle) -> FMTFObjectHandle
		{
			AActor* Actor = ActorHandle.Resolve<AActor>(World);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server);
		}, Pawn);

	TEST_REQUIRE_TRUE(TEXT("FromObject populated NetID"), Handle.NetID.IsValid());

	Handle.ParentNetID = Handle.NetID;
	Handle.SubComponentClassPath = FSoftClassPath(AActor::StaticClass());
	Handle.ServerObject.Reset();
	Handle.ServerObjectPath.Reset();

	const bool bResolvesToOriginalBeforeRefresh = Server->RunInline(MTF_OP(TEXT("ResolveCorruptedHandleBeforeRefresh")),
		[](UWorld* World, FMTFObjectHandle Corrupted, FActorHandle ActorHandle) -> bool
		{
			AActor* OriginalActor = ActorHandle.Resolve<AActor>(World);
			AActor* Resolved = Corrupted.Resolve<AActor>(World);
			return Resolved != nullptr && Resolved == OriginalActor;
		}, Handle, Pawn);

	TEST_ASSERT_TRUE(TEXT("ResolveBase honors NetID priority over stale fallback before refresh"), bResolvesToOriginalBeforeRefresh);

	Handle = Server->RunInline(MTF_OP(TEXT("RefreshCorruptedHandle")),
		[](UWorld* World, FMTFObjectHandle WorkerCopy) -> FMTFObjectHandle
		{
			WorkerCopy.Refresh(World);
			return WorkerCopy;
		}, Handle);

	TEST_REQUIRE_TRUE(TEXT("Refresh kept NetID valid"), Handle.NetID.IsValid());
	TEST_ASSERT_FALSE(TEXT("Refresh cleared ParentNetID"), Handle.ParentNetID.IsValid());
	TEST_ASSERT_FALSE(TEXT("Refresh cleared SubComponentClassPath"), Handle.SubComponentClassPath.IsValid());

	const bool bResolvesToOriginalAfterRefresh = Server->RunInline(MTF_OP(TEXT("ResolveRefreshedHandleAfterRefresh")),
		[](UWorld* World, FMTFObjectHandle Refreshed, FActorHandle ActorHandle) -> bool
		{
			AActor* OriginalActor = ActorHandle.Resolve<AActor>(World);
			AActor* Resolved = Refreshed.Resolve<AActor>(World);
			return Resolved != nullptr && Resolved == OriginalActor;
		}, Handle, Pawn);

	TEST_ASSERT_TRUE(TEXT("Refreshed handle resolves to the original actor"), bResolvesToOriginalAfterRefresh);
}

void UMTFAcc_HandleRefresh_WireRoundTripPreservesInvariant::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 50.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn with valid NetID"), Pawn.NetID.IsValid());

	FMTFObjectHandle Handle = Server->RunInline(MTF_OP(TEXT("BuildObjectHandleForWireRoundTrip")),
		[](UWorld* World, FActorHandle ActorHandle) -> FMTFObjectHandle
		{
			AActor* Actor = ActorHandle.Resolve<AActor>(World);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server);
		}, Pawn);

	TEST_REQUIRE_TRUE(TEXT("FromObject populated NetID"), Handle.NetID.IsValid());
	TEST_REQUIRE_TRUE(TEXT("FromObject left ParentNetID empty"), !Handle.ParentNetID.IsValid());
	TEST_REQUIRE_TRUE(TEXT("FromObject left SubComponentClassPath empty"), !Handle.SubComponentClassPath.IsValid());

	Handle = Server->RunInline(MTF_OP(TEXT("WireRoundTripPassthrough")),
		[](UWorld* World, FMTFObjectHandle WorkerCopy) -> FMTFObjectHandle
		{
			return WorkerCopy;
		}, Handle);

	TEST_ASSERT_TRUE(TEXT("NetID survives wire round-trip"), Handle.NetID.IsValid());
	TEST_ASSERT_FALSE(TEXT("Wire round-trip did not repopulate ParentNetID"), Handle.ParentNetID.IsValid());
	TEST_ASSERT_FALSE(TEXT("Wire round-trip did not repopulate SubComponentClassPath"), Handle.SubComponentClassPath.IsValid());
}

