// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFRoleSetupOpTests.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFOpMarshal.h"
#include "E2E/MTFRoles.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "ModularTestSuite.h"
#include "MTFScopedSuspendErrorCapture.h"
#include "MTFTimeoutTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFRoleSetupOpTests)

namespace UE::MTF::Tests::RoleSetupOpProbes
{
	int32 GInitFireCount = 0;
	int32 GCleanupFireCount = 0;
}

void UMTFRoleSetupOp_ServerSpecCapture::RunTest_Implementation(UModularTestSuite* Suite)
{
	FMTFEnvBuilder Builder;

	Builder.RequireServer().WithSetup(MTF_OP(TEXT("ServerSpecCaptureSetup")), [](UWorld* /*World*/, int32 ProbeNumber, FName ProbeName) -> bool
	{
		(void)ProbeNumber;
		(void)ProbeName;
		return true;
	}, int32(0xABCD), FName(TEXT("ServerProbe")));

	TEST_REQUIRE_TRUE(TEXT("Builder has one role"), Builder.GetRoles().Num() == 1);

	const FMTFRoleSpec& Spec = Builder.GetRoles()[0];
	TEST_ASSERT_TRUE(TEXT("Role is server"), Spec.IsServer());

	const FMTFRoleSetupOp& InitOp = Spec.GetInitOp();
	TEST_ASSERT_TRUE(TEXT("InitOp is set"), InitOp.IsSet());
	TEST_ASSERT_TRUE(TEXT("InitOp is server-side"), InitOp.bServerSide);
	TEST_ASSERT_TRUE(TEXT("InitOp has marshalled args"), InitOp.MarshalledArgs.Num() > 0);

	TTuple<int32, FName> Unmarshalled;
	FString UnmarshalError;
	const bool bUnmarshalled = UE::MTF::Private::UnmarshalArgsTuple(InitOp.MarshalledArgs, Unmarshalled, UnmarshalError);
	TEST_REQUIRE_TRUE(TEXT("InitOp args unmarshal succeeds"), bUnmarshalled);

	TEST_ASSERT_EQUAL_INT(TEXT("InitOp int arg round-trips"), Unmarshalled.Get<0>(), int32(0xABCD));
	TEST_ASSERT_EQUAL_NAME(TEXT("InitOp FName arg round-trips"), Unmarshalled.Get<1>(), FName(TEXT("ServerProbe")));

	const FMTFRoleSetupOp& CleanupOp = Spec.GetCleanupOp();
	TEST_ASSERT_FALSE(TEXT("CleanupOp is unset when only WithSetup called"), CleanupOp.IsSet());
}

void UMTFRoleSetupOp_ClientSpecCapture::RunTest_Implementation(UModularTestSuite* Suite)
{
	FMTFEnvBuilder Builder;

	Builder.RequireClient().WithSetup(MTF_OP(TEXT("ClientSpecCaptureSetup")), [](UWorld* /*World*/, int32 ProbeNumber) -> bool
	{
		(void)ProbeNumber;
		return true;
	}, int32(42));

	TEST_REQUIRE_TRUE(TEXT("Builder has one role"), Builder.GetRoles().Num() == 1);

	const FMTFRoleSpec& Spec = Builder.GetRoles()[0];
	TEST_ASSERT_FALSE(TEXT("Role is client"), Spec.IsServer());

	const FMTFRoleSetupOp& InitOp = Spec.GetInitOp();
	TEST_ASSERT_TRUE(TEXT("InitOp is set"), InitOp.IsSet());
	TEST_ASSERT_FALSE(TEXT("InitOp is client-side"), InitOp.bServerSide);

	TTuple<int32> Unmarshalled;
	FString UnmarshalError;
	const bool bUnmarshalled = UE::MTF::Private::UnmarshalArgsTuple(InitOp.MarshalledArgs, Unmarshalled, UnmarshalError);
	TEST_REQUIRE_TRUE(TEXT("InitOp args unmarshal succeeds"), bUnmarshalled);
	TEST_ASSERT_EQUAL_INT(TEXT("InitOp int arg round-trips"), Unmarshalled.Get<0>(), int32(42));
}

void UMTFRoleSetupOp_SpecCleanupCapture::RunTest_Implementation(UModularTestSuite* Suite)
{
	FMTFEnvBuilder Builder;

	Builder.RequireClient().WithSetupAndTeardown(
		MTF_OP(TEXT("SpecCleanupCaptureSetup")), [](UWorld* /*World*/, FString ProbeText) -> bool
		{
			(void)ProbeText;
			return true;
		},
		MTF_OP(TEXT("SpecCleanupCaptureTeardown")), [](UWorld* /*World*/) -> bool
		{
			return true;
		},
		FString(TEXT("InstallMe")));

	TEST_REQUIRE_TRUE(TEXT("Builder has one role"), Builder.GetRoles().Num() == 1);

	const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

	const FMTFRoleSetupOp& InitOp = Spec.GetInitOp();
	TEST_ASSERT_TRUE(TEXT("InitOp is set"), InitOp.IsSet());
	TEST_ASSERT_FALSE(TEXT("InitOp is client-side"), InitOp.bServerSide);

	const FMTFRoleSetupOp& CleanupOp = Spec.GetCleanupOp();
	TEST_ASSERT_TRUE(TEXT("CleanupOp is set"), CleanupOp.IsSet());
	TEST_ASSERT_FALSE(TEXT("CleanupOp is client-side"), CleanupOp.bServerSide);
	TEST_ASSERT_TRUE(TEXT("CleanupOp hash differs from InitOp hash"), CleanupOp.OpHash != InitOp.OpHash);

	TTuple<FString> Unmarshalled;
	FString UnmarshalError;
	const bool bUnmarshalled = UE::MTF::Private::UnmarshalArgsTuple(InitOp.MarshalledArgs, Unmarshalled, UnmarshalError);
	TEST_REQUIRE_TRUE(TEXT("InitOp args unmarshal succeeds"), bUnmarshalled);
	TEST_ASSERT_EQUAL_STRING(TEXT("InitOp FString arg round-trips"), *Unmarshalled.Get<0>(), TEXT("InstallMe"));
}

namespace UE::MTF::Tests::RoleSetupOpProbes
{
	class FRecordingBackendState : public IMTFBackendState
	{
	public:
		int32 RequestNoOpCalls = 0;
		int32 LastReservedIdx = INDEX_NONE;

		using IMTFBackendState::RequestAdditionalClient;

		virtual bool TickUntilLambda(FStringView, TFunctionRef<bool()>, double) override { return false; }
		virtual double GetCostMultiplier() const override { return 1.0; }
		virtual bool TryFinalize(TObjectPtr<UMTFServerRole>&, TArray<TObjectPtr<UMTFClientRole>>&) override { return false; }
		virtual bool IsInitFailed() const override { return false; }

		virtual bool RequestAdditionalClient(int32 ReservedIdx) override
		{
			++RequestNoOpCalls;
			LastReservedIdx = ReservedIdx;
			return true;
		}

		virtual void AddReferencedObjects(FReferenceCollector& /*Collector*/) override {}
		virtual FString GetReferencerName() const override { return TEXT("FRecordingBackendState"); }
	};
}

void UMTFRoleSetupOp_BackendVirtualFallback::RunTest_Implementation(UModularTestSuite* Suite)
{
	UE::MTF::Tests::RoleSetupOpProbes::FRecordingBackendState Backend;

	FMTFRoleSetupOp EmptyInit;
	FMTFRoleSetupOp EmptyCleanup;
	const bool bAcceptedEmpty = Backend.RequestAdditionalClient(7, EmptyInit, EmptyCleanup);
	TEST_ASSERT_TRUE(TEXT("Default virtual accepts empty setup ops"), bAcceptedEmpty);
	TEST_ASSERT_EQUAL_INT(TEXT("No-op overload was invoked"), Backend.RequestNoOpCalls, 1);
	TEST_ASSERT_EQUAL_INT(TEXT("Reserved idx was forwarded"), Backend.LastReservedIdx, 7);

	AddExpectedError(TEXT("setup ops supplied but this backend does not implement the InitOp/CleanupOp overload"), -1);

	FMTFRoleSetupOp PopulatedInit;
	PopulatedInit.OpHash = 0xDEADBEEFLL;
	PopulatedInit.bServerSide = false;
	FMTFRoleSetupOp PopulatedCleanup;
	const bool bAcceptedWithSetup = Backend.RequestAdditionalClient(8, PopulatedInit, PopulatedCleanup);
	TEST_ASSERT_FALSE(TEXT("Default virtual rejects setup ops on unsupporting backend"), bAcceptedWithSetup);
	TEST_ASSERT_EQUAL_INT(TEXT("No-op overload was NOT invoked when setup ops supplied"), Backend.RequestNoOpCalls, 1);
}

FString UMTFRoleSetupOp_JIPInitOpFiresOnWorker::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPInitOpFiresOnWorker::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);

	int32 JIPClientIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		JIPClientIdx = Env->RequestAdditionalClient(
			MTF_OP(TEXT("JIPFiresOnWorkerInit")), [](UWorld* /*BootWorld*/, int32 IncrementBy) -> bool
			{
				// Robust against warm-retained worker state from prior JIP tests.
				UE::MTF::Tests::RoleSetupOpProbes::GInitFireCount = IncrementBy;
				UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount = 0;
				return true;
			},
			MTF_OP(TEXT("JIPFiresOnWorkerCleanup")), [](UWorld* /*World*/) -> bool
			{
				++UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount;
				return true;
			},
			int32(7));

		TEST_REQUIRE_TRUE(TEXT("JIP client requested"), JIPClientIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("JIP slot allocated at index 1 from baseline"), JIPClientIdx, 1);

		const bool bJIPReady = Env->WaitForAdditionalClientReady(JIPClientIdx);
		TEST_REQUIRE_TRUE(TEXT("JIP client ready"), bJIPReady);
	}

	UMTFClientRole* JIPClient = Env->GetClient(JIPClientIdx);
	TEST_REQUIRE_VALID(TEXT("JIP client role"), JIPClient);

	const int32 ObservedInitCount = JIPClient->RunInline(MTF_OP(TEXT("JIPFiresOnWorkerReadInitCount")),
		[](UWorld* /*World*/) -> int32
		{
			return UE::MTF::Tests::RoleSetupOpProbes::GInitFireCount;
		});

	TEST_ASSERT_EQUAL_INT(TEXT("InitOp fired on JIP worker with the provided increment arg"), ObservedInitCount, 7);

	const int32 ObservedCleanupCountBeforeReset = JIPClient->RunInline(MTF_OP(TEXT("JIPFiresOnWorkerReadCleanupCount")),
		[](UWorld* /*World*/) -> int32
		{
			return UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount;
		});

	TEST_ASSERT_EQUAL_INT(TEXT("CleanupOp has not fired since this test's InitOp"), ObservedCleanupCountBeforeReset, 0);
}

FString UMTFRoleSetupOp_JIPInitOpFiresAfterWarmRetain::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPInitOpFiresAfterWarmRetain::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);

	int32 JIPClientIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		JIPClientIdx = Env->RequestAdditionalClient(
			MTF_OP(TEXT("JIPWarmRetainInit")), [](UWorld* /*BootWorld*/, int32 IncrementBy) -> bool
			{
				// Robust against warm-retained worker state from prior JIP tests.
				UE::MTF::Tests::RoleSetupOpProbes::GInitFireCount = IncrementBy;
				UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount = 0;
				return true;
			},
			MTF_OP(TEXT("JIPWarmRetainCleanup")), [](UWorld* /*World*/) -> bool
			{
				++UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount;
				return true;
			},
			int32(11));

		TEST_REQUIRE_TRUE(TEXT("JIP client requested"), JIPClientIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("JIP slot allocated at index 1 from baseline"), JIPClientIdx, 1);
		TEST_REQUIRE_TRUE(TEXT("JIP client ready"), Env->WaitForAdditionalClientReady(JIPClientIdx));
	}

	UMTFClientRole* JIPClient = Env->GetClient(JIPClientIdx);
	TEST_REQUIRE_VALID(TEXT("JIP client role"), JIPClient);

	const int32 ObservedInitCount = JIPClient->RunInline(MTF_OP(TEXT("JIPWarmRetainReadInitCount")),
		[](UWorld* /*World*/) -> int32
		{
			return UE::MTF::Tests::RoleSetupOpProbes::GInitFireCount;
		});

	TEST_ASSERT_EQUAL_INT(TEXT("InitOp on warm-retained slot fired with the second claim's increment"), ObservedInitCount, 11);
}

static bool ServerSeesConnectionCount(UMTFEnv* Env, UMTFServerRole* Server, int32 ExpectedCount)
{
	return Env->TickUntilInline(FMTFWaitOptions{}, Server, MTF_OP(TEXT("ServerSeesConnectionCountProbe")),
		[](UWorld* ServerWorld, int32 InExpectedCount) -> bool
		{
			UNetDriver* ServerNetDriver = ServerWorld != nullptr ? ServerWorld->GetNetDriver() : nullptr;
			return ServerNetDriver != nullptr && ServerNetDriver->ClientConnections.Num() == InExpectedCount;
		}, ExpectedCount);
}

static int32 SampleServerConnectionCount(UMTFServerRole* Server)
{
	return Server->RunInline(MTF_OP(TEXT("SampleServerConnectionCount")),
		[](UWorld* ServerWorld) -> int32
		{
			UNetDriver* ServerNetDriver = ServerWorld != nullptr ? ServerWorld->GetNetDriver() : nullptr;

			return ServerNetDriver != nullptr ? ServerNetDriver->ClientConnections.Num() : -1;
		});
}

static int32 SettleThenSampleServerConnectionCount(UMTFEnv* Env, UMTFServerRole* Server, int32 ExpectedCount)
{
	// Poll return ignored: a settle timeout surfaces through the caller's exact-count assert on the sample.
	ServerSeesConnectionCount(Env, Server, ExpectedCount);

	return SampleServerConnectionCount(Server);
}

FString UMTFRoleSetupOp_JIPAbandonFreesServerSlot::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPAbandonFreesServerSlot::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);
	TEST_REQUIRE_VALID(TEXT("Server"), Server);
	TEST_REQUIRE_TRUE(TEXT("No connection leaked into this test by an earlier test"), ServerSeesConnectionCount(Env, Server, 1));

	int32 FirstIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		FirstIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("First JIP requested"), FirstIdx != INDEX_NONE);
		TEST_REQUIRE_TRUE(TEXT("First JIP ready"), Env->WaitForAdditionalClientReady(FirstIdx));
	}

	TEST_ASSERT_TRUE(TEXT("Server sees baseline+1 connections after join"), ServerSeesConnectionCount(Env, Server, 2));

	int32 PostAbandonCount = -1;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		Env->AbandonAdditionalClientSlot(FirstIdx);
		PostAbandonCount = SettleThenSampleServerConnectionCount(Env, Server, 1);
	}

	TEST_ASSERT_EQUAL_INT(TEXT("Abandoned client has left the server at settle"), PostAbandonCount, 1);

	int32 SecondIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		SecondIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("Second JIP requested"), SecondIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("Second JIP reuses the abandoned slot"), SecondIdx, FirstIdx);
		TEST_REQUIRE_TRUE(TEXT("Second JIP ready"), Env->WaitForAdditionalClientReady(SecondIdx));
	}

	const int32 ReusedSlotCount = SettleThenSampleServerConnectionCount(Env, Server, 2);
	TEST_ASSERT_EQUAL_INT(TEXT("Reused slot holds exactly one extra connection at settle"), ReusedSlotCount, 2);
}

FString UMTFRoleSetupOp_JIPAbandonPendingBeforeReady::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPAbandonPendingBeforeReady::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);
	TEST_REQUIRE_VALID(TEXT("Server"), Server);

	int32 FirstIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		FirstIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("First JIP requested"), FirstIdx != INDEX_NONE);
	}

	Env->AbandonAdditionalClientSlot(FirstIdx);
	TEST_ASSERT_TRUE(TEXT("Slot cleared after pending abandon"), Env->GetClient(FirstIdx) == nullptr);

	int32 SecondIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		SecondIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("Second JIP requested after pending abandon"), SecondIdx != INDEX_NONE);
		TEST_REQUIRE_TRUE(TEXT("Second JIP ready"), Env->WaitForAdditionalClientReady(SecondIdx));
	}

	Env->TickAll(30);

	const int32 PostReclaimCount = SettleThenSampleServerConnectionCount(Env, Server, 2);
	TEST_ASSERT_EQUAL_INT(TEXT("Pending abandon leaves exactly one extra connection, no ghost at settle"), PostReclaimCount, 2);
}

FString UMTFRoleSetupOp_JIPAbandonPendingBeforeReady_MP::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPAbandonPendingBeforeReady_MP::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);
	TEST_REQUIRE_VALID(TEXT("Server"), Server);
	TEST_REQUIRE_TRUE(TEXT("MP: no connection leaked into this test by an earlier test"), ServerSeesConnectionCount(Env, Server, 1));

	int32 FirstIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		FirstIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("MP: first JIP requested"), FirstIdx != INDEX_NONE);
	}

	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		Env->AbandonAdditionalClientSlot(FirstIdx);
	}

	int32 SecondIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		SecondIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("MP: second JIP requested after pending abandon"), SecondIdx != INDEX_NONE);
		TEST_REQUIRE_TRUE(TEXT("MP: second JIP ready"), Env->WaitForAdditionalClientReady(SecondIdx));
	}

	Env->TickAll(30);

	const int32 PostReclaimCount = SettleThenSampleServerConnectionCount(Env, Server, 2);
	TEST_ASSERT_EQUAL_INT(TEXT("MP: pending abandon leaves exactly one extra connection, no ghost at settle"), PostReclaimCount, 2);

	Env->TickAll(30);

	// A poll cannot prove stability; a bare sample after the second settle window can (re-polling for 2 would latch a ghost's 3->2 return and hide it).
	const int32 SampledConnections = SampleServerConnectionCount(Server);

	TEST_ASSERT_EQUAL_INT(TEXT("MP: connection count samples exactly 2 after a second settle window"), SampledConnections, 2);
}

FString UMTFRoleSetupOp_JIPReclaimedClientServesOps::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPReclaimedClientServesOps::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);

	int32 FirstIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		FirstIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("First JIP requested"), FirstIdx != INDEX_NONE);
		TEST_REQUIRE_TRUE(TEXT("First JIP ready"), Env->WaitForAdditionalClientReady(FirstIdx));
	}

	Env->AbandonAdditionalClientSlot(FirstIdx);

	int32 SecondIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		SecondIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("Second JIP requested"), SecondIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("Re-claim reuses the abandoned slot"), SecondIdx, FirstIdx);
		TEST_REQUIRE_TRUE(TEXT("Second JIP ready"), Env->WaitForAdditionalClientReady(SecondIdx));
	}

	UMTFClientRole* Reclaimed = Env->GetClient(SecondIdx);
	TEST_REQUIRE_VALID(TEXT("Re-claimed client role resolves"), Reclaimed);

	const bool bServesOps = Env->TickUntilInline(FMTFWaitOptions{}, Reclaimed, MTF_OP(TEXT("re-claimed client serves ops")),
		[](UWorld* ClientWorld) -> bool
		{
			UNetDriver* ClientNetDriver = ClientWorld != nullptr ? ClientWorld->GetNetDriver() : nullptr;
			return ClientNetDriver != nullptr && ClientNetDriver->ServerConnection != nullptr;
		});
	TEST_ASSERT_TRUE(TEXT("Op executes against the re-claimed client's live connected world"), bServesOps);
}

FString UMTFRoleSetupOp_JIPEndTestTrimFreesServerSlot::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPEndTestTrimFreesServerSlot::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);
	TEST_REQUIRE_VALID(TEXT("Server"), Server);
	TEST_REQUIRE_TRUE(TEXT("No connection leaked into this test by an earlier test"), ServerSeesConnectionCount(Env, Server, 1));

	int32 JIPIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		JIPIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("JIP requested"), JIPIdx != INDEX_NONE);
		TEST_REQUIRE_TRUE(TEXT("JIP ready"), Env->WaitForAdditionalClientReady(JIPIdx));
	}

	TEST_ASSERT_TRUE(TEXT("Server sees the extra connection"), ServerSeesConnectionCount(Env, Server, 2));

	int32 PostTrimCount = -1;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		Env->EndTest();
		PostTrimCount = SettleThenSampleServerConnectionCount(Env, Server, 1);
	}

	TEST_ASSERT_EQUAL_INT(TEXT("EndTest-trimmed client has left the server at settle"), PostTrimCount, 1);
}

FString UMTFRoleSetupOp_JIPAbandonReusesSlot::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPAbandonReusesSlot::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);

	int32 FirstIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		FirstIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("First JIP requested"), FirstIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("First JIP slot is 1 from baseline"), FirstIdx, 1);

		TEST_REQUIRE_TRUE(TEXT("First JIP ready"), Env->WaitForAdditionalClientReady(FirstIdx));
	}

	TEST_REQUIRE_VALID(TEXT("First JIP client role resolves"), Env->GetClient(FirstIdx));

	Env->AbandonAdditionalClientSlot(FirstIdx);
	TEST_ASSERT_TRUE(TEXT("Slot cleared after abandon"), Env->GetClient(FirstIdx) == nullptr);

	int32 SecondIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		SecondIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("Second JIP requested"), SecondIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("Second JIP reuses the abandoned slot rather than growing"), SecondIdx, FirstIdx);

		TEST_REQUIRE_TRUE(TEXT("Second JIP ready"), Env->WaitForAdditionalClientReady(SecondIdx));
	}
}

FString UMTFRoleSetupOp_JIPAbandonReusesSlotWithInitOp::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPAbandonReusesSlotWithInitOp::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);

	int32 FirstIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		FirstIdx = Env->RequestAdditionalClient(
			MTF_OP(TEXT("JIPReusesSlotInitFirst")), [](UWorld* /*BootWorld*/, int32 IncrementBy) -> bool
			{
				UE::MTF::Tests::RoleSetupOpProbes::GInitFireCount = IncrementBy;
				UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount = 0;
				return true;
			},
			MTF_OP(TEXT("JIPReusesSlotCleanupFirst")), [](UWorld* /*World*/) -> bool
			{
				++UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount;
				return true;
			},
			int32(3));

		TEST_REQUIRE_TRUE(TEXT("First JIP requested"), FirstIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("First JIP slot is 1 from baseline"), FirstIdx, 1);

		TEST_REQUIRE_TRUE(TEXT("First JIP ready"), Env->WaitForAdditionalClientReady(FirstIdx));
	}

	TEST_REQUIRE_VALID(TEXT("First JIP client role resolves"), Env->GetClient(FirstIdx));

	Env->AbandonAdditionalClientSlot(FirstIdx);
	TEST_ASSERT_TRUE(TEXT("Slot cleared after abandon"), Env->GetClient(FirstIdx) == nullptr);

	int32 SecondIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		SecondIdx = Env->RequestAdditionalClient(
			MTF_OP(TEXT("JIPReusesSlotInitSecond")), [](UWorld* /*BootWorld*/, int32 IncrementBy) -> bool
			{
				UE::MTF::Tests::RoleSetupOpProbes::GInitFireCount = IncrementBy;
				UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount = 0;
				return true;
			},
			MTF_OP(TEXT("JIPReusesSlotCleanupSecond")), [](UWorld* /*World*/) -> bool
			{
				++UE::MTF::Tests::RoleSetupOpProbes::GCleanupFireCount;
				return true;
			},
			int32(5));

		TEST_REQUIRE_TRUE(TEXT("Second JIP requested"), SecondIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("Templated RequestAdditionalClient reuses abandoned slot rather than growing"), SecondIdx, FirstIdx);

		TEST_REQUIRE_TRUE(TEXT("Second JIP ready"), Env->WaitForAdditionalClientReady(SecondIdx));
	}
}

FString UMTFRoleSetupOp_JIPEndTestKeepsMultiClientBaseline::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

TSubclassOf<UModularTestSuite> UMTFRoleSetupOp_JIPEndTestKeepsMultiClientBaseline::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite_TwoClient::StaticClass();
}

void UMTFRoleSetupOp_JIPEndTestKeepsMultiClientBaseline::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);

	const int32 BaselineCount = Env->GetClientCount();
	TEST_REQUIRE_TRUE(TEXT("Suite declares 2 baseline clients"), BaselineCount == 2);

	UMTFClientRole* BaselineClient0 = Env->GetClient(0);
	UMTFClientRole* BaselineClient1 = Env->GetClient(1);
	TEST_REQUIRE_VALID(TEXT("Baseline client 0 present pre-JIP"), BaselineClient0);
	TEST_REQUIRE_VALID(TEXT("Baseline client 1 present pre-JIP"), BaselineClient1);

	int32 JIPIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		JIPIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("JIP requested"), JIPIdx != INDEX_NONE);
		TEST_ASSERT_EQUAL_INT(TEXT("JIP slot grows past baseline"), JIPIdx, BaselineCount);

		TEST_REQUIRE_TRUE(TEXT("JIP ready"), Env->WaitForAdditionalClientReady(JIPIdx));
	}

	TEST_REQUIRE_TRUE(TEXT("Clients grew to baseline + 1"), Env->GetClientCount() == BaselineCount + 1);

	Env->EndTest();

	TEST_ASSERT_EQUAL_INT(TEXT("EndTest shrinks to baseline width"), Env->GetClientCount(), BaselineCount);
	TEST_ASSERT_TRUE(TEXT("Baseline client 0 survives EndTest"), Env->GetClient(0) == BaselineClient0);
	TEST_ASSERT_TRUE(TEXT("Baseline client 1 survives EndTest"), Env->GetClient(1) == BaselineClient1);
}

FString UMTFRoleSetupOp_JIPEndTestDrainCompletesInsideReset::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UMTFRoleSetupOp_JIPEndTestDrainCompletesInsideReset::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* /*Client*/)
{
	TEST_REQUIRE_VALID(TEXT("Env"), Env);
	TEST_REQUIRE_VALID(TEXT("Server"), Server);

	// The reset skips the departure drain under -MTF.NoTimeouts, so the inside-the-reset invariant does not hold there.
	if (UE::MTF::AreTimeoutsSuppressed())
	{
		return;
	}

	TEST_REQUIRE_TRUE(TEXT("No connection leaked into this test by an earlier test"), ServerSeesConnectionCount(Env, Server, 1));

	int32 JIPIdx = INDEX_NONE;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		JIPIdx = Env->RequestAdditionalClient();
		TEST_REQUIRE_TRUE(TEXT("JIP requested"), JIPIdx != INDEX_NONE);
		TEST_REQUIRE_TRUE(TEXT("JIP ready"), Env->WaitForAdditionalClientReady(JIPIdx));
	}

	TEST_ASSERT_TRUE(TEXT("Server sees the extra connection"), ServerSeesConnectionCount(Env, Server, 2));

	int32 ConnectionsWhenEndTestReturned = -1;
	{
		[[maybe_unused]] FMTFScopedSuspendErrorCapture Suppress;

		Env->EndTest();

		ConnectionsWhenEndTestReturned = Server->RunInline(MTF_OP(TEXT("JIPDrainReadConnectionCount")),
			[](UWorld* ServerWorld) -> int32
			{
				UNetDriver* ServerNetDriver = ServerWorld != nullptr ? ServerWorld->GetNetDriver() : nullptr;

				return ServerNetDriver != nullptr ? ServerNetDriver->ClientConnections.Num() : -1;
			});
	}

	TEST_ASSERT_EQUAL_INT(TEXT("Server finished processing the departure before EndTest returned"), ConnectionsWhenEndTestReturned, 1);
}
