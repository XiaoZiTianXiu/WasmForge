// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_AdoptInsertion.h"

#include "E2E/MTFE2EWarmPool.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFAcc_AdoptInsertion)

void UMTFAcc_AdoptInsertion::RunTest_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	using namespace UE::MTF::E2E;

	FMTFE2EWarmPool Pool;
	const FGuid TopologyGuid = FGuid::NewGuid();

	// Mirrors the internal NAME_Server / ClientRoleName constants, which live in a private header.
	const FName ServerRole(TEXT("Server"));
	const FName ClientRole(TEXT("Client0"));

	const bool bAdoptedServer = Pool.AdoptAdvertisedWorker(ServerRole, FMessageAddress(), EWorkerLifetime::Borrowed, TopologyGuid);
	const bool bAdoptedClient = Pool.AdoptAdvertisedWorker(ClientRole, FMessageAddress(), EWorkerLifetime::Foreign, TopologyGuid);

	TEST_ASSERT_TRUE(TEXT("first adopt reports insertion"), bAdoptedServer);
	TEST_ASSERT_TRUE(TEXT("second adopt reports insertion"), bAdoptedClient);
	TEST_ASSERT_TRUE(TEXT("both adopted slots are present"), Pool.GetSlotCount() == 2);

	EWorkerLifetime ServerLifetime = EWorkerLifetime::Owned;
	EWorkerLifetime ClientLifetime = EWorkerLifetime::Owned;
	TEST_ASSERT_TRUE(TEXT("adopted server slot is Borrowed"), Pool.TryGetSlotLifetime(ServerRole, ServerLifetime) && ServerLifetime == EWorkerLifetime::Borrowed);
	TEST_ASSERT_TRUE(TEXT("adopted client slot is Foreign"), Pool.TryGetSlotLifetime(ClientRole, ClientLifetime) && ClientLifetime == EWorkerLifetime::Foreign);

	int32 ClaimedServers = 0;
	TArray<bool> ClaimedClientIndices;
	const bool bClaimed = Pool.TryClaim(1, 1, TopologyGuid, ClaimedServers, ClaimedClientIndices);

	TEST_ASSERT_TRUE(TEXT("TryClaim succeeds against the adopted slots"), bClaimed);
	TEST_ASSERT_TRUE(TEXT("TryClaim selected the Process-less adopted server"), ClaimedServers == 1);
	TEST_ASSERT_TRUE(TEXT("TryClaim selected the Process-less adopted client"), ClaimedClientIndices.Num() == 1 && ClaimedClientIndices[0]);
}

#if !UE_BUILD_SHIPPING
namespace
{
	bool HasWireSend(const UE::MTF::E2E::FMTFE2EWarmPool& Pool, FName Kind, const FMessageAddress& Target)
	{
		for (const UE::MTF::E2E::FMTFWireSendRecord& Record : Pool.GetWireSendLog())
		{
			if (Record.Kind == Kind && Record.Target == Target)
			{
				return true;
			}
		}

		return false;
	}
}
#endif

void UMTFAcc_LifetimeTeardown::RunTest_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	using namespace UE::MTF::E2E;

	TEST_ASSERT_TRUE(TEXT("Owned recycles via reset"), ShouldResetOnRecycle(EWorkerLifetime::Owned));
	TEST_ASSERT_TRUE(TEXT("Borrowed recycles via reset"), ShouldResetOnRecycle(EWorkerLifetime::Borrowed));
	TEST_ASSERT_FALSE(TEXT("Foreign is never reset on recycle"), ShouldResetOnRecycle(EWorkerLifetime::Foreign));

	TEST_ASSERT_FALSE(TEXT("Owned is not shut down on kill"), ShouldShutdownOnKill(EWorkerLifetime::Owned));
	TEST_ASSERT_TRUE(TEXT("Borrowed exits via shutdown on kill"), ShouldShutdownOnKill(EWorkerLifetime::Borrowed));
	TEST_ASSERT_FALSE(TEXT("Foreign is not shut down on kill"), ShouldShutdownOnKill(EWorkerLifetime::Foreign));

#if !UE_BUILD_SHIPPING
	const FName BorrowedRole(TEXT("Server"));
	const FName ForeignRole(TEXT("Client0"));

	// Release recycles Owned/Borrowed via Reset but must never reset the Foreign worker.
	{
		FMTFE2EWarmPool Pool;
		const FGuid Guid = FGuid::NewGuid();
		const FMessageAddress BorrowedAddr = FMessageAddress::NewAddress();
		const FMessageAddress ForeignAddr = FMessageAddress::NewAddress();

		Pool.AdoptAdvertisedWorker(BorrowedRole, BorrowedAddr, EWorkerLifetime::Borrowed, Guid);
		Pool.AdoptAdvertisedWorker(ForeignRole, ForeignAddr, EWorkerLifetime::Foreign, Guid);

		int32 ClaimedServers = 0;
		TArray<bool> ClaimedClientIndices;
		Pool.TryClaim(1, 1, Guid, ClaimedServers, ClaimedClientIndices);

		Pool.ResetWireSendLog();
		Pool.Release();

		TEST_ASSERT_TRUE(TEXT("Release resets the Borrowed worker"), HasWireSend(Pool, TEXT("Reset"), BorrowedAddr));
		TEST_ASSERT_FALSE(TEXT("Release never resets the Foreign worker"), HasWireSend(Pool, TEXT("Reset"), ForeignAddr));
	}

	// ReleaseAndKill shuts down the Borrowed worker but must never shut down or reset the Foreign worker.
	{
		FMTFE2EWarmPool Pool;
		const FGuid Guid = FGuid::NewGuid();
		const FMessageAddress BorrowedAddr = FMessageAddress::NewAddress();
		const FMessageAddress ForeignAddr = FMessageAddress::NewAddress();

		Pool.AdoptAdvertisedWorker(BorrowedRole, BorrowedAddr, EWorkerLifetime::Borrowed, Guid);
		Pool.AdoptAdvertisedWorker(ForeignRole, ForeignAddr, EWorkerLifetime::Foreign, Guid);

		int32 ClaimedServers = 0;
		TArray<bool> ClaimedClientIndices;
		Pool.TryClaim(1, 1, Guid, ClaimedServers, ClaimedClientIndices);

		Pool.ResetWireSendLog();
		Pool.ReleaseAndKill();

		TEST_ASSERT_TRUE(TEXT("ReleaseAndKill shuts down the Borrowed worker"), HasWireSend(Pool, TEXT("Shutdown"), BorrowedAddr));
		TEST_ASSERT_FALSE(TEXT("ReleaseAndKill never shuts down the Foreign worker"), HasWireSend(Pool, TEXT("Shutdown"), ForeignAddr));
		TEST_ASSERT_FALSE(TEXT("ReleaseAndKill never resets the Foreign worker"), HasWireSend(Pool, TEXT("Reset"), ForeignAddr));
	}

	// Configure recycles a still-configured Borrowed slot via Reset but must never reset the Foreign worker.
	{
		FMTFE2EWarmPool Pool;
		const FGuid Guid = FGuid::NewGuid();
		const FMessageAddress BorrowedAddr = FMessageAddress::NewAddress();
		const FMessageAddress ForeignAddr = FMessageAddress::NewAddress();

		Pool.AdoptAdvertisedWorker(BorrowedRole, BorrowedAddr, EWorkerLifetime::Borrowed, Guid);
		Pool.AdoptAdvertisedWorker(ForeignRole, ForeignAddr, EWorkerLifetime::Foreign, Guid);

		int32 ClaimedServers = 0;
		TArray<bool> ClaimedClientIndices;
		Pool.TryClaim(1, 1, Guid, ClaimedServers, ClaimedClientIndices);

		Pool.SetRoleConfiguredForTest(BorrowedRole, true);
		Pool.SetRoleConfiguredForTest(ForeignRole, true);

		Pool.Configure(Guid, FString(), TMap<FName, TMap<FString, FString>>());

		TEST_ASSERT_TRUE(TEXT("Configure resets the still-configured Borrowed worker"), Pool.IsSlotResetting(BorrowedRole));
		TEST_ASSERT_FALSE(TEXT("Configure never resets the Foreign worker"), Pool.IsSlotResetting(ForeignRole));
	}

	// ClaimAdditionalClient resets a still-configured slot before re-Configure but must never reset the Foreign worker.
	{
		FMTFE2EWarmPool Pool;
		const FGuid Guid = FGuid::NewGuid();
		const FMessageAddress ForeignAddr = FMessageAddress::NewAddress();

		Pool.AdoptAdvertisedWorker(ForeignRole, ForeignAddr, EWorkerLifetime::Foreign, Guid);
		Pool.Configure(Guid, FString(), TMap<FName, TMap<FString, FString>>());
		Pool.SetRoleConfiguredForTest(ForeignRole, true);

		FMessageAddress ClaimedAddr;
		FName ClaimedRole;
		Pool.ClaimAdditionalClient(0, ClaimedAddr, ClaimedRole);

		TEST_ASSERT_FALSE(TEXT("ClaimAdditionalClient never resets the Foreign worker"), Pool.IsSlotResetting(ForeignRole));
	}
#endif
}

void UMTFAcc_SeededSessionGuid::RunTest_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	const FGuid ExpectedSeed(0x11112222, 0x33334444, 0x55556666, 0x77778888);
	const FGuid AppSessionId(0x9999AAAA, 0xBBBBCCCC, 0xDDDDEEEE, 0xFFFF0000);
	const FString SeededCommandLine = FString::Printf(TEXT("Boot -MTF.E2E.SessionGuid=%s -unattended"), *ExpectedSeed.ToString(EGuidFormats::Digits));

	const FGuid SeededGuid = UE::MTF::E2E::ResolvePoolSessionGuid(*SeededCommandLine, /*bInSession=*/false, FGuid());
	TEST_ASSERT_TRUE(TEXT("ResolvePoolSessionGuid returns the seed when -MTF.E2E.SessionGuid is present"), SeededGuid == ExpectedSeed);

	const FGuid SeedWinsInSession = UE::MTF::E2E::ResolvePoolSessionGuid(*SeededCommandLine, /*bInSession=*/true, AppSessionId);
	TEST_ASSERT_TRUE(TEXT("ResolvePoolSessionGuid prefers the explicit seed over the app session id"), SeedWinsInSession == ExpectedSeed);

	const TOptional<FGuid> ParsedSeed = UE::MTF::E2E::ParseExplicitSessionSeed(*SeededCommandLine);
	TEST_ASSERT_TRUE(TEXT("ParseExplicitSessionSeed reports the seed when -MTF.E2E.SessionGuid is present"), ParsedSeed.IsSet() && ParsedSeed.GetValue() == ExpectedSeed);

	const TOptional<FGuid> NoSeed = UE::MTF::E2E::ParseExplicitSessionSeed(TEXT("Boot -unattended"));
	TEST_ASSERT_TRUE(TEXT("ParseExplicitSessionSeed is unset when -MTF.E2E.SessionGuid is absent"), !NoSeed.IsSet());

	const FGuid InSessionGuid = UE::MTF::E2E::ResolvePoolSessionGuid(TEXT("Boot -unattended"), /*bInSession=*/true, AppSessionId);
	TEST_ASSERT_TRUE(TEXT("ResolvePoolSessionGuid keys off the app session id when in a session and unseeded"), InSessionGuid == AppSessionId);

	const FGuid MintedGuid = UE::MTF::E2E::ResolvePoolSessionGuid(TEXT("Boot -unattended"), /*bInSession=*/false, FGuid());
	TEST_ASSERT_TRUE(TEXT("ResolvePoolSessionGuid mints a valid guid when standalone and unseeded"), MintedGuid.IsValid());
	TEST_ASSERT_TRUE(TEXT("ResolvePoolSessionGuid does not return the seed when the flag is absent"), MintedGuid != ExpectedSeed);
}

void UMTFAcc_SlotSnapshots::RunTest_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	using namespace UE::MTF::E2E;

	FMTFE2EWarmPool Pool;
	const FGuid TopologyGuid = FGuid::NewGuid();
	const FName ServerRole(TEXT("Server"));
	const FName ClientRole(TEXT("Client0"));

	Pool.AdoptAdvertisedWorker(ServerRole, FMessageAddress(), EWorkerLifetime::Borrowed, TopologyGuid);
	Pool.AdoptAdvertisedWorker(ClientRole, FMessageAddress(), EWorkerLifetime::Foreign, TopologyGuid);

	const TArray<FWarmPoolSlotSnapshot> Snapshots = Pool.GetSlotSnapshots();
	TEST_REQUIRE_TRUE(TEXT("Snapshot count matches slot count"), Snapshots.Num() == 2);

	const FWarmPoolSlotSnapshot* ServerSnapshot = Snapshots.FindByPredicate([ServerRole](const FWarmPoolSlotSnapshot& Snapshot) { return Snapshot.RoleTag == ServerRole; });
	TEST_REQUIRE_TRUE(TEXT("Server snapshot present"), ServerSnapshot != nullptr);
	TEST_ASSERT_TRUE(TEXT("Adopted server snapshot is Idle"), ServerSnapshot->State == EWarmPoolSlotState::Idle);
	TEST_ASSERT_TRUE(TEXT("Adopted server snapshot carries its Lifetime"), ServerSnapshot->Lifetime == EWorkerLifetime::Borrowed);
	TEST_ASSERT_TRUE(TEXT("A Process-less adopted slot reports no PID"), ServerSnapshot->ProcessId == 0);

	const FWarmPoolSlotSnapshot* ClientSnapshot = Snapshots.FindByPredicate([ClientRole](const FWarmPoolSlotSnapshot& Snapshot) { return Snapshot.RoleTag == ClientRole; });
	TEST_REQUIRE_TRUE(TEXT("Client snapshot present"), ClientSnapshot != nullptr);
	TEST_ASSERT_TRUE(TEXT("Adopted client snapshot carries its Lifetime"), ClientSnapshot->Lifetime == EWorkerLifetime::Foreign);
}

void UMTFAcc_ExplicitKillSlot::RunTest_E2E_Implementation(UMTFEnv* /*Env*/, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	using namespace UE::MTF::E2E;

	FMTFE2EWarmPool Pool;
	const FGuid TopologyGuid = FGuid::NewGuid();
	const FName ForeignRole(TEXT("Client0"));

	Pool.AdoptAdvertisedWorker(ForeignRole, FMessageAddress::NewAddress(), EWorkerLifetime::Foreign, TopologyGuid);
	TEST_REQUIRE_TRUE(TEXT("Adopted slot is present before kill"), Pool.GetSlotCount() == 1);

	const bool bKilledWithWrongPid = Pool.KillSlot(ForeignRole, TopologyGuid, 12345);
	TEST_ASSERT_FALSE(TEXT("KillSlot refuses a nonzero ExpectedProcessId against a Process-less slot"), bKilledWithWrongPid);
	TEST_ASSERT_TRUE(TEXT("A refused kill leaves the slot in place"), Pool.GetSlotCount() == 1);

	const bool bKilled = Pool.KillSlot(ForeignRole, TopologyGuid);
	TEST_ASSERT_TRUE(TEXT("KillSlot reports success for a matching RoleTag + guid"), bKilled);
	TEST_ASSERT_TRUE(TEXT("KillSlot removed the slot"), Pool.GetSlotCount() == 0);

	const bool bKilledAgain = Pool.KillSlot(ForeignRole, TopologyGuid);
	TEST_ASSERT_FALSE(TEXT("KillSlot is a no-op when the slot was already removed"), bKilledAgain);
}
