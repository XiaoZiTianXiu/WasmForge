// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2EBuiltInOpsTests.h"

#include "E2EAcceptanceTests.h"

#include "E2E/MTFBuiltInOps.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFObjectHandle.h"
#include "E2E/MTFRoles.h"
#include "Engine/World.h"
#include "GameFramework/DefaultPawn.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(E2EBuiltInOpsTests)

namespace
{
	int32 GMTFTestIntCVar = 0;
	FAutoConsoleVariableRef CVarMTFTestInt(
		TEXT("MTF.Test.IntCVar"),
		GMTFTestIntCVar,
		TEXT("Test-only CVar for MTFAcc_BuiltIn_SetCVar_TypedRoundTrip."),
		ECVF_Default);

	float GMTFTestFloatCVar = 0.0f;
	FAutoConsoleVariableRef CVarMTFTestFloat(
		TEXT("MTF.Test.FloatCVar"),
		GMTFTestFloatCVar,
		TEXT("Test-only CVar for MTFAcc_BuiltIn_SetCVar_TypedRoundTrip."),
		ECVF_Default);
}

void UMTFAcc_BuiltIn_SetActorLocation_RoundTrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Pawn = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 0.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn"), Pawn.IsValid());

	const FVector NewLocation(123.0f, 456.0f, 789.0f);
	TEST_REQUIRE_TRUE(TEXT("SetActorLocation succeeded"), Ops->SetActorLocation(Pawn, NewLocation));

	const FVector ReadBack = Ops->GetActorLocation(Pawn);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("X round-trips"), ReadBack.X, NewLocation.X);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Y round-trips"), ReadBack.Y, NewLocation.Y);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Z round-trips"), ReadBack.Z, NewLocation.Z);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Pawn));
}

void UMTFAcc_BuiltIn_SetCVar_TypedRoundTrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	TEST_REQUIRE_TRUE(TEXT("SetCVarInt succeeded"), Ops->SetCVarInt(TEXT("MTF.Test.IntCVar"), 42));
	TEST_ASSERT_EQUAL_INT(TEXT("Int round-trips"), Ops->GetCVarInt(TEXT("MTF.Test.IntCVar")), 42);

	TEST_REQUIRE_TRUE(TEXT("SetCVarFloat succeeded"), Ops->SetCVarFloat(TEXT("MTF.Test.FloatCVar"), 3.5f));
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Float round-trips"), Ops->GetCVarFloat(TEXT("MTF.Test.FloatCVar")), 3.5f);
}

void UMTFAcc_BuiltIn_FrameCounterAdvances::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const int64 Before = Ops->GetWorldFrameCounter();

	const bool bAdvanced = Env->TickUntil(TEXT("frame counter advanced past starting frame"),
		[Ops, Before]() { return Ops->GetWorldFrameCounter() > Before; });
	TEST_ASSERT_TRUE(TEXT("Frame counter advanced past starting frame"), bAdvanced);
}

void UMTFAcc_BuiltIn_GetFirstPlayerController::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const bool bReady = Env->TickUntil(TEXT("server has player controller for client"),
		[Ops]() { return Ops->GetFirstPlayerController().IsValid(); });
	TEST_REQUIRE_TRUE(TEXT("Server saw a PlayerController for the connected client"), bReady);

	const FActorHandle PC = Ops->GetFirstPlayerController();
	TEST_ASSERT_TRUE(TEXT("PC handle is valid"), PC.IsValid());
	TEST_ASSERT_TRUE(TEXT("PC ActorExists on server"), Ops->ActorExists(PC));
}

void UMTFAcc_BuiltIn_TeleportActor_RoundTrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Pawn = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 0.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn"), Pawn.IsValid());

	const FVector TargetLocation(50.0f, -75.0f, 200.0f);
	const FRotator TargetRotation(0.0f, 90.0f, 0.0f);
	TEST_REQUIRE_TRUE(TEXT("TeleportActor succeeded"), Ops->TeleportActor(Pawn, TargetLocation, TargetRotation));

	const FVector ReadLocation = Ops->GetActorLocation(Pawn);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Location X"), ReadLocation.X, TargetLocation.X);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Location Y"), ReadLocation.Y, TargetLocation.Y);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Location Z"), ReadLocation.Z, TargetLocation.Z);

	const FRotator ReadRotation = Ops->GetActorRotation(Pawn);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Rotation Yaw"), ReadRotation.Yaw, TargetRotation.Yaw);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Pawn));
}

void UMTFAcc_BuiltIn_GetActorRotation_RoundTrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FRotator SpawnRotation(15.0f, 45.0f, 30.0f);
	const FActorHandle Pawn = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform(SpawnRotation, FVector::ZeroVector));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn"), Pawn.IsValid());

	const FRotator ReadRotation = Ops->GetActorRotation(Pawn);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Pitch"), ReadRotation.Pitch, SpawnRotation.Pitch);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Yaw"), ReadRotation.Yaw, SpawnRotation.Yaw);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Roll"), ReadRotation.Roll, SpawnRotation.Roll);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Pawn));
}

void UMTFAcc_BuiltIn_ObjectHandle_ClientResolve::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	UMTFBuiltInClientOps* ClientOps = RequireClientOps<UMTFBuiltInClientOps>(Client);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 0.0f)));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn"), Pawn.IsValid());

	const FMTFObjectHandle PawnAsObject = Server->RunInline(MTF_OP(TEXT("BuildObjectHandleFromActor")),
		[](UWorld* World, FActorHandle InHandle) -> FMTFObjectHandle
		{
			AActor* Actor = InHandle.Resolve<AActor>(World);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server | EMTFRoleMask::Client);
		}, Pawn);
	TEST_REQUIRE_TRUE(TEXT("Server built object handle"), PawnAsObject.IsValid());

	const bool bReplicated = Env->TickUntil(TEXT("pawn replicated as object to client"),
		[ClientOps, &PawnAsObject]() { return ClientOps->HasReplicatedObject(PawnAsObject); });
	TEST_REQUIRE_TRUE(TEXT("Client saw pawn as object"), bReplicated);

	TEST_ASSERT_TRUE(TEXT("ObjectExists after replication"), ClientOps->ObjectExists(PawnAsObject));

	const FMTFObjectHandle Resolved = ClientOps->ResolveObject(PawnAsObject);
	TEST_ASSERT_TRUE(TEXT("ResolveObject returns valid handle"), Resolved.IsValid());

	TEST_REQUIRE_TRUE(TEXT("Server destroyed pawn"), ServerOps->DestroyActor(Pawn));

	const bool bGone = Env->TickUntil(TEXT("destroy replicated to client"),
		[ClientOps, &PawnAsObject]() { return !ClientOps->ObjectExists(PawnAsObject); });
	TEST_ASSERT_TRUE(TEXT("ObjectExists false after destroy replicates"), bGone);
}

void UMTFAcc_BuiltIn_RunInlineSpawn_ObjectHandle_Roundtrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInClientOps* ClientOps = RequireClientOps<UMTFBuiltInClientOps>(Client);
	if (HasFatalFailure())
	{
		return;
	}

	const FMTFObjectHandle ServerPawn = Server->RunInline(MTF_OP(TEXT("SpawnPawnAsObjectHandle")),
		[](UWorld* World) -> FMTFObjectHandle
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

			AActor* Actor = World->SpawnActor(ADefaultPawn::StaticClass(), &FTransform::Identity, Params);
			return FMTFObjectHandle::FromObject(Actor, EMTFRoleMask::Server | EMTFRoleMask::Client);
		});
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn via RunInline"), ServerPawn.IsValid());

	const bool bReplicated = Env->TickUntil(TEXT("pawn replicated as object"),
		[ClientOps, &ServerPawn]() { return ClientOps->HasReplicatedObject(ServerPawn); });
	TEST_REQUIRE_TRUE(TEXT("Client saw pawn as object"), bReplicated);

	TEST_ASSERT_TRUE(TEXT("ObjectExists after replication"), ClientOps->ObjectExists(ServerPawn));

	const FMTFObjectHandle Resolved = ClientOps->ResolveObject(ServerPawn);
	TEST_ASSERT_TRUE(TEXT("ResolveObject returns valid handle"), Resolved.IsValid());

	const bool bDestroyed = Server->RunInline(MTF_OP(TEXT("DestroyPawnByObjectHandle")),
		[](UWorld* World, FMTFObjectHandle Handle) -> bool
		{
			AActor* Actor = Handle.Resolve<AActor>(World);
			return Actor != nullptr && World->DestroyActor(Actor);
		}, ServerPawn);
	TEST_REQUIRE_TRUE(TEXT("Server destroyed pawn via RunInline"), bDestroyed);

	const bool bGone = Env->TickUntil(TEXT("destroy replicated to client"),
		[ClientOps, &ServerPawn]() { return !ClientOps->ObjectExists(ServerPawn); });
	TEST_ASSERT_TRUE(TEXT("ObjectExists false after destroy replicates"), bGone);
}

void UMTFAcc_BuiltIn_SetActorObjectProperty_RoundTrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = Ops->SpawnActor(AMTFAcc_ObjectPropertyTarget::StaticClass(), FTransform::Identity);
	const FActorHandle Linked = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Target handle valid"), Target.IsValid());
	TEST_REQUIRE_TRUE(TEXT("Linked handle valid"), Linked.IsValid());

	const bool bWrote = Ops->SetActorObjectProperty(Target, TEXT("LinkedActor"), Linked);
	TEST_ASSERT_TRUE(TEXT("SetActorObjectProperty reports success"), bWrote);

	const FActorHandle ReadBack = Ops->GetActorObjectProperty(Target, TEXT("LinkedActor"));
	TEST_ASSERT_TRUE(TEXT("Read-back handle valid"), ReadBack.IsValid());
	TEST_ASSERT_TRUE(TEXT("Read-back resolves to the same actor that was written"), ReadBack.ServerActorPath == Linked.ServerActorPath);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Target));
	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Linked));
}

void UMTFAcc_BuiltIn_SetActorObjectProperty_UnknownProperty::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = Ops->SpawnActor(AMTFAcc_ObjectPropertyTarget::StaticClass(), FTransform::Identity);
	const FActorHandle Linked = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Target handle valid"), Target.IsValid());
	TEST_REQUIRE_TRUE(TEXT("Linked handle valid"), Linked.IsValid());

	const bool bWrote = Ops->SetActorObjectProperty(Target, TEXT("NoSuchProperty"), Linked);
	TEST_ASSERT_FALSE(TEXT("Unknown property name is rejected, not silently ignored"), bWrote);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Target));
	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Linked));
}

void UMTFAcc_BuiltIn_SetActorObjectProperty_UnresolvableValue::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = Ops->SpawnActor(AMTFAcc_ObjectPropertyTarget::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Target handle valid"), Target.IsValid());

	const FActorHandle Invalid;
	const bool bWrote = Ops->SetActorObjectProperty(Target, TEXT("LinkedActor"), Invalid);
	TEST_ASSERT_FALSE(TEXT("An unresolvable value handle is rejected, not written as null"), bWrote);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Target));
}

void UMTFAcc_BuiltIn_SetActorObjectProperty_MangledVerseName::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = Ops->SpawnActor(AMTFAcc_ObjectPropertyTarget::StaticClass(), FTransform::Identity);
	const FActorHandle Linked = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Target handle valid"), Target.IsValid());
	TEST_REQUIRE_TRUE(TEXT("Linked handle valid"), Linked.IsValid());

	const bool bWrote = Ops->SetActorObjectProperty(Target, TEXT("MangledStyleLinkedActor"), Linked);
	TEST_ASSERT_TRUE(TEXT("Lookup by the unmangled Verse source name succeeds against a CRC-mangled UPROPERTY"), bWrote);

	const FActorHandle ReadBack = Ops->GetActorObjectProperty(Target, TEXT("MangledStyleLinkedActor"));
	TEST_ASSERT_TRUE(TEXT("Read-back resolves to the same actor that was written"), ReadBack.ServerActorPath == Linked.ServerActorPath);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Target));
	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Linked));
}

void UMTFAcc_BuiltIn_SetActorAssetProperty_RoundTrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = Ops->SpawnActor(AMTFAcc_ObjectPropertyTarget::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Target handle valid"), Target.IsValid());

	const FSoftObjectPath LinkedAsset(GetMutableDefault<UMTFAcc_AssetPropertyValue>());
	const bool bWrote = Ops->SetActorAssetProperty(Target, TEXT("LinkedAsset"), LinkedAsset);
	TEST_ASSERT_TRUE(TEXT("SetActorAssetProperty reports success"), bWrote);

	const FSoftObjectPath ReadBack = Ops->GetActorAssetProperty(Target, TEXT("LinkedAsset"));
	TEST_ASSERT_TRUE(TEXT("Read-back path matches the asset that was written"), ReadBack == LinkedAsset);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Target));
}

void UMTFAcc_BuiltIn_SetActorAssetProperty_UnknownProperty::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = Ops->SpawnActor(AMTFAcc_ObjectPropertyTarget::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Target handle valid"), Target.IsValid());

	const FSoftObjectPath LinkedAsset(GetMutableDefault<UMTFAcc_AssetPropertyValue>());
	const bool bWrote = Ops->SetActorAssetProperty(Target, TEXT("NoSuchProperty"), LinkedAsset);
	TEST_ASSERT_FALSE(TEXT("Unknown property name is rejected, not silently ignored"), bWrote);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Target));
}

void UMTFAcc_BuiltIn_SetActorAssetProperty_UnresolvableValue::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FActorHandle Target = Ops->SpawnActor(AMTFAcc_ObjectPropertyTarget::StaticClass(), FTransform::Identity);
	TEST_REQUIRE_TRUE(TEXT("Target handle valid"), Target.IsValid());

	const FSoftObjectPath Unresolvable(TEXT("/Game/MTFAcc_NoSuchAsset.MTFAcc_NoSuchAsset"));
	const bool bWrote = Ops->SetActorAssetProperty(Target, TEXT("LinkedAsset"), Unresolvable);
	TEST_ASSERT_FALSE(TEXT("An unresolvable soft path is rejected, not written as null"), bWrote);

	TEST_ASSERT_TRUE(TEXT("DestroyActor cleanup"), Ops->DestroyActor(Target));
}
