// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2ESelfTests.h"

#include "E2EAcceptanceTests.h"
#include "E2E/MTFActorHandle.h"
#include "E2E/MTFBuiltInOps.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFRoles.h"
#include "E2E/MTFWireReply.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"

#include "Async/Future.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/CommandLine.h"
#include "Misc/NetworkGuid.h"
#include "Misc/Parse.h"
#include "Net/NetIDVariant.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/Class.h"
#include "UObject/Package.h"

static double GetEffectiveWaitScale(UMTFEnv* Env)
{
	return GetMutableDefault<UMTFTimeoutSettings>()->Scale * Env->GetBackendCostMultiplier();
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_TickUntilTimeout::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFSelfTest_TickUntilTimeout::RunTest_Implementation(UModularTestSuite* Suite)
{
	UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
	TEST_REQUIRE_TRUE(TEXT("Env available"), Env != nullptr);

	if (UE::MTF::AreTimeoutsSuppressed())
	{
		// Skip under -MTF.NoTimeouts; the deliberate-hang has no terminating cap.
		return;
	}

	AddExpectedError(TEXT("Timeout:"));

	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double BackendCost = Env->GetBackendCostMultiplier();
	const double RequestedTimeout = 0.5;
	const double EffectiveTimeout = RequestedTimeout * Scale * BackendCost;
	const double StartTime = FPlatformTime::Seconds();

	const bool bResult = Env->TickUntil(TEXT("self test deliberate hang"), []() { return false; }, FMTFWaitOptions{.MaxSeconds = RequestedTimeout});

	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	TEST_ASSERT_FALSE(TEXT("TickUntil with always-false predicate returns false"), bResult);
	TEST_ASSERT_TRUE(TEXT("TickUntil honors lower timeout bound"), Elapsed >= EffectiveTimeout);
	// 3s upper-bound slack catches infinite-loop regressions without flaking under variable PIE tick cost.
	TEST_ASSERT_TRUE(TEXT("TickUntil honors upper timeout bound"), Elapsed < EffectiveTimeout + 3.0);

	const FMTFTimeoutFailure& Failure = Env->LastTimeoutFailure();
	TEST_ASSERT_TRUE(TEXT("LastTimeoutFailure has Stage=TickUntil"), Failure.Stage == FName(TEXT("TickUntil")));
	TEST_ASSERT_TRUE(TEXT("LastTimeoutFailure has the wait label"), Failure.WaitLabel == TEXT("self test deliberate hang"));
	TEST_ASSERT_TRUE(TEXT("LastTimeoutFailure budget close to effective cap"), FMath::Abs(Failure.EffectiveBudget - EffectiveTimeout) < 0.1);
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_TickUntilRequireNamesTimeout::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFSelfTest_TickUntilRequireNamesTimeout::Define()
{
	Describe(TEXT("TickUntilRequire"), [this]()
	{
		It(TEXT("NamesItsOwnFailureAsATimeout"), [this]()
		{
			if (UE::MTF::AreTimeoutsSuppressed())
			{
				// Skip under -MTF.NoTimeouts; the deliberate hang has no terminating cap.
				return;
			}

			// The macro's own RequireTrue text is what this pins. TickUntil separately log-scrapes a
			// "Timeout: stage=..." error whose wording says nothing about the macro, so suppress it.
			AddExpectedError(TEXT("Timeout: self test deliberate hang"), 0);
			AddExpectedError(TEXT("Timeout: stage="), -1);

			TEST_REQUIRE_TICK_UNTIL(TEXT("self test deliberate hang"), []() { return false; }, FMTFWaitOptions{.MaxSeconds = 0.5});
		});
	});
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_PhaseTimeoutNamesPhase::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

float UMTFSelfTest_PhaseTimeoutNamesPhase::GetPhaseTimeout_Implementation() const
{
	// A short, deterministic phase deadline for this deliberate never-completes-Setup test; full
	// under -MTF.NoTimeouts since IsSetupComplete_Implementation returns true immediately there.
	return UE::MTF::AreTimeoutsSuppressed() ? Super::GetPhaseTimeout_Implementation() : 0.5f;
}

void UMTFSelfTest_PhaseTimeoutNamesPhase::Setup_Implementation(UModularTestSuite* Suite)
{
	// The Setup phase's own timeout fires (and calls AddError) before RunTest_Implementation ever
	// runs, so the expectation must be registered here, not there, or it registers too late to match.
	if (!UE::MTF::AreTimeoutsSuppressed())
	{
		AddExpectedError(TEXT("Setup phase timed out"), 1);
	}

	// Otherwise deliberately does nothing; IsSetupComplete_Implementation never signals completion
	// outside -MTF.NoTimeouts, forcing the Setup phase's own PollUntilComplete deadline to fire.
}

bool UMTFSelfTest_PhaseTimeoutNamesPhase::IsSetupComplete_Implementation()
{
	return UE::MTF::AreTimeoutsSuppressed();
}

void UMTFSelfTest_PhaseTimeoutNamesPhase::RunTest_Implementation(UModularTestSuite* Suite)
{
	// Nothing left to do here: the expectation is registered in Setup_Implementation, and under
	// -MTF.NoTimeouts Setup completed cleanly with nothing further to verify.
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_TimeoutCountsAsTestFailure::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFSelfTest_TimeoutCountsAsTestFailure::RunTest_Implementation(UModularTestSuite* Suite)
{
	UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
	TEST_REQUIRE_TRUE(TEXT("Env available"), Env != nullptr);

	if (UE::MTF::AreTimeoutsSuppressed())
	{
		// -MTF.NoTimeouts disables the deliberate-hang cap, so this test cannot run.
		return;
	}

	MarkExpectedFailure(TEXT("TickUntil timeout must be captured as a test error; XPASS = regression."));

	Env->TickUntil(TEXT("regression: timeout without bExpectTimeout must fail the test"), []() { return false; }, FMTFWaitOptions{.MaxSeconds = 0.5});
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_NestedTickUntilDeadline::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFSelfTest_NestedTickUntilDeadline::RunTest_Implementation(UModularTestSuite* Suite)
{
	UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
	TEST_REQUIRE_TRUE(TEXT("Env available"), Env != nullptr);

	if (UE::MTF::AreTimeoutsSuppressed())
	{
		// Skip under -MTF.NoTimeouts; nested-deadline propagation is only meaningful with finite caps.
		return;
	}

	AddExpectedError(TEXT("Timeout:"));

	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double StartTime = FPlatformTime::Seconds();
	// Outer cap 1.0s, inner cap 30.0s; outer must fire first because deadline propagation clamps inner to outer's remaining.
	const bool bResult = Env->TickUntil(TEXT("outer wait"), [Env]()
	{
		Env->TickUntil(TEXT("inner wait"), []() { return false; }, FMTFWaitOptions{.MaxSeconds = 30.0});
		return false;
	}, FMTFWaitOptions{.MaxSeconds = 1.0});
	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	TEST_ASSERT_FALSE(TEXT("Outer TickUntil returns false"), bResult);
	TEST_ASSERT_TRUE(TEXT("Outer cap honored, not inner 30s"), Elapsed < 5.0 * Scale);
	// Lower bound + label assertion guard against backend-bail false-positive: if outer returned immediately for a non-timeout reason, Elapsed would be near-zero and Failure.WaitLabel would not match.
	TEST_ASSERT_TRUE(TEXT("Outer cap actually fired (not immediate bail)"), Elapsed >= 0.5 * Scale);
	const FMTFTimeoutFailure& Failure = Env->LastTimeoutFailure();
	TEST_ASSERT_TRUE(TEXT("Outer wait was the last failure to populate"), Failure.WaitLabel == TEXT("outer wait"));
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_DeadlineVsCap::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFSelfTest_DeadlineVsCap::RunTest_Implementation(UModularTestSuite* Suite)
{
	UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
	TEST_REQUIRE_TRUE(TEXT("Env available"), Env != nullptr);

	if (UE::MTF::AreTimeoutsSuppressed())
	{
		// Skip under -MTF.NoTimeouts; deadline-vs-cap distinction is only meaningful with finite budgets.
		return;
	}

	AddExpectedError(TEXT("Timeout:"));

	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	// Re-stamp the deadline shorter than the per-call cap so the outer test budget runs out first; the runner already stamped TestTotalSeconds for us.
	Env->StartTest(0.5 * Scale);

	const bool bResult = Env->TickUntil(TEXT("wait larger than test budget"), []() { return false; }, FMTFWaitOptions{.MaxSeconds = 5.0});
	TEST_ASSERT_FALSE(TEXT("Returns false"), bResult);

	const FMTFTimeoutFailure& Failure = Env->LastTimeoutFailure();
	TEST_ASSERT_TRUE(TEXT("StageThatExhaustedBudget == TestTotal"), Failure.StageThatExhaustedBudget == FName(TEXT("TestTotal")));
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_ScalePropagation::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFSelfTest_ScalePropagation::RunTest_Implementation(UModularTestSuite* Suite)
{
	UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
	TEST_REQUIRE_TRUE(TEXT("Env available"), Env != nullptr);

	if (UE::MTF::AreTimeoutsSuppressed())
	{
		// Skip under -MTF.NoTimeouts; per-call caps are short-circuited to FTimespan::MaxValue.
		return;
	}

	AddExpectedError(TEXT("Timeout:"));

	const double CmdlineScale = UE::MTF::GetEffectiveTimeoutScale();
	UMTFTimeoutSettings* Settings = GetMutableDefault<UMTFTimeoutSettings>();
	// TGuardValue restores Scale on scope exit even if a TEST_ASSERT below early-returns or TickUntil asserts. Doubling the cmdline-effective scale stays valid under default (Scale=1) and explicit -MTF.TimeoutScale=N alike.
	TGuardValue<double> ScaleGuard(Settings->Scale, 2.0 * CmdlineScale);

	const double RequestedTimeout = 0.3;
	const double ExpectedEffective = RequestedTimeout * GetEffectiveWaitScale(Env);
	const double StartTime = FPlatformTime::Seconds();

	const bool bResult = Env->TickUntil(TEXT("scale propagation: should wait Settings->Scale * MaxSeconds"), []() { return false; }, FMTFWaitOptions{.MaxSeconds = RequestedTimeout});

	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	TEST_ASSERT_FALSE(TEXT("TickUntil returns false"), bResult);
	TEST_ASSERT_TRUE(TEXT("Elapsed close to ExpectedEffective"), FMath::Abs(Elapsed - ExpectedEffective) < 0.5);

	const FMTFTimeoutFailure& Failure = Env->LastTimeoutFailure();
	TEST_ASSERT_TRUE(TEXT("Failure.EffectiveBudget close to ExpectedEffective"), FMath::Abs(Failure.EffectiveBudget - ExpectedEffective) < 0.05);
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_OpDispatchTimeout::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFSelfTest_OpDispatchTimeout::RunTest_Implementation(UModularTestSuite* Suite)
{
	using UE::MTF::Private::EWireWaitOutcome;
	using UE::MTF::Private::WaitForWireFutureWithHeartbeat;

	// The op-dispatch path is the only consumer of WaitForWireFutureWithHeartbeat, so drive it
	// directly. Dispatching a real op against a shrunk cap raced IPC latency against the wait's
	// 10ms poll floor and only "timed out" on a cold worker.

	{
		TPromise<FMTFOpReplyResult> SlowPromise;
		TFuture<FMTFOpReplyResult> SlowFuture = SlowPromise.GetFuture();

		const double StartTime = FPlatformTime::Seconds();
		const EWireWaitOutcome Outcome = WaitForWireFutureWithHeartbeat(SlowFuture, [](double) -> bool { return true; }, TNumericLimits<double>::Max(), 0.001);
		const double Elapsed = FPlatformTime::Seconds() - StartTime;

		// TPromise asserts on destruction unless completed; the wait has already returned.
		SlowPromise.EmplaceValue();

		TEST_ASSERT_TRUE(TEXT("Live worker, unfulfilled reply -> OuterDeadlineExpired"), Outcome == EWireWaitOutcome::OuterDeadlineExpired);
		TEST_ASSERT_TRUE(TEXT("Returns near the poll floor, never hangs"), Elapsed < 0.5);
	}

	{
		TPromise<FMTFOpReplyResult> SlowPromise;
		TFuture<FMTFOpReplyResult> SlowFuture = SlowPromise.GetFuture();

		const EWireWaitOutcome Outcome = WaitForWireFutureWithHeartbeat(SlowFuture, [](double) -> bool { return false; }, TNumericLimits<double>::Max(), 0.001);

		SlowPromise.EmplaceValue();

		TEST_ASSERT_TRUE(TEXT("Dead worker, unfulfilled reply -> WorkerSilent"), Outcome == EWireWaitOutcome::WorkerSilent);
	}

	// A ready reply completes even under a sub-floor cap: a warm op cannot be forced to false-timeout
	// by shrinking the cap below the 10ms poll floor.
	{
		TPromise<FMTFOpReplyResult> DonePromise;
		DonePromise.SetValue(FMTFOpReplyResult{});
		TFuture<FMTFOpReplyResult> DoneFuture = DonePromise.GetFuture();

		const EWireWaitOutcome Outcome = WaitForWireFutureWithHeartbeat(DoneFuture, [](double) -> bool { return true; }, TNumericLimits<double>::Max(), 0.001);

		TEST_ASSERT_TRUE(TEXT("Ready reply -> Completed regardless of cap"), Outcome == EWireWaitOutcome::Completed);
	}
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_HandleArrayRoundtrip::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFSelfTest_HandleArrayRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	UScriptStruct* HandleStruct = FActorHandle::StaticStruct();

	TArray<FActorHandle> SrcHandles;
	for (uint64 Index = 1; Index <= 3; ++Index)
	{
		const FNetworkGUID GUID = FNetworkGUID::CreateFromIndex(Index * 100, /*bIsStatic=*/false);
		SrcHandles.Add(FActorHandle::FromNetID(UE::Net::FNetIDVariant(GUID), EMTFRoleMask::Server));
	}

	// Exercises the per-element tagged-props terminator + manual NetID append boundary that
	// FStructProperty::SerializeItem invokes on each element of a TArray<FActorHandle>.
	TArray<uint8> Bytes;
	{
		FMemoryWriter Writer(Bytes);
		FObjectAndNameAsStringProxyArchive Proxy(Writer, /*bInLoadIfFindFails=*/false);
		for (FActorHandle& Src : SrcHandles)
		{
			HandleStruct->SerializeItem(Proxy, &Src, nullptr);
		}
	}

	TArray<FActorHandle> DstHandles;
	DstHandles.SetNum(SrcHandles.Num());
	{
		FMemoryReader Reader(Bytes);
		FObjectAndNameAsStringProxyArchive Proxy(Reader, /*bInLoadIfFindFails=*/true);
		for (FActorHandle& Dst : DstHandles)
		{
			HandleStruct->SerializeItem(Proxy, &Dst, nullptr);
		}
	}

	TEST_ASSERT_EQUAL_INT(TEXT("Array length preserved"), DstHandles.Num(), SrcHandles.Num());

	bool bAllNetIDsValid = true;
	bool bAllNetIDsMatch = true;
	for (int32 Index = 0; Index < DstHandles.Num(); ++Index)
	{
		if (!DstHandles[Index].NetID.IsValid())
		{
			bAllNetIDsValid = false;
			AddError(FString::Printf(TEXT("Handle[%d] NetID invalid after roundtrip"), Index));
		}
		if (!(DstHandles[Index].NetID == SrcHandles[Index].NetID))
		{
			bAllNetIDsMatch = false;
			AddError(FString::Printf(TEXT("Handle[%d] NetID mismatch: expected %s, got %s"),
				Index, *SrcHandles[Index].NetID.ToString(), *DstHandles[Index].NetID.ToString()));
		}
	}
	TEST_ASSERT_TRUE(TEXT("All elements' NetIDs valid after roundtrip"), bAllNetIDsValid);
	TEST_ASSERT_TRUE(TEXT("All elements' NetIDs match source"), bAllNetIDsMatch);
}

namespace MTFDoubleRunPrivate
{
	static void VerifyEnvReady(UModularTest* Test, UModularTestSuite* Suite)
	{
		UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
		if (Env == nullptr)
		{
			Test->AddError(TEXT("Env is null"));
			return;
		}
		if (Env->IsBackendInitFailed())
		{
			Test->AddError(TEXT("Backend init failed for this suite's session"));
			return;
		}
		UMTFServerRole* Server = Env->GetServer();
		UMTFClientRole* Client = Env->GetClient(0);
		if (Server == nullptr || Client == nullptr)
		{
			Test->AddError(TEXT("Server or Client role is null"));
			return;
		}
	}
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_DoubleRun_A::GetTestSuite_Implementation() const
{
	return UMTFDoubleRunSuite_A::StaticClass();
}

FString UMTFSelfTest_DoubleRun_A::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFSelfTest_DoubleRun_A::RunTest_Implementation(UModularTestSuite* Suite)
{
	MTFDoubleRunPrivate::VerifyEnvReady(this, Suite);
}

void UMTFDoubleRunSuite_A::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer().WithMap(TEXT("/Engine/Maps/Entry")).WithGameMode(AGameModeBase::StaticClass());
	Builder.RequireClient();
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_DoubleRun_B::GetTestSuite_Implementation() const
{
	return UMTFDoubleRunSuite_B::StaticClass();
}

FString UMTFSelfTest_DoubleRun_B::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFSelfTest_DoubleRun_B::RunTest_Implementation(UModularTestSuite* Suite)
{
	MTFDoubleRunPrivate::VerifyEnvReady(this, Suite);
}

void UMTFDoubleRunSuite_B::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer().WithMap(TEXT("/Engine/Maps/Entry")).WithGameMode(AGameModeBase::StaticClass());
	Builder.RequireClient();
}

namespace MTFSharedEnvBoundaryPrivate
{
	// Suite A records the pool's elision count; suite B asserts it advanced across their shared boundary. -1 = suite A has not run or the feature is disabled.
	static int32 ElisionCountAtSuiteA = -1;
}

void UMTFSharedEnvBoundarySuite_A::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer().WithMap(TEXT("/Engine/Maps/Entry")).WithGameMode(AGameModeBase::StaticClass());
	Builder.RequireClient();
	Builder.RequireBackend(EMTFBackend::MultiProcess);
}

void UMTFSharedEnvBoundarySuite_B::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer().WithMap(TEXT("/Engine/Maps/Entry")).WithGameMode(AGameModeBase::StaticClass());
	Builder.RequireClient();
	Builder.RequireBackend(EMTFBackend::MultiProcess);
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_SharedEnvBoundary_A::GetTestSuite_Implementation() const
{
	return UMTFSharedEnvBoundarySuite_A::StaticClass();
}

FString UMTFSelfTest_SharedEnvBoundary_A::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFSelfTest_SharedEnvBoundary_A::RunTest_Implementation(UModularTestSuite* Suite)
{
	UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
	TEST_REQUIRE_VALID(TEXT("Env"), Env);

	IConsoleVariable* SharedEnvCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("MTF.SharedEnvBoundaries"));
	TEST_REQUIRE_TRUE(TEXT("MTF.SharedEnvBoundaries cvar"), SharedEnvCVar != nullptr);

	if (SharedEnvCVar->GetInt() == 0 || FParse::Param(FCommandLine::Get(), TEXT("MTF.RecycleEnvBetweenTests")))
	{
		MarkSkipped(TEXT("shared-env boundaries are disabled for this run"));
		return;
	}

	MTFSharedEnvBoundaryPrivate::ElisionCountAtSuiteA = Env->GetSharedEnvBoundaryElisionCount();
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_SharedEnvBoundary_B::GetTestSuite_Implementation() const
{
	return UMTFSharedEnvBoundarySuite_B::StaticClass();
}

FString UMTFSelfTest_SharedEnvBoundary_B::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFSelfTest_SharedEnvBoundary_B::RunTest_Implementation(UModularTestSuite* Suite)
{
	UMTFEnv* Env = UE2EModularTestSuite::GetEnv(Suite);
	TEST_REQUIRE_VALID(TEXT("Env"), Env);

	const int32 CountAtSuiteA = MTFSharedEnvBoundaryPrivate::ElisionCountAtSuiteA;
	if (CountAtSuiteA < 0)
	{
		MarkSkipped(TEXT("suite A did not run in this process"));
		return;
	}

	TEST_ASSERT_TRUE(TEXT("boundary from suite A elided"), Env->GetSharedEnvBoundaryElisionCount() == CountAtSuiteA + 1);

	const bool bEveryConnectionPossessed = Env->TickUntilInline(Env->GetServer(), MTF_OP(TEXT("shared boundary: every client connection has a possessed pawn")),
		[](UWorld* World) -> bool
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
		});
	TEST_ASSERT_TRUE(TEXT("inherited session has a possessed pawn for every connection"), bEveryConnectionPossessed);
}

void UMTFSelfTest_PhaseTimeoutCaptureOrderSuite::SetupTestSuite_Implementation()
{
	bSetupRan = true;
	DelayStartSeconds = FPlatformTime::Seconds();
}

bool UMTFSelfTest_PhaseTimeoutCaptureOrderSuite::IsSetupTestSuiteComplete_Implementation()
{
	// Hold past SetupTestSuite by 3x the pre-setup budget so a regressed executor capture has
	// time to AddError before the predicate flips.
	constexpr double ArtificialDelaySeconds = 0.15;
	return FPlatformTime::Seconds() - DelayStartSeconds >= ArtificialDelaySeconds;
}

float UMTFSelfTest_PhaseTimeoutCaptureOrderSuite::GetPhaseTimeout_Implementation() const
{
	return bSetupRan ? 1.0f : 0.05f;
}

TSubclassOf<UModularTestSuite> UMTFSelfTest_PhaseTimeoutCaptureOrder::GetTestSuite_Implementation() const
{
	return UMTFSelfTest_PhaseTimeoutCaptureOrderSuite::StaticClass();
}

void UMTFSelfTest_PhaseTimeoutCaptureOrder::RunTest_Implementation(UModularTestSuite* Suite)
{
	// Reaching RunTest at all is the assertion: the executor read GetPhaseTimeout AFTER
	// SetupTestSuite ran, so the 1.0s post-setup budget was used. A pre-setup read would
	// have captured 0.05s and AddError'd "Suite setup timed out", routing this test to
	// fail via bSuiteSetupFailed.
}
