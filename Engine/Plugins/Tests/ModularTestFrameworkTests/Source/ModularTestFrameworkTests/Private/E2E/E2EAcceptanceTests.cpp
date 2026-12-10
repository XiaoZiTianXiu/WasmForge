// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2EAcceptanceTests.h"

#include "E2E/MTFBuiltInOps.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFOpMacros.h"
#include "E2E/MTFOpMarshal.h"
#include "E2E/MTFRoles.h"
#include "MTFScopedSuspendErrorCapture.h"
#include "MTFTimeoutTypes.h"

#include "Async/Async.h"
#include "Async/Future.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

MTF_DEFINE_SERVER_OPERATION(UMTFAcc_ServerOps, FMTFAcc_InspectActorResult, InspectActor, const FActorHandle&, Target)

FMTFAcc_InspectActorResult UMTFAcc_ServerOps::InspectActor_Impl(const FActorHandle& Target)
{
	FMTFAcc_InspectActorResult Result;
	AActor* Actor = ResolveActorInWorld<AActor>(Target);
	if (Actor == nullptr)
	{
		return Result;
	}
	Result.bResolved = true;
	Result.ClassName = Actor->GetClass()->GetName();
	Result.Location = Actor->GetActorLocation();
	return Result;
}

MTF_DEFINE_CLIENT_OPERATION(UMTFAcc_ClientOps, FVector, GetActorLocationOnClient, const FActorHandle&, Handle)

FVector UMTFAcc_ClientOps::GetActorLocationOnClient_Impl(const FActorHandle& Handle)
{
	AActor* Actor = ResolveActorInWorld<AActor>(Handle);
	return Actor != nullptr ? Actor->GetActorLocation() : FVector::ZeroVector;
}

void UMTFAcc_Suite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	// Pool/slot mechanics are map-agnostic; the project map pays a heavy per-join client settle on every JIP reconnect.
	Builder.RequireServer().WithMap(UE::MTF::E2E::GetFrameworkDefaultMap()).WithGameMode(UE::MTF::E2E::GetFrameworkDefaultGameMode());
	Builder.RequireClient().WithMap(UE::MTF::E2E::GetFrameworkDefaultMap());
}

TSubclassOf<UModularTestSuite> UMTFAcc_TestBase::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

TSubclassOf<UModularTestSuite> UMTFAcc_InProcessTestBase::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_InProcessOnly::StaticClass();
}

TSubclassOf<UModularTestSuite> UMTFAcc_MultiProcessTestBase::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_MultiProcessOnly::StaticClass();
}

void UMTFAcc_CVarRoundtrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	TEST_REQUIRE_TRUE(TEXT("SetCVar succeeded"), Ops->SetCVar(TEXT("net.IpConnectionDisableResolution"), TEXT("1")));

	const FString OutValue = Ops->GetCVarString(TEXT("net.IpConnectionDisableResolution"));
	TEST_ASSERT_EQUAL_STRING(TEXT("CVar value after set"), OutValue, TEXT("1"));
}

void UMTFAcc_SpawnReplicateInspect::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	UMTFBuiltInClientOps* ClientOps = RequireClientOps<UMTFBuiltInClientOps>(Client);
	UMTFAcc_ServerOps* AccOps = RequireServerOps<UMTFAcc_ServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	const FVector SpawnLoc(100.0f, 200.0f, 300.0f);
	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(SpawnLoc));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn"), Pawn.IsValid());

	const bool bReplicated = Env->TickUntil(TEXT("pawn replicated to client"), [ClientOps, &Pawn]() { return ClientOps->HasReplicated(Pawn); });
	TEST_REQUIRE_TRUE(TEXT("Pawn replicated to client"), bReplicated);

	FActorHandle ClientPawn = ClientOps->ResolveActor(Pawn);
	TEST_ASSERT_TRUE(TEXT("Client resolved pawn handle"), ClientPawn.IsValid());

	const FMTFAcc_InspectActorResult InspectResult = AccOps->InspectActor(Pawn);

	TEST_ASSERT_TRUE(TEXT("Inspect op resolved handle"), InspectResult.bResolved);
	TEST_ASSERT_TRUE(TEXT("Inspected class name contains Pawn"), InspectResult.ClassName.Contains(TEXT("Pawn")));
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Inspected X location"), InspectResult.Location.X, SpawnLoc.X);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Inspected Y location"), InspectResult.Location.Y, SpawnLoc.Y);
	TEST_ASSERT_EQUAL_FLOAT(TEXT("Inspected Z location"), InspectResult.Location.Z, SpawnLoc.Z);
}

void UMTFAcc_FindAndDestroy::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle PawnA = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 100.0f)));
	FActorHandle PawnB = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(0.0f, 0.0f, 200.0f)));
	TEST_REQUIRE_TRUE(TEXT("Both pawns spawned"), PawnA.IsValid() && PawnB.IsValid());

	TArray<FActorHandle> Found = Ops->FindActorsOfClass(ADefaultPawn::StaticClass());
	TEST_ASSERT_GT_INT(TEXT("FindActors returned at least two pawns"), Found.Num(), 1);

	TEST_REQUIRE_TRUE(TEXT("Destroy PawnB succeeded"), Ops->DestroyActor(PawnB));

	TArray<FActorHandle> AfterDestroy = Ops->FindActorsOfClass(ADefaultPawn::StaticClass());
	TEST_ASSERT_LT_INT(TEXT("FindActors has one less after destroy"), AfterDestroy.Num(), Found.Num());
}

void UMTFSelfTest_BasicSmoke::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	TEST_REQUIRE_TRUE(TEXT("Server world has a WorldSettings"), Ops->FindActorsOfClass(AWorldSettings::StaticClass()).Num() > 0);
	TEST_REQUIRE_TRUE(TEXT("Exactly one client role staged"), Env->GetClientCount() == 1);
}

void UMTFAcc_CustomClientOp::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerBuiltIns = RequireServerOps<UMTFBuiltInServerOps>(Server);
	UMTFBuiltInClientOps* ClientBuiltIns = RequireClientOps<UMTFBuiltInClientOps>(Client);
	UMTFAcc_ClientOps* ClientCustom = RequireClientOps<UMTFAcc_ClientOps>(Client);
	if (HasFatalFailure())
	{
		return;
	}

	const FVector SpawnLoc(500.0f, 600.0f, 700.0f);
	FActorHandle Pawn = ServerBuiltIns->SpawnActor(ADefaultPawn::StaticClass(), FTransform(SpawnLoc));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn"), Pawn.IsValid());

	const bool bReplicated = Env->TickUntil(TEXT("pawn replicated to client"), [ClientBuiltIns, &Pawn]() { return ClientBuiltIns->HasReplicated(Pawn); });
	TEST_REQUIRE_TRUE(TEXT("Pawn replicated to client"), bReplicated);

	const FVector ClientLocation = ClientCustom->GetActorLocationOnClient(Pawn);
	// Tolerance 1.0 covers FRepMovement quantization + movement-component ground adjust on the client.
	AssertEqual_Float(TEST_LOC(TEXT("Client-side X matches server spawn")), ClientLocation.X, SpawnLoc.X, /*Tolerance=*/1.0f);
	AssertEqual_Float(TEST_LOC(TEXT("Client-side Y matches server spawn")), ClientLocation.Y, SpawnLoc.Y, /*Tolerance=*/1.0f);
	AssertEqual_Float(TEST_LOC(TEXT("Client-side Z matches server spawn")), ClientLocation.Z, SpawnLoc.Z, /*Tolerance=*/1.0f);
}

void UMTFAcc_TickUntilRolesReady::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	TEST_ASSERT_TRUE(TEXT("Roles ready inside test body"), Env->TickUntilRolesReady(FMTFWaitOptions{.MaxSeconds = 1.0}));
}

void UMTFAcc_HandleIdentityVsLiveness::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* Ops = RequireServerOps<UMTFBuiltInServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	FActorHandle Pawn = Ops->SpawnActor(ADefaultPawn::StaticClass(), FTransform(FVector(100.0f, 200.0f, 300.0f)));
	TEST_REQUIRE_TRUE(TEXT("Spawn succeeded"), Pawn.IsValid());
	TEST_REQUIRE_TRUE(TEXT("Actor exists after spawn"), Ops->ActorExists(Pawn));

	TEST_REQUIRE_TRUE(TEXT("DestroyActor returned true"), Ops->DestroyActor(Pawn));

	TEST_ASSERT_TRUE(TEXT("IsValid stays true after destroy (identity, not liveness)"), Pawn.IsValid());
	TEST_ASSERT_FALSE(TEXT("ActorExists returns false after destroy"), Ops->ActorExists(Pawn));
}

FString UMTFAcc_LateJoinClient::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFAcc_LateJoinClient::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	UMTFBuiltInClientOps* Client0Ops = RequireClientOps<UMTFBuiltInClientOps>(Client);
	if (HasFatalFailure())
	{
		return;
	}

	const FVector SpawnLoc(150.0f, 250.0f, 350.0f);
	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(SpawnLoc));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn"), Pawn.IsValid());

	const bool bReplicatedToClient0 = Env->TickUntil(TEXT("pawn replicated to initial client"), [Client0Ops, &Pawn]() { return Client0Ops->HasReplicated(Pawn); });
	TEST_REQUIRE_TRUE(TEXT("Pawn replicated to initial client"), bReplicatedToClient0);

	int32 LateJoinClientIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		LateJoinClientIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("RequestAdditionalClient returned valid index"), LateJoinClientIdx != INDEX_NONE);

		// Worker boot is budgeted by the backend init ceiling, never per-test.
		const bool bLateJoinReady = Env->WaitForAdditionalClientReady(LateJoinClientIdx);
		TEST_REQUIRE_TRUE(TEXT("Late-join client connected"), bLateJoinReady);
	}

	UMTFClientRole* LateJoinClient = Env->GetClient(LateJoinClientIdx);
	TEST_REQUIRE_VALID(TEXT("Late-join client role"), LateJoinClient);

	UMTFBuiltInClientOps* LateJoinClientOps = RequireClientOps<UMTFBuiltInClientOps>(LateJoinClient);
	if (HasFatalFailure())
	{
		return;
	}

	const bool bReplicatedToLateJoin = Env->TickUntil(TEXT("server actor replicates to late-join client"), [LateJoinClientOps, &Pawn]() { return LateJoinClientOps->HasReplicated(Pawn); });
	TEST_REQUIRE_TRUE(TEXT("Pawn replicated to late-join client"), bReplicatedToLateJoin);

	TEST_ASSERT_TRUE(TEXT("Late-join client resolved pawn handle"), LateJoinClientOps->ResolveActor(Pawn).IsValid());
}

FString UMTFAcc_LateJoinClient_AbandonOnTestEnd::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

// Exits without waiting for ready so EndTest -> ResetPerTestState -> AbandonPendingJoinInProgress fires; subsequent tests in the suite implicitly verify backend + pool state is consistent after abandon.
void UMTFAcc_LateJoinClient_AbandonOnTestEnd::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const int32 ClientCountBefore = Env->GetClientCount();

	int32 JoinInProgressIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;
		JoinInProgressIdx = Env->RequestAdditionalClient();
	}

	TEST_REQUIRE_TRUE(TEXT("RequestAdditionalClient returned valid index"), JoinInProgressIdx != INDEX_NONE);
	TEST_ASSERT_EQUAL_INT(TEXT("GetClientCount reflects reservation"), Env->GetClientCount(), ClientCountBefore + 1);
}

void UMTFSelfTest_OpInvalidArg::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFAcc_ServerOps* AccOps = RequireServerOps<UMTFAcc_ServerOps>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	// Exercises the wire-marshal path for default-value structs on MultiProcess.
	const FActorHandle Invalid;
	const FMTFAcc_InspectActorResult Result = AccOps->InspectActor(Invalid);

	TEST_ASSERT_FALSE(TEXT("InspectActor returns unresolved on default-init handle"), Result.bResolved);
	TEST_ASSERT_TRUE(TEXT("ClassName is empty on unresolved"), Result.ClassName.IsEmpty());
}

void UMTFAcc_Suite_TwoClient::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClients(2);
}

bool UMTFAcc_Suite_TwoClient::ShouldRunByDefault_Implementation() const
{
	return UMTFEnv::GetRequestedBackend() != EMTFBackend::MultiProcess;
}

FString UMTFAcc_TwoClientReplicateFanout::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

TSubclassOf<UModularTestSuite> UMTFAcc_TwoClientReplicateFanout::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_TwoClient::StaticClass();
}

void UMTFAcc_TwoClientReplicateFanout::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	TEST_REQUIRE_TRUE(TEXT("Two clients staged"), Env->GetClientCount() == 2);

	UMTFClientRole* Client0 = Client;
	UMTFClientRole* Client1 = Env->GetClient(1);
	TEST_REQUIRE_TRUE(TEXT("Client at index 1 exists"), Client1 != nullptr);
	TEST_REQUIRE_TRUE(TEXT("Client roles are distinct objects"), Client0 != Client1);

	UMTFBuiltInServerOps* ServerOps = RequireServerOps<UMTFBuiltInServerOps>(Server);
	UMTFBuiltInClientOps* Client0Ops = RequireClientOps<UMTFBuiltInClientOps>(Client0);
	UMTFBuiltInClientOps* Client1Ops = RequireClientOps<UMTFBuiltInClientOps>(Client1);
	if (HasFatalFailure())
	{
		return;
	}

	const bool bBothConnected = Env->TickUntil(TEXT("server sees 2 connected clients"), [ServerOps]{ return ServerOps->GetConnectedClientCount() == 2; });
	TEST_REQUIRE_TRUE(TEXT("Server sees 2 connected clients"), bBothConnected);

	const FVector SpawnLoc(400.0f, 500.0f, 600.0f);
	FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(SpawnLoc));
	TEST_REQUIRE_TRUE(TEXT("Server spawned pawn"), Pawn.IsValid());

	const bool bBothReplicated = Env->TickUntil(
		TEXT("pawn replicated to both clients"),
		[Client0Ops, Client1Ops, &Pawn]{ return Client0Ops->HasReplicated(Pawn) && Client1Ops->HasReplicated(Pawn); });
	TEST_ASSERT_TRUE(TEXT("Pawn replicated to BOTH clients"), bBothReplicated);
}

void UMTFAcc_Suite_InProcessOnly::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
	Builder.RequireBackend(EMTFBackend::InProcess);
}

void UMTFAcc_Suite_MultiProcessOnly::DeclareTopology(FMTFEnvBuilder& Builder)
{
	// Pool/slot mechanics are map-agnostic; the project map pays a heavy per-join client settle on every JIP reconnect.
	Builder.RequireServer().WithMap(UE::MTF::E2E::GetFrameworkDefaultMap()).WithGameMode(UE::MTF::E2E::GetFrameworkDefaultGameMode());
	Builder.RequireClient().WithMap(UE::MTF::E2E::GetFrameworkDefaultMap());
	Builder.RequireBackend(EMTFBackend::MultiProcess);
}

void UMTFAcc_InProcessWorldAndMatchStarted::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	// Proves the role-readiness gate fired before RunTest.
	UMTFInProcessServerWorldOps* ServerWorldOps = Server->GetOps<UMTFInProcessServerWorldOps>();
	TEST_REQUIRE_VALID(TEXT("server world ops"), ServerWorldOps);

	UWorld* ServerWorld = ServerWorldOps->GetServerWorld();
	TEST_REQUIRE_VALID(TEXT("server world"), ServerWorld);

	AGameStateBase* ServerGameState = ServerWorld->GetGameState();
	TEST_REQUIRE_VALID(TEXT("server gamestate"), ServerGameState);
	TEST_ASSERT_TRUE(TEXT("match started on server at test entry"), ServerGameState->HasMatchStarted());

	UMTFInProcessClientWorldOps* ClientWorldOps = Client->GetOps<UMTFInProcessClientWorldOps>();
	TEST_REQUIRE_VALID(TEXT("client world ops"), ClientWorldOps);

	UWorld* ClientWorld = ClientWorldOps->GetClientWorld();
	TEST_REQUIRE_VALID(TEXT("client world"), ClientWorld);

	AGameStateBase* ClientGameState = ClientWorld->GetGameState();
	TEST_REQUIRE_VALID(TEXT("client gamestate"), ClientGameState);
	TEST_ASSERT_TRUE(TEXT("match started on client at test entry"), ClientGameState->HasMatchStarted());
}

void UMTFAcc_RunUntilDone_Sync::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	int32 KickCount = 0;
	const bool bResult = Env->RunUntilDone(TEXT("synchronous done"), [&KickCount](const FMTFDone& Done)
	{
		++KickCount;
		Done.Execute();
	});

	TEST_ASSERT_TRUE(TEXT("RunUntilDone returns true when Done fires inside InKick"), bResult);
	TEST_ASSERT_TRUE(TEXT("InKick called exactly once"), KickCount == 1);
}

bool UMTFAcc_RunUntilDone_Timeout::ShouldRunByDefault_Implementation() const
{
	return !UE::MTF::AreTimeoutsSuppressed();
}

void UMTFAcc_RunUntilDone_Timeout::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double RequestedTimeout = 0.5;
	const double EffectiveTimeout = RequestedTimeout * Scale;
	const double StartTime = FPlatformTime::Seconds();

	const bool bResult = Env->RunUntilDone(TEXT("never-fires done"),
		[](const FMTFDone&) {},
		FMTFWaitOptions{.MaxSeconds = RequestedTimeout, .bExpectTimeout = true});

	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	TEST_ASSERT_FALSE(TEXT("RunUntilDone returns false on timeout"), bResult);
	TEST_ASSERT_TRUE(TEXT("Lower bound honored"), Elapsed >= EffectiveTimeout);
	TEST_ASSERT_TRUE(TEXT("Upper bound honored"), Elapsed < EffectiveTimeout + 3.0);
}

namespace
{
	class FMTFTestCounterLatentCommand : public IAutomationLatentCommand
	{
	public:
		explicit FMTFTestCounterLatentCommand(int32 InTicksToCompletion)
			: TicksToCompletion(InTicksToCompletion)
		{
		}

		virtual bool Update() override
		{
			++TickCount;
			return TickCount >= TicksToCompletion;
		}

		int32 GetTickCount() const { return TickCount; }

	private:
		int32 TicksToCompletion = 0;
		int32 TickCount = 0;
	};

	class FMTFTestStartTimeWitness : public IAutomationLatentCommand
	{
	public:
		virtual bool Update() override
		{
			bSawNonZeroStartTime = (this->StartTime != 0.0);
			return true;
		}

		bool bSawNonZeroStartTime = false;
	};
}

void UMTFAcc_RunLatentCommand_Counter::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	constexpr int32 ExpectedTicks = 3;
	TSharedRef<UE::MTF::TStartTimePrimer<FMTFTestCounterLatentCommand>> Cmd = UE::MTF::MakeLatentCommand<FMTFTestCounterLatentCommand>(ExpectedTicks);

	// The contract is a tick count, not a duration; the explicit budget only bounds a starved agent's frame rate.
	const bool bResult = Env->RunLatentCommand(TEXT("counter latent command"), Cmd, FMTFWaitOptions{.MaxSeconds = 60.0});

	const FString ResultMsg = FString::Printf(TEXT("RunLatentCommand returns true when Update returns true (ticks: %d/%d)"), Cmd->GetTickCount(), ExpectedTicks);
	TEST_ASSERT_TRUE(*ResultMsg, bResult);

	const FString CountMsg = FString::Printf(TEXT("Update called exactly the expected number of times (got: %d)"), Cmd->GetTickCount());
	TEST_ASSERT_TRUE(*CountMsg, Cmd->GetTickCount() == ExpectedTicks);
}

bool UMTFAcc_RunLatentCommand_Timeout::ShouldRunByDefault_Implementation() const
{
	return !UE::MTF::AreTimeoutsSuppressed();
}

void UMTFAcc_RunLatentCommand_Timeout::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double RequestedTimeout = 0.5;
	const double EffectiveTimeout = RequestedTimeout * Scale;
	const double StartTime = FPlatformTime::Seconds();

	TSharedRef<UE::MTF::TStartTimePrimer<FMTFTestCounterLatentCommand>> Cmd = UE::MTF::MakeLatentCommand<FMTFTestCounterLatentCommand>(MAX_int32);

	const bool bResult = Env->RunLatentCommand(TEXT("never-done latent command"), Cmd, FMTFWaitOptions{.MaxSeconds = RequestedTimeout, .bExpectTimeout = true});

	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	TEST_ASSERT_FALSE(TEXT("RunLatentCommand returns false on timeout"), bResult);
	TEST_ASSERT_TRUE(TEXT("Lower bound honored"), Elapsed >= EffectiveTimeout);
	TEST_ASSERT_TRUE(TEXT("Upper bound honored"), Elapsed < EffectiveTimeout + 3.0);
	TEST_ASSERT_TRUE(TEXT("Update was called many times before timeout"), Cmd->GetTickCount() > 0);
}

void UMTFAcc_MakeLatentCommand_PrimesStartTime::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
#if WITH_AUTOMATION_TESTS
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double WaitDuration = 0.2;
	const double EffectiveWait = WaitDuration * Scale;
	const double StartTime = FPlatformTime::Seconds();

	const bool bResult = Env->RunLatentCommand(TEXT("FWaitLatentCommand 0.2s"),
		UE::MTF::MakeLatentCommand<FWaitLatentCommand>(static_cast<float>(WaitDuration)));

	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	TEST_ASSERT_TRUE(TEXT("RunLatentCommand returns true after FWaitLatentCommand completes"), bResult);
	TEST_ASSERT_TRUE(TEXT("Wait actually waited the requested duration (StartTime primed)"), Elapsed >= EffectiveWait);
	TEST_ASSERT_TRUE(TEXT("Wait did not block much past the requested duration"), Elapsed < EffectiveWait + 3.0);
#endif
}

void UMTFAcc_RunUntilDone_LateFire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	FMTFDone StashedDone;

	const bool bResult = Env->RunUntilDone(TEXT("late-fire stash"), [&StashedDone](const FMTFDone& Done)
	{
		StashedDone = Done;
		Done.Execute();
	});

	TEST_REQUIRE_TRUE(TEXT("RunUntilDone returned true"), bResult);
	TEST_REQUIRE_TRUE(TEXT("StashedDone is bound"), StashedDone.IsBound());

	// Reaching the next line without a crash is the property under test: late-fire pins a stale TWeakPtr and no-ops.
	StashedDone.Execute();
	StashedDone.Execute();
}

void UMTFAcc_RunUntilDone_MultiThread::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const bool bResult = Env->RunUntilDone(TEXT("multi-thread done"), [](const FMTFDone& Done)
	{
		Async(EAsyncExecution::ThreadPool, [Done]() { Done.Execute(); });
	});

	TEST_ASSERT_TRUE(TEXT("RunUntilDone returns true when Done fires from worker thread"), bResult);
}

void UMTFAcc_MakeLatentCommand_StartTimeWitness::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	TSharedRef<UE::MTF::TStartTimePrimer<FMTFTestStartTimeWitness>> Cmd = UE::MTF::MakeLatentCommand<FMTFTestStartTimeWitness>();

	const bool bResult = Env->RunLatentCommand(TEXT("StartTime witness"), Cmd);

	TEST_ASSERT_TRUE(TEXT("RunLatentCommand returns true"), bResult);
	TEST_ASSERT_TRUE(TEXT("StartTime was non-zero when our Update ran"), Cmd->bSawNonZeroStartTime);
}

void UMTFAcc_OpDispatcherSmoke::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const bool bResult = Server->Invoke(UE::MTF::Builtin::SetCVarOp, FString(TEXT("net.IpConnectionDisableResolution")), FString(TEXT("1")));
	TEST_ASSERT_TRUE(TEXT("New-dispatcher SetCVar returned true"), bResult);
}

void UMTFAcc_AutoNameSmoke::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const float WorldTime = Server->RunInline(MTF_OP(TEXT("GetWorldTimeSeconds")),
		[](UWorld* World) -> float { return World->GetTimeSeconds(); });

	TEST_ASSERT_TRUE(TEXT("AutoOp World->GetTimeSeconds returned non-negative"), WorldTime >= 0.0f);
}

void UMTFAcc_InlineLambda_OverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const int32 Sum = Server->RunInline(MTF_OP(TEXT("SumIntsOverWire")),
		[](UWorld*, int32 Left, int32 Right) -> int32 { return Left + Right; }, 40, 2);

	TEST_ASSERT_EQUAL_INT(TEXT("Inline-lambda over wire round-trips int32 args + return"), Sum, 42);

	const FString Greeting = Server->RunInline(MTF_OP(TEXT("GreetFStringOverWire")),
		[](UWorld*, FString Name) -> FString { return FString::Printf(TEXT("Hello, %ls"), *Name); }, FString(TEXT("MTF")));

	TEST_ASSERT_EQUAL_STRING(TEXT("Inline-lambda over wire round-trips FString"), *Greeting, TEXT("Hello, MTF"));
}

void UMTFAcc_InlineLambda_ClientOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const int32 Doubled = Client->RunInline(MTF_OP(TEXT("DoubleIntOnClient")),
		[](UWorld*, int32 Value) -> int32 { return Value * 2; }, 21);

	TEST_ASSERT_EQUAL_INT(TEXT("Inline-lambda Client RunInline over wire round-trips int32"), Doubled, 42);
}

namespace
{
	// File-static lives in worker process under MultiProcess; controller's copy is never read.
	int32 GMTFAccProbeValue = 0;
}

void UMTFAcc_InlineLambda_RunStatePersist::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	Server->RunInline(MTF_OP(TEXT("StoreProbeValue")),
		[](UWorld*, int32 Value) { GMTFAccProbeValue = Value; }, 42);

	const int32 Read = Server->RunInline(MTF_OP(TEXT("ReadProbeValue")),
		[](UWorld*) -> int32 { return GMTFAccProbeValue; });

	TEST_ASSERT_EQUAL_INT(TEXT("Worker process state persists across two ops"), Read, 42);
}

void UMTFAcc_InlineLambda_UStructOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	FMTFAcc_RoundtripStruct InStruct;
	InStruct.IntField = 21;
	InStruct.StringField = TEXT("test");

	const FMTFAcc_RoundtripStruct Result = Server->RunInline(MTF_OP(TEXT("DoubleRoundtripStruct")),
		[](UWorld*, FMTFAcc_RoundtripStruct In) -> FMTFAcc_RoundtripStruct
		{
			In.IntField *= 2;
			In.StringField += TEXT("-doubled");
			return In;
		}, InStruct);

	TEST_ASSERT_EQUAL_INT(TEXT("USTRUCT IntField round-trips through wire"), Result.IntField, 42);
	TEST_ASSERT_EQUAL_STRING(TEXT("USTRUCT StringField round-trips through wire"), *Result.StringField, TEXT("test-doubled"));
}

void UMTFAcc_InlineLambda_TArrayOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const TArray<int32> Doubled = Server->RunInline(MTF_OP(TEXT("DoubleIntArray")),
		[](UWorld*, TArray<int32> Input) -> TArray<int32>
		{
			for (int32& Value : Input)
			{
				Value *= 2;
			}
			return Input;
		}, TArray<int32>{ 1, 2, 3, 4 });

	TEST_ASSERT_EQUAL_INT(TEXT("TArray<int32> count round-trips"), Doubled.Num(), 4);
	TEST_ASSERT_EQUAL_INT(TEXT("TArray<int32> Doubled[0]"), Doubled[0], 2);
	TEST_ASSERT_EQUAL_INT(TEXT("TArray<int32> Doubled[1]"), Doubled[1], 4);
	TEST_ASSERT_EQUAL_INT(TEXT("TArray<int32> Doubled[2]"), Doubled[2], 6);
	TEST_ASSERT_EQUAL_INT(TEXT("TArray<int32> Doubled[3]"), Doubled[3], 8);
}

void UMTFAcc_InlineLambda_FNameOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	// FName indices aren't stable across processes; ObjectAndNameAsStringProxyArchive serializes the string form.
	const FName Echoed = Server->RunInline(MTF_OP(TEXT("EchoFName")),
		[](UWorld*, FName Input) -> FName { return Input; }, FName(TEXT("MTFTestName")));

	TEST_ASSERT_EQUAL_STRING(TEXT("FName round-trips through wire as string"), *Echoed.ToString(), TEXT("MTFTestName"));
}

void UMTFAcc_InlineLambda_ManyArgMixedOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	FMTFAcc_RoundtripStruct InStruct;
	InStruct.IntField = 1;
	InStruct.StringField = TEXT("init");

	const FString Combined = Server->RunInline(MTF_OP(TEXT("CombineMixedArgs")),
		[](UWorld*, int32 IntArg, FString StrArg, FName NameArg, FMTFAcc_RoundtripStruct StructArg) -> FString
		{
			return FString::Printf(TEXT("%d|%ls|%ls|%d|%ls"),
				IntArg, *StrArg, *NameArg.ToString(), StructArg.IntField, *StructArg.StringField);
		},
		int32(7), FString(TEXT("hello")), FName(TEXT("world")), InStruct);

	TEST_ASSERT_EQUAL_STRING(TEXT("Mixed int32 + FString + FName + USTRUCT round-trip"), *Combined, TEXT("7|hello|world|1|init"));
}

void UMTFAcc_InlineLambda_BoolReturnOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const bool bResult = Server->RunInline(MTF_OP(TEXT("CheckIntEquals42")),
		[](UWorld*, int32 Expected) -> bool { return Expected == 42; }, 42);

	TEST_ASSERT_TRUE(TEXT("Bool-return lambda round-trips through wire"), bResult);
}

void UMTFAcc_InlineLambda_ActorHandleSpawnQuery::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const FActorHandle SpawnedHandle = Server->RunInline(MTF_OP(TEXT("SpawnPawnReturnHandle")),
		[](UWorld* World) -> FActorHandle
		{
			AActor* Actor = World->SpawnActor<ADefaultPawn>();
			return FActorHandle::FromActor(Actor, EMTFRoleMask::Server | EMTFRoleMask::Client);
		});

	TEST_ASSERT_TRUE(TEXT("Server spawn returned a valid FActorHandle"), SpawnedHandle.IsValid());

	const FString QueriedClass = Server->RunInline(MTF_OP(TEXT("QueryActorClassByHandle")),
		[](UWorld* World, FActorHandle InHandle) -> FString
		{
			AActor* Actor = InHandle.Resolve<AActor>(World);
			return Actor != nullptr ? Actor->GetClass()->GetName() : FString(TEXT("(null)"));
		}, SpawnedHandle);

	TEST_ASSERT_EQUAL_STRING(TEXT("FActorHandle round-trips + resolves to spawned actor"), *QueriedClass, TEXT("DefaultPawn"));
}

// Named namespace (not anonymous) gives the token defs external linkage so static-init registration isn't culled on the worker.
namespace MTFAccTokens
{
	TServerOpToken<int32, int32, int32> TokenInvokeAdd = ::MTF::DefineServerOp<+[](UWorld*, int32 Left, int32 Right) -> int32
	{
		return Left + Right;
	}>(TEXT("Acc.TokenInvoke.Add"));

	TClientOpToken<int32, int32> TokenInvokeDouble = ::MTF::DefineClientOp<+[](UWorld*, int32 Value) -> int32
	{
		return Value * 2;
	}>(TEXT("Acc.TokenInvoke.Double"));

	TServerOpToken<FMTFAcc_RoundtripStruct, FMTFAcc_RoundtripStruct> TokenInvokeDoubleStruct = ::MTF::DefineServerOp<+[](UWorld*, FMTFAcc_RoundtripStruct In) -> FMTFAcc_RoundtripStruct
	{
		In.IntField *= 2;
		In.StringField += TEXT("-doubled");
		return In;
	}>(TEXT("Acc.TokenInvoke.DoubleStruct"));

	TClientOpToken<FMTFAcc_RoundtripStruct, FMTFAcc_RoundtripStruct> TokenInvokeDoubleStructClient = ::MTF::DefineClientOp<+[](UWorld*, FMTFAcc_RoundtripStruct In) -> FMTFAcc_RoundtripStruct
	{
		In.IntField *= 2;
		In.StringField += TEXT("-doubled");
		return In;
	}>(TEXT("Acc.TokenInvoke.DoubleStruct.Client"));

	TServerOpToken<FString, int32, FString, FName, FMTFAcc_RoundtripStruct> TokenInvokeMixedArgs = ::MTF::DefineServerOp<+[](UWorld*, int32 IntArg, FString StrArg, FName NameArg, FMTFAcc_RoundtripStruct StructArg) -> FString
	{
		return FString::Printf(TEXT("%d|%ls|%ls|%d|%ls"),
			IntArg, *StrArg, *NameArg.ToString(), StructArg.IntField, *StructArg.StringField);
	}>(TEXT("Acc.TokenInvoke.MixedArgs"));
}

void UMTFAcc_TokenInvoke_OverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const int32 Sum = Server->Invoke(MTFAccTokens::TokenInvokeAdd, 40, 2);

	TEST_ASSERT_EQUAL_INT(TEXT("Token-style Invoke round-trips int32 args + return through wire"), Sum, 42);
}

void UMTFAcc_TokenInvoke_ClientOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const int32 Doubled = Client->Invoke(MTFAccTokens::TokenInvokeDouble, 21);

	TEST_ASSERT_EQUAL_INT(TEXT("Token-style Client Invoke round-trips int32 through wire"), Doubled, 42);
}

void UMTFAcc_TokenInvoke_UStructOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	FMTFAcc_RoundtripStruct InStruct;
	InStruct.IntField = 21;
	InStruct.StringField = TEXT("test");

	const FMTFAcc_RoundtripStruct Result = Server->Invoke(MTFAccTokens::TokenInvokeDoubleStruct, InStruct);

	TEST_ASSERT_EQUAL_INT(TEXT("Token USTRUCT IntField round-trips through wire"), Result.IntField, 42);
	TEST_ASSERT_EQUAL_STRING(TEXT("Token USTRUCT StringField round-trips through wire"), *Result.StringField, TEXT("test-doubled"));
}

void UMTFAcc_TokenInvoke_ManyArgMixedOverWire::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	FMTFAcc_RoundtripStruct InStruct;
	InStruct.IntField = 1;
	InStruct.StringField = TEXT("init");

	const FString Combined = Server->Invoke(MTFAccTokens::TokenInvokeMixedArgs, int32(7), FString(TEXT("hello")), FName(TEXT("world")), InStruct);

	TEST_ASSERT_EQUAL_STRING(TEXT("Token mixed int32 + FString + FName + USTRUCT round-trip"), *Combined, TEXT("7|hello|world|1|init"));
}

void UMTFAcc_TokenInvoke_NarrowingConversion::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	// Caller passes int64 to TokenInvokeAdd's int32-declared arg; TTokenMarshaler must narrow before marshal so wire bytes match the worker's int32 unmarshal.
	const int32 Sum = Server->Invoke(MTFAccTokens::TokenInvokeAdd, int64(5), 10);

	TEST_ASSERT_EQUAL_INT(TEXT("TTokenMarshaler narrows caller int64 to token's declared int32 before wire marshal"), Sum, 15);
}

void UMTFAcc_InvokeByName_StructRoundTrip::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	FMTFAcc_RoundtripStruct InStruct;
	InStruct.IntField = 21;
	InStruct.StringField = TEXT("test");

	TArray<FInstancedStruct> Args;
	Args.Add(FInstancedStruct::Make(InStruct));

	FInstancedStruct OutResult = FInstancedStruct::Make<FMTFAcc_RoundtripStruct>();

	const bool bDispatched = Server->InvokeServerOpByName(FName(TEXT("Acc.TokenInvoke.DoubleStruct")), Args, OutResult);
	TEST_REQUIRE_TRUE(TEXT("InvokeServerOpByName dispatched"), bDispatched);

	const FMTFAcc_RoundtripStruct* Result = OutResult.GetPtr<FMTFAcc_RoundtripStruct>();
	TEST_REQUIRE_TRUE(TEXT("OutResult holds FMTFAcc_RoundtripStruct"), Result != nullptr);

	TEST_ASSERT_EQUAL_INT(TEXT("USTRUCT IntField round-trips via InvokeByName"), Result->IntField, 42);
	TEST_ASSERT_EQUAL_STRING(TEXT("USTRUCT StringField round-trips via InvokeByName"), *Result->StringField, TEXT("test-doubled"));
}

void UMTFAcc_InvokeByName_UnseededOutResult::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("OutResult was not pre-seeded with a UScriptStruct"), 0);

	FMTFAcc_RoundtripStruct InStruct;
	InStruct.IntField = 21;
	InStruct.StringField = TEXT("test");

	TArray<FInstancedStruct> Args;
	Args.Add(FInstancedStruct::Make(InStruct));

	FInstancedStruct OutResult;

	const bool bDispatched = Server->InvokeServerOpByName(FName(TEXT("Acc.TokenInvoke.DoubleStruct")), Args, OutResult);
	TEST_ASSERT_FALSE(TEXT("InvokeServerOpByName returns false when OutResult is unseeded but op produced a reply"), bDispatched);
}

namespace
{
	// File-static lives in worker process under MultiProcess; controller's copy is never read.
	int32 GMTFAccTickUntilInlineServerCounter = 0;
	int32 GMTFAccTickUntilInlineClientCounter = 0;
}

void UMTFAcc_TickUntilInline_ServerReady::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	Server->RunInline(MTF_OP(TEXT("ResetServerCounter")), [](UWorld*) { GMTFAccTickUntilInlineServerCounter = 0; });

	const bool bReached = Env->TickUntilInline(
		Server, MTF_OP(TEXT("server counter reaches threshold")),
		[](UWorld*, int32 Threshold) -> bool
		{
			++GMTFAccTickUntilInlineServerCounter;
			return GMTFAccTickUntilInlineServerCounter >= Threshold;
		},
		3);

	TEST_ASSERT_TRUE(TEXT("TickUntilInline returns true once predicate flips"), bReached);

	const int32 FinalCount = Server->RunInline(MTF_OP(TEXT("ReadServerCounter")),
		[](UWorld*) -> int32 { return GMTFAccTickUntilInlineServerCounter; });
	TEST_ASSERT_TRUE(TEXT("Worker-side counter advanced past threshold"), FinalCount >= 3);
}

void UMTFAcc_TickUntilInline_ClientReady::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	Client->RunInline(MTF_OP(TEXT("ResetClientCounter")), [](UWorld*) { GMTFAccTickUntilInlineClientCounter = 0; });

	const bool bReached = Env->TickUntilInline(
		Client, MTF_OP(TEXT("client counter reaches threshold")),
		[](UWorld*, int32 Threshold) -> bool
		{
			++GMTFAccTickUntilInlineClientCounter;
			return GMTFAccTickUntilInlineClientCounter >= Threshold;
		},
		2);

	TEST_ASSERT_TRUE(TEXT("Client-side TickUntilInline returns true once predicate flips"), bReached);

	const int32 FinalCount = Client->RunInline(MTF_OP(TEXT("ReadClientCounter")),
		[](UWorld*) -> int32 { return GMTFAccTickUntilInlineClientCounter; });
	TEST_ASSERT_TRUE(TEXT("Client worker counter advanced past threshold"), FinalCount >= 2);
}

bool UMTFAcc_TickUntilInline_Timeout::ShouldRunByDefault_Implementation() const
{
	return !UE::MTF::AreTimeoutsSuppressed();
}

void UMTFAcc_TickUntilInline_Timeout::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double RequestedTimeout = 0.5;
	const double EffectiveTimeout = RequestedTimeout * Scale;
	const double StartTime = FPlatformTime::Seconds();

	const bool bReached = Env->TickUntilInline(
		FMTFWaitOptions{.MaxSeconds = RequestedTimeout, .bExpectTimeout = true},
		Server, MTF_OP(TEXT("never-true predicate")),
		[](UWorld*) -> bool { return false; });

	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	TEST_ASSERT_FALSE(TEXT("TickUntilInline returns false on timeout"), bReached);
	TEST_ASSERT_TRUE(TEXT("Lower bound honored"), Elapsed >= EffectiveTimeout);
	TEST_ASSERT_TRUE(TEXT("Upper bound honored"), Elapsed < EffectiveTimeout + 3.0);
}

void UMTFAcc_TickUntilInline_ImmediateTrue::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	Server->RunInline(MTF_OP(TEXT("ResetServerCounterImmediateTrue")), [](UWorld*) { GMTFAccTickUntilInlineServerCounter = 0; });

	const bool bReached = Env->TickUntilInline(
		Server, MTF_OP(TEXT("predicate true on first dispatch")),
		[](UWorld*) -> bool
		{
			++GMTFAccTickUntilInlineServerCounter;
			return true;
		});

	TEST_ASSERT_TRUE(TEXT("Immediate-true predicate returns true"), bReached);

	// Pins TickUntilInline's no-re-dispatch-after-true contract; a future warmup or batching optimization would break this intentionally.
	const int32 FinalCount = Server->RunInline(MTF_OP(TEXT("ReadServerCounterImmediateTrue")),
		[](UWorld*) -> int32 { return GMTFAccTickUntilInlineServerCounter; });
	TEST_ASSERT_EQUAL_INT(TEXT("Predicate evaluated exactly once on happy path"), FinalCount, 1);
}

void UMTFAcc_TickUntilInline_StructArg::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	FMTFAcc_RoundtripStruct Probe;
	Probe.IntField = 7;
	Probe.StringField = TEXT("ready");

	const bool bReached = Env->TickUntilInline(
		Server, MTF_OP(TEXT("struct arg round-trips inline")),
		[](UWorld*, FMTFAcc_RoundtripStruct InProbe) -> bool
		{
			return InProbe.IntField == 7 && InProbe.StringField == TEXT("ready");
		},
		Probe);

	TEST_ASSERT_TRUE(TEXT("USTRUCT arg round-tripped through inline path"), bReached);
}

void UMTFAcc_TickUntilInline_NoArgs::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	Server->RunInline(MTF_OP(TEXT("ResetServerCounterNoArgs")), [](UWorld*) { GMTFAccTickUntilInlineServerCounter = 0; });

	const bool bReached = Env->TickUntilInline(
		Server, MTF_OP(TEXT("no-arg counter reaches 2")),
		[](UWorld*) -> bool
		{
			++GMTFAccTickUntilInlineServerCounter;
			return GMTFAccTickUntilInlineServerCounter >= 2;
		});

	TEST_ASSERT_TRUE(TEXT("No-arg variadic-zero case dispatches and resolves"), bReached);
}

bool UMTFAcc_FlakyServerRole::IsProxyMode() const
{
	return true;
}

TFuture<FMTFOpReplyResult> UMTFAcc_FlakyServerRole::DispatchOpHashedOverWireAsync(uint64 /*OpHash*/, bool /*bServerSide*/, TArray<uint8> /*ArgBytes*/)
{
	++DispatchCount;

	FMTFOpReplyResult Reply;
	if (DispatchCount <= FailuresBeforeSuccess)
	{
		Reply.bSucceeded = false;
		Reply.ErrorText = FString::Printf(TEXT("simulated flake #%d"), DispatchCount);
		return MakeFulfilledPromise<FMTFOpReplyResult>(MoveTemp(Reply)).GetFuture();
	}

	Reply.bSucceeded = true;
	UE::MTF::Private::MarshalValue(Reply.MarshalledReturn, true);
	return MakeFulfilledPromise<FMTFOpReplyResult>(MoveTemp(Reply)).GetFuture();
}

// InProcess-only by design: the fixture inherits UMTFServerRole_InProcess; framework-internal test, not a backend-agnostic suite.
void UMTFAcc_Suite_Flaky::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
	Builder.WithServerRoleClass(UMTFAcc_FlakyServerRole::StaticClass());
	Builder.RequireBackend(EMTFBackend::InProcess);
}

TSubclassOf<UModularTestSuite> UMTFAcc_TickUntilInline_RetryThenSucceed::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_Flaky::StaticClass();
}

void UMTFAcc_TickUntilInline_RetryThenSucceed::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFAcc_FlakyServerRole* FlakyServer = Cast<UMTFAcc_FlakyServerRole>(Server);
	TEST_REQUIRE_VALID(TEXT("Server is the flaky fake"), FlakyServer);

	const bool bReached = Env->TickUntilInline(
		Server, MTF_OP(TEXT("retry then succeed via flaky fake")),
		[](UWorld*) -> bool { return true; });

	TEST_ASSERT_TRUE(TEXT("TickUntilInline returns true after retries"), bReached);
	TEST_ASSERT_EQUAL_INT(TEXT("Fake dispatched exactly FailuresBeforeSuccess + 1 times"), FlakyServer->DispatchCount, FlakyServer->FailuresBeforeSuccess + 1);
}

namespace MTFAccTickUntilByNameTokens
{
	int32 ServerCounter = 0;
	int32 ClientCounter = 0;

	TServerOpToken<FMTFBoolResult> TokenServerReady = ::MTF::DefineServerOp<+[](UWorld*) -> FMTFBoolResult
	{
		FMTFBoolResult Result;
		Result.bValue = (++ServerCounter >= 3);
		return Result;
	}>(TEXT("Acc.TickUntilByName.ServerReady"));

	TClientOpToken<FMTFBoolResult> TokenClientReady = ::MTF::DefineClientOp<+[](UWorld*) -> FMTFBoolResult
	{
		FMTFBoolResult Result;
		Result.bValue = (++ClientCounter >= 2);
		return Result;
	}>(TEXT("Acc.TickUntilByName.ClientReady"));

	TServerOpToken<FMTFBoolResult> TokenServerNever = ::MTF::DefineServerOp<+[](UWorld*) -> FMTFBoolResult
	{
		return FMTFBoolResult{};
	}>(TEXT("Acc.TickUntilByName.ServerNever"));

	TServerOpToken<FMTFBoolResult> TokenResetServer = ::MTF::DefineServerOp<+[](UWorld*) -> FMTFBoolResult
	{
		ServerCounter = 0;
		return FMTFBoolResult{};
	}>(TEXT("Acc.TickUntilByName.ResetServer"));

	TClientOpToken<FMTFBoolResult> TokenResetClient = ::MTF::DefineClientOp<+[](UWorld*) -> FMTFBoolResult
	{
		ClientCounter = 0;
		return FMTFBoolResult{};
	}>(TEXT("Acc.TickUntilByName.ResetClient"));
}

void UMTFAcc_TickUntilByName_ServerSucceeds::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	Server->Invoke(MTFAccTickUntilByNameTokens::TokenResetServer);

	const TArray<FInstancedStruct> NoArgs;
	const bool bReached = Env->TickUntilByName(TEXT("server counter ready"), Server, FName(TEXT("Acc.TickUntilByName.ServerReady")), NoArgs);

	TEST_ASSERT_TRUE(TEXT("TickUntilByName returns true once predicate flips"), bReached);

	const FMTFBoolResult FinalState = Server->Invoke(MTFAccTickUntilByNameTokens::TokenServerReady);
	TEST_ASSERT_TRUE(TEXT("Worker-side counter advanced past threshold"), FinalState.bValue);
}

void UMTFAcc_TickUntilByName_ClientSucceeds::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	Client->Invoke(MTFAccTickUntilByNameTokens::TokenResetClient);

	const TArray<FInstancedStruct> NoArgs;
	const bool bReached = Env->TickUntilByName(TEXT("client counter ready"), Client, FName(TEXT("Acc.TickUntilByName.ClientReady")), NoArgs);

	TEST_ASSERT_TRUE(TEXT("Client-side TickUntilByName returns true once predicate flips"), bReached);

	const FMTFBoolResult FinalState = Client->Invoke(MTFAccTickUntilByNameTokens::TokenClientReady);
	TEST_ASSERT_TRUE(TEXT("Client worker counter advanced past threshold"), FinalState.bValue);
}

bool UMTFAcc_TickUntilByName_Timeout::ShouldRunByDefault_Implementation() const
{
	return !UE::MTF::AreTimeoutsSuppressed();
}

void UMTFAcc_TickUntilByName_Timeout::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double RequestedTimeout = 0.5;
	const double EffectiveTimeout = RequestedTimeout * Scale;
	const double StartTime = FPlatformTime::Seconds();

	const TArray<FInstancedStruct> NoArgs;
	const bool bReached = Env->TickUntilByName(TEXT("never-true byname"),
		Server, FName(TEXT("Acc.TickUntilByName.ServerNever")), NoArgs,
		FMTFWaitOptions{.MaxSeconds = RequestedTimeout, .bExpectTimeout = true});

	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	TEST_ASSERT_FALSE(TEXT("TickUntilByName never-true predicate times out"), bReached);
	TEST_ASSERT_TRUE(TEXT("Lower bound honored"), Elapsed >= EffectiveTimeout);
	TEST_ASSERT_TRUE(TEXT("Upper bound honored"), Elapsed < EffectiveTimeout + 3.0);
}

bool UMTFAcc_CorruptReplyServerRole::IsProxyMode() const
{
	return true;
}

TFuture<FMTFOpReplyResult> UMTFAcc_CorruptReplyServerRole::DispatchOpHashedOverWireAsync(uint64 /*OpHash*/, bool /*bServerSide*/, TArray<uint8> /*ArgBytes*/)
{
	++DispatchCount;

	FMTFOpReplyResult Reply;
	Reply.bSucceeded = true;
	// Empty payload trips FMemoryReader::IsError on the bool decode.
	Reply.MarshalledReturn = TArray<uint8>();

	TPromise<FMTFOpReplyResult> Promise;
	TFuture<FMTFOpReplyResult> Future = Promise.GetFuture();
	Promise.SetValue(MoveTemp(Reply));
	return Future;
}

void UMTFAcc_Suite_CorruptReply::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
	Builder.WithServerRoleClass(UMTFAcc_CorruptReplyServerRole::StaticClass());
	Builder.RequireBackend(EMTFBackend::InProcess);
}

TSubclassOf<UModularTestSuite> UMTFAcc_TickUntilInline_UnmarshalFailsFast::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_CorruptReply::StaticClass();
}

void UMTFAcc_TickUntilInline_UnmarshalFailsFast::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* /*Client*/)
{
	UMTFAcc_CorruptReplyServerRole* CorruptServer = Cast<UMTFAcc_CorruptReplyServerRole>(Server);
	TEST_REQUIRE_VALID(TEXT("Server is the corrupt-reply fake"), CorruptServer);

	AddExpectedError(TEXT("TickUntilInline: unmarshal failed"), 1);

	const double Start = FPlatformTime::Seconds();

	FMTFWaitOptions Opts;
	Opts.MaxSeconds = 10.0;
	Opts.bExpectTimeout = true;

	const bool bResult = Env->TickUntilInline(
		Opts,
		CorruptServer,
		MTF_OP(TEXT("never satisfied; should fail-fast on unmarshal")),
		[](UWorld*) -> bool { return true; });

	const double Elapsed = FPlatformTime::Seconds() - Start;

	TEST_ASSERT_FALSE(TEXT("TickUntilInline returned false (fail-fast)"), bResult);
	TEST_ASSERT_TRUE(TEXT("TickUntilInline exited well before the 10s deadline"), Elapsed < 5.0);
	TEST_ASSERT_EQUAL_INT(TEXT("DispatchCount was exactly 1 (no retry)"), CorruptServer->DispatchCount, 1);
}

bool UMTFAcc_DeadWorkerServerRole::IsProxyMode() const
{
	return true;
}

TFuture<FMTFOpReplyResult> UMTFAcc_DeadWorkerServerRole::DispatchOpHashedOverWireAsync(uint64 /*OpHash*/, bool /*bServerSide*/, TArray<uint8> /*ArgBytes*/)
{
	++DispatchCount;

	FMTFOpReplyResult Reply;
	Reply.bSucceeded = false;
	Reply.bWorkerConfirmedDead = true;
	Reply.ErrorText = TEXT("simulated worker death: crashed - Windows engine critical-error exit (code 3)");

	return MakeFulfilledPromise<FMTFOpReplyResult>(MoveTemp(Reply)).GetFuture();
}

void UMTFAcc_Suite_DeadWorker::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
	Builder.WithServerRoleClass(UMTFAcc_DeadWorkerServerRole::StaticClass());
	Builder.RequireBackend(EMTFBackend::InProcess);
}

TSubclassOf<UModularTestSuite> UMTFAcc_TickUntilInline_WorkerDeathFailsFast::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_DeadWorker::StaticClass();
}

void UMTFAcc_TickUntilInline_WorkerDeathFailsFast::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* /*Client*/)
{
	UMTFAcc_DeadWorkerServerRole* DeadWorkerServer = Cast<UMTFAcc_DeadWorkerServerRole>(Server);
	TEST_REQUIRE_VALID(TEXT("Server is the dead-worker fake"), DeadWorkerServer);

	AddExpectedError(TEXT("TickUntilInline: worker confirmed dead"), 1);

	const double Start = FPlatformTime::Seconds();

	FMTFWaitOptions Opts;
	Opts.MaxSeconds = 10.0;
	Opts.bExpectTimeout = true;

	const bool bResult = Env->TickUntilInline(
		Opts,
		DeadWorkerServer,
		MTF_OP(TEXT("never satisfied; should fail-fast on confirmed worker death")),
		[](UWorld*) -> bool { return true; });

	const double Elapsed = FPlatformTime::Seconds() - Start;

	TEST_ASSERT_FALSE(TEXT("TickUntilInline returned false (fail-fast)"), bResult);
	TEST_ASSERT_TRUE(TEXT("TickUntilInline exited well before the 10s deadline"), Elapsed < 5.0);
	TEST_ASSERT_EQUAL_INT(TEXT("DispatchCount was exactly 1 (no retry against a confirmed-dead worker)"), DeadWorkerServer->DispatchCount, 1);
}

namespace
{
	bool HasPossessedPawnForEveryConnection(UWorld* World)
	{
		UNetDriver* NetDriver = World != nullptr ? World->GetNetDriver() : nullptr;
		if (NetDriver == nullptr || NetDriver->ClientConnections.Num() == 0)
		{
			return false;
		}

		for (UNetConnection* Connection : NetDriver->ClientConnections)
		{
			APlayerController* ClientController = Connection != nullptr ? Connection->PlayerController.Get() : nullptr;
			if (ClientController == nullptr || ClientController->GetPawn() == nullptr)
			{
				return false;
			}
		}

		return true;
	}
}

void UMTFAcc_Suite_RecycledEnvPawns::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer().WithMap(UE::MTF::E2E::GetFrameworkDefaultMap()).WithGameMode(UE::MTF::E2E::GetFrameworkDefaultGameMode());
	Builder.RequireClient().WithMap(UE::MTF::E2E::GetFrameworkDefaultMap());
}

bool UMTFAcc_Suite_RecycledEnvPawns::ShouldRecycleEnvBetweenTests_Implementation() const
{
	return true;
}

TSubclassOf<UModularTestSuite> UMTFAcc_RecycledEnvPawns_ClaimA::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_RecycledEnvPawns::StaticClass();
}

void UMTFAcc_RecycledEnvPawns_ClaimA::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const bool bEveryConnectionPossessed = Env->TickUntilInline(
		Server, MTF_OP(TEXT("claim A: every client connection has a possessed pawn")),
		[](UWorld* World) -> bool { return HasPossessedPawnForEveryConnection(World); });

	TEST_ASSERT_TRUE(TEXT("claim A: every client connection has a possessed pawn"), bEveryConnectionPossessed);
}

TSubclassOf<UModularTestSuite> UMTFAcc_RecycledEnvPawns_ClaimB::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_RecycledEnvPawns::StaticClass();
}

void UMTFAcc_RecycledEnvPawns_ClaimB::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	const bool bEveryConnectionPossessed = Env->TickUntilInline(
		Server, MTF_OP(TEXT("claim B: every client connection has a possessed pawn")),
		[](UWorld* World) -> bool { return HasPossessedPawnForEveryConnection(World); });

	TEST_ASSERT_TRUE(TEXT("claim B: every client connection has a possessed pawn"), bEveryConnectionPossessed);
}
