// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ModularTest.h"

#include "E2E/MTFActorHandle.h"
#include "E2E/MTFE2ETest.h"
#include "E2E/MTFInProcessRoles.h"
#include "E2E/MTFOpRegistry.h"
#include "E2E/MTFWireReply.h"
#include "E2E/ModularTestE2ESuite.h"

#include "E2EAcceptanceTests.generated.h"

USTRUCT()
struct FMTFAcc_InspectActorResult
{
	GENERATED_BODY()

	UPROPERTY()
	bool bResolved = false;

	UPROPERTY()
	FString ClassName;

	UPROPERTY()
	FVector Location = FVector::ZeroVector;
};

UCLASS()
class UMTFAcc_ServerOps : public UMTFServerOpHandler
{
	GENERATED_BODY()

public:
	UFUNCTION()
	FMTFAcc_InspectActorResult InspectActor(const FActorHandle& Target);

private:
	FMTFAcc_InspectActorResult InspectActor_Impl(const FActorHandle& Target);
};

UCLASS()
class UMTFAcc_ClientOps : public UMTFClientOpHandler
{
	GENERATED_BODY()

public:
	UFUNCTION()
	FVector GetActorLocationOnClient(const FActorHandle& Handle);

private:
	FVector GetActorLocationOnClient_Impl(const FActorHandle& Handle);
};

// Settable object-reference property for the SetActorObjectProperty/GetActorObjectProperty tests.
UCLASS()
class AMTFAcc_ObjectPropertyTarget : public AActor
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<AActor> LinkedActor;

	// Settable non-actor property for the SetActorAssetProperty/GetActorAssetProperty tests.
	UPROPERTY()
	TObjectPtr<UObject> LinkedAsset;

	// Mimics a real Verse @editable field's CRC-mangled UPROPERTY name; proves the property lookup unmangles.
	UPROPERTY()
	TObjectPtr<AActor> __verse_0x1A2B3C4D_MangledStyleLinkedActor;
};

// Stand-in asset for SetActorAssetProperty/GetActorAssetProperty tests; its CDO is a stable, content-free load target.
UCLASS()
class UMTFAcc_AssetPropertyValue : public UObject
{
	GENERATED_BODY()
};

UCLASS()
class UMTFAcc_Suite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

// Default parent for acceptance tests; routes GetTestSuite to UMTFAcc_Suite. Tests that pin a different topology (TwoClient, InProcessOnly) override GetTestSuite_Implementation themselves.
UCLASS(Abstract)
class UMTFAcc_TestBase : public UMTFE2ETest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
};

// Pins UMTFAcc_Suite_InProcessOnly so tests reaching for InProcess-only state (UWorld*, GEditor, in-process role internals) get the right suite by inheritance, not per-test opt-in.
UCLASS(Abstract)
class UMTFAcc_InProcessTestBase : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
};

// Pins UMTFAcc_Suite_MultiProcessOnly for tests exercising cross-process machinery (worker spawn, wire drain, JIP claims) that InProcess cannot reach.
UCLASS(Abstract)
class UMTFAcc_MultiProcessTestBase : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
};

UCLASS()
class UMTFAcc_CVarRoundtrip : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_SpawnReplicateInspect : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_FindAndDestroy : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_CustomClientOp : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilRolesReady : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_HandleIdentityVsLiveness : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_LateJoinClient : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_LateJoinClient_AbandonOnTestEnd : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFSelfTest_OpInvalidArg : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

// Shares UMTFAcc_Suite for a single InProcess boot.
UCLASS()
class UMTFSelfTest_BasicSmoke : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

// Two-client topology suite: verifies Builder.RequireClients(N) and Env->GetClient(I)
// indexing. Separate from UMTFAcc_Suite because that one boots with a single client.
UCLASS()
class UMTFAcc_RunUntilDone_Sync : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_RunUntilDone_Timeout : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
	virtual bool ShouldRunByDefault_Implementation() const override;
};

UCLASS()
class UMTFAcc_RunLatentCommand_Counter : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_RunLatentCommand_Timeout : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
	virtual bool ShouldRunByDefault_Implementation() const override;
};

UCLASS()
class UMTFAcc_MakeLatentCommand_PrimesStartTime : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_RunUntilDone_LateFire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_RunUntilDone_MultiThread : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_MakeLatentCommand_StartTimeWitness : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_Suite_TwoClient : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;

	// Multi-client topology under MultiProcess is too slow for default runs; opt in explicitly.
	virtual bool ShouldRunByDefault_Implementation() const override;
};

UCLASS()
class UMTFAcc_TwoClientReplicateFanout : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_Suite_InProcessOnly : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

UCLASS()
class UMTFAcc_Suite_MultiProcessOnly : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

UCLASS()
class UMTFAcc_InProcessWorldAndMatchStarted : public UMTFAcc_InProcessTestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_OpDispatcherSmoke : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_AutoNameSmoke : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InlineLambda_OverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InlineLambda_ClientOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InlineLambda_RunStatePersist : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

USTRUCT(BlueprintType)
struct FMTFAcc_RoundtripStruct
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MTF|E2E")
	int32 IntField = 0;

	UPROPERTY(BlueprintReadWrite, Category = "MTF|E2E")
	FString StringField;
};

UCLASS()
class UMTFAcc_InlineLambda_UStructOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InlineLambda_TArrayOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InlineLambda_FNameOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InlineLambda_ManyArgMixedOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InlineLambda_BoolReturnOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InlineLambda_ActorHandleSpawnQuery : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TokenInvoke_OverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TokenInvoke_ClientOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TokenInvoke_UStructOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TokenInvoke_ManyArgMixedOverWire : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TokenInvoke_NarrowingConversion : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InvokeByName_StructRoundTrip : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_InvokeByName_UnseededOutResult : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilInline_ServerReady : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilInline_ClientReady : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilInline_Timeout : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
	virtual bool ShouldRunByDefault_Implementation() const override;
};

UCLASS()
class UMTFAcc_TickUntilInline_ImmediateTrue : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilInline_StructArg : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilInline_NoArgs : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

// Fake server whose wire dispatch reports failure N times so TickUntilInline's retry-on-error branch is reachable.
UCLASS()
class UMTFAcc_FlakyServerRole : public UMTFServerRole_InProcess
{
	GENERATED_BODY()

public:
	int32 DispatchCount = 0;
	int32 FailuresBeforeSuccess = 2;

	virtual bool IsProxyMode() const override;

protected:
	virtual TFuture<FMTFOpReplyResult> DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes) override;
};

UCLASS()
class UMTFAcc_Suite_Flaky : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

UCLASS()
class UMTFAcc_TickUntilInline_RetryThenSucceed : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilByName_ServerSucceeds : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilByName_ClientSucceeds : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_TickUntilByName_Timeout : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
	virtual bool ShouldRunByDefault_Implementation() const override;
};

// Fake server whose wire dispatch returns bSucceeded=true with an empty MarshalledReturn so UnmarshalValue<bool> fails deterministically every call.
UCLASS()
class UMTFAcc_CorruptReplyServerRole : public UMTFServerRole_InProcess
{
	GENERATED_BODY()

public:
	int32 DispatchCount = 0;

	virtual bool IsProxyMode() const override;

protected:
	virtual TFuture<FMTFOpReplyResult> DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes) override;
};

UCLASS()
class UMTFAcc_Suite_CorruptReply : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

UCLASS()
class UMTFAcc_TickUntilInline_UnmarshalFailsFast : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

// Fake server whose wire dispatch reports a confirmed worker death so TickUntilInline's fail-fast-on-death branch is reachable without a real process kill.
UCLASS()
class UMTFAcc_DeadWorkerServerRole : public UMTFServerRole_InProcess
{
	GENERATED_BODY()

public:
	int32 DispatchCount = 0;

	virtual bool IsProxyMode() const override;

protected:
	virtual TFuture<FMTFOpReplyResult> DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes) override;
};

UCLASS()
class UMTFAcc_Suite_DeadWorker : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

UCLASS()
class UMTFAcc_TickUntilInline_WorkerDeathFailsFast : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

// Recycles its env between the two claim tests: the second claim runs on a reset world, which must have ServerTraveled and re-spawned every client pawn.
UCLASS()
class UMTFAcc_Suite_RecycledEnvPawns : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
	virtual bool ShouldRecycleEnvBetweenTests_Implementation() const override;

	// This suite pins pawn survival through the FULL recycle path; an elided boundary would make its claims vacuous.
	virtual bool AllowSharedEnvBoundary_Implementation() const override { return false; }
};

UCLASS()
class UMTFAcc_RecycledEnvPawns_ClaimA : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFAcc_RecycledEnvPawns_ClaimB : public UMTFAcc_TestBase
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};
