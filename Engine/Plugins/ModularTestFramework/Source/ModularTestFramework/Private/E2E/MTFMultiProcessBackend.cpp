// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFMultiProcessBackend.h"

#include "E2E/ModularTestE2ESuite.h"
#include "E2E/MTFE2ELog.h"
#include "E2E/MTFE2EWarmPool.h"
#include "E2E/MTFInitReadiness.h"
#include "E2E/MTFOpRegistry.h"
#include "E2E/MTFRemoteRoles.h"
#include "E2E/MTFRoles.h"
#include "E2E/MTFWaitHeartbeat.h"
#include "E2E/MTFWireMessages.h"
#include "E2E/MTFWireSession.h"
#include "E2E/MTFWorkerLaunchStrategy.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#if WITH_MODULAR_TEST_RUNNER
#include "IAutomationControllerModule.h"
#endif
#include "ModularTest.h"
#include "ModularTestSuite.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"
#include "Engine/Engine.h"
#include "Misc/CommandLine.h"
#include "Misc/MonitoredProcess.h"
#include "Misc/Parse.h"
#include "Misc/Timespan.h"
#include "Modules/ModuleManager.h"
#include "UObject/CoreNet.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"

DEFINE_LOG_CATEGORY(LogMTFE2EProc);

static TAutoConsoleVariable<int32> CVarMTFSharedEnvBoundaries(
	TEXT("MTF.SharedEnvBoundaries"),
	1,
	TEXT("Adjacent suites whose resolved environment is identical skip the Reset/travel cycle between them. Set 0 to force the full boundary everywhere."));

namespace UE::MTF::E2E
{
	bool IsRoleReadyForInit(const FMTFRoleInitReadinessInputs& Inputs)
	{
		return Inputs.bWireReportsConfigured && !Inputs.bClaimedSlotRecycling;
	}

	EMTFClientConnectRetry DecideClientConnectRetry(const FMTFClientConnectRetryInputs& Inputs)
	{
		if (!Inputs.bFrameworkDrivesConnect || !Inputs.bConnectDispatched || Inputs.bClientEverConnected)
		{
			return EMTFClientConnectRetry::Wait;
		}

		if (!Inputs.bHasRecordedAttempt || Inputs.SecondsSinceLastAttempt < Inputs.RetryIntervalSeconds)
		{
			return EMTFClientConnectRetry::Wait;
		}

		if (!Inputs.bServerSettled || !Inputs.bHasServerListenAddress)
		{
			return EMTFClientConnectRetry::Wait;
		}

		if (!Inputs.bTimeoutsSuppressed && Inputs.RetriesUsed >= Inputs.MaxRetries)
		{
			return EMTFClientConnectRetry::Fail;
		}

		return EMTFClientConnectRetry::Redispatch;
	}
}

namespace
{
	struct FMTFInitTimeouts
	{
		double Handshake = 0.0;
		double Ceiling = 0.0;
		double BusSettle = 0.0;
	};

	FMTFInitTimeouts GetInitTimeouts(double BackendCost)
	{
		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double Scale = UE::MTF::GetEffectiveTimeoutScale();
		return FMTFInitTimeouts{
			Settings->HandshakeSeconds * Scale * BackendCost,
			Settings->OverallCeilingSeconds * Scale * BackendCost,
			Settings->BusSettleSeconds * Scale * BackendCost
		};
	}
}

namespace
{
	FMTFOpInvocation ToWireInvocation(const FMTFRoleSetupOp& Spec)
	{
		FMTFOpInvocation Wire;
		Wire.OpHash = Spec.OpHash;
		Wire.bServerSide = Spec.bServerSide;
		Wire.MarshalledArgs = Spec.MarshalledArgs;
		return Wire;
	}
}

FMTFMultiProcessBackend::FMTFMultiProcessBackend(UMTFEnv* InOwningEnv, const FMTFEnvBuilder& Builder)
	: OwningEnv(InOwningEnv)
{
	int32 ServerRoleIdx = INDEX_NONE;
	TArray<int32> ClientRoleIndices;
	TMap<FName, TMap<FString, FString>> LocalRoleCVarOverrides;
	TMap<FName, FMTFOpInvocation> LocalRoleInitOps;
	TMap<FName, FMTFOpInvocation> LocalRoleCleanupOps;

	const TArray<FMTFRoleSpec>& Roles = Builder.GetRoles();
	int32 ClientIndex = 0;
	for (int32 RoleIdx = 0; RoleIdx < Roles.Num(); ++RoleIdx)
	{
		const FMTFRoleSpec& Spec = Roles[RoleIdx];
		const FName RoleTag = Spec.IsServer() ? UE::MTF::E2E::NAME_Server : UE::MTF::E2E::ClientRoleName(ClientIndex);

		if (Spec.IsServer())
		{
			if (ServerRoleIdx == INDEX_NONE)
			{
				ServerRoleIdx = RoleIdx;
			}
		}
		else
		{
			ClientRoleIndices.Add(RoleIdx);
		}

		if (Spec.GetCVarOverrides().Num() > 0)
		{
			LocalRoleCVarOverrides.Add(RoleTag, Spec.GetCVarOverrides());
		}

		if (Spec.GetInitOp().IsSet())
		{
			LocalRoleInitOps.Add(RoleTag, ToWireInvocation(Spec.GetInitOp()));
		}

		if (Spec.GetCleanupOp().IsSet())
		{
			LocalRoleCleanupOps.Add(RoleTag, ToWireInvocation(Spec.GetCleanupOp()));
		}

		if (!Spec.IsServer())
		{
			++ClientIndex;
			++RequestedClientCount;
		}
	}

	const FMTFResolvedRoleConfig* ResolvedServer = nullptr;
	if (ServerRoleIdx != INDEX_NONE && InOwningEnv != nullptr)
	{
		ResolvedServer = &InOwningEnv->GetResolvedRoleConfig(ServerRoleIdx);
	}

	TArray<const FMTFResolvedRoleConfig*> ResolvedClients;
	ResolvedClients.Reserve(ClientRoleIndices.Num());
	for (int32 ClientRoleIdx : ClientRoleIndices)
	{
		ResolvedClients.Add(InOwningEnv != nullptr ? &InOwningEnv->GetResolvedRoleConfig(ClientRoleIdx) : nullptr);
	}

	BeginInit(ResolvedServer, ResolvedClients, LocalRoleCVarOverrides, LocalRoleInitOps, LocalRoleCleanupOps);
}

FMTFMultiProcessBackend::~FMTFMultiProcessBackend()
{
	ShutdownWorkers();
}

FMTFWireSession* FMTFMultiProcessBackend::GetActiveWireSession() const
{
	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();
	return Pool != nullptr ? Pool->GetWireSession() : nullptr;
}

void FMTFMultiProcessBackend::KickoffFindClaim(UE::MTF::E2E::FMTFE2EWarmPool* Pool, int32 GapServers)
{
	// External-session and rendering roles are never adopted: a co-session worker was launched with framework args (boot URL, -nomcp, the controller's binary, -NullRHI), and adopting it would stamp the claim identity onto spawn args that were never checked.
	// Roles with suite-specific extra worker args are never adopted either: the co-session worker was not launched with them.
	const UModularTestSuite* OwningSuite = OwningEnv.IsValid() ? Cast<UModularTestSuite>(OwningEnv->GetOuter()) : nullptr;
	FindClaimGapRoles.Reset();
	if (GapServers > 0 && !IsServerSessionExternal() && (OwningSuite == nullptr || OwningSuite->GetExtraServerCmdlineArgs().IsEmpty()))
	{
		FindClaimGapRoles.Add(UE::MTF::E2E::NAME_Server);
	}

	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		const bool bUnclaimed = !ClaimedClientIndices.IsValidIndex(ClientIndex) || !ClaimedClientIndices[ClientIndex];

		if (bUnclaimed && !IsClientSessionExternal(ClientIndex) && !IsClientRendering(ClientIndex) && (OwningSuite == nullptr || OwningSuite->GetExtraClientCmdlineArgs(ClientIndex).IsEmpty()))
		{
			FindClaimGapRoles.Add(UE::MTF::E2E::ClientRoleName(ClientIndex));
		}
	}

	if (FindClaimGapRoles.IsEmpty())
	{
		SpawnGapAndConfigure();
		return;
	}

	// Clear prior-life advertisements so HasWorkerAdvertised stays false until the woken worker re-advertises; otherwise find/claim adopts a dead address.
	for (const FName& GapRole : FindClaimGapRoles)
	{
		Pool->ClearWorkerAdvertisement(GapRole);
	}

	Pool->RequestWorkerCensus(/*bResetDiscovered=*/true);

	bFindClaimActive = true;
	bFindClaimBootstrapSent = false;
	FindClaimStartTime = FPlatformTime::Seconds();
	FindClaimLastCensusTime = FindClaimStartTime;
	FindClaimAssignedRoles.Reset();
	FindClaimAdoptedRoles.Reset();

	UE_LOGF(LogMTFE2EProc, Log, "MultiProcess find/claim: census requested for %d gap role(s)", FindClaimGapRoles.Num());
}

void FMTFMultiProcessBackend::BuildFindClaimAssignment(const TArray<FMTFDiscoveredWorker>& Discovered, TMap<FGuid, FName>& OutInstanceRoles) const
{
	TArray<FName> UnassignedRoles = FindClaimGapRoles;
	TArray<const FMTFDiscoveredWorker*> DormantWorkers;

	// A worker a prior census already woke is pinned to that role; it cannot take another.
	for (const FMTFDiscoveredWorker& Worker : Discovered)
	{
		if (Worker.WokenRoleTag != NAME_None)
		{
			if (UnassignedRoles.Remove(Worker.WokenRoleTag) > 0)
			{
				OutInstanceRoles.Add(Worker.InstanceId, Worker.WokenRoleTag);
			}

			continue;
		}

		DormantWorkers.Add(&Worker);
	}

	for (const FName& GapRole : UnassignedRoles)
	{
		const bool bServerRole = GapRole == UE::MTF::E2E::NAME_Server;

		for (int32 WorkerIndex = 0; WorkerIndex < DormantWorkers.Num(); ++WorkerIndex)
		{
			if (DormantWorkers[WorkerIndex]->bDedicatedServer == bServerRole)
			{
				OutInstanceRoles.Add(DormantWorkers[WorkerIndex]->InstanceId, GapRole);
				DormantWorkers.RemoveAt(WorkerIndex);
				break;
			}
		}
	}
}

void FMTFMultiProcessBackend::DriveFindClaim()
{
	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();
	if (Pool == nullptr)
	{
		bFindClaimActive = false;
		SpawnGapAndConfigure();
		return;
	}

	Pool->ProgressAllSlots();

	const bool bSuppressTimeouts = UE::MTF::AreTimeoutsSuppressed();
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double EmptyCensusBudget = bSuppressTimeouts ? 60.0 : 6.0 * Scale;
	const double CensusBudget = bSuppressTimeouts ? 60.0 : 30.0 * Scale;
	const double CensusRebroadcastInterval = 2.0;
	const double WakeBudget = bSuppressTimeouts ? 600.0 : 60.0 * Scale;
	const double Now = FPlatformTime::Seconds();

	// Census phase: wait until every gap role has an assignable responder or the census budget expires, then broadcast the wake once.
	if (!bFindClaimBootstrapSent)
	{
		const TArray<FMTFDiscoveredWorker> Discovered = Pool->GetDiscoveredWorkers();

		TMap<FGuid, FName> InstanceRoles;
		BuildFindClaimAssignment(Discovered, InstanceRoles);

		// An empty mesh falls back to spawning fast; once anyone has answered, allow the full window for the rest.
		const double Budget = Discovered.IsEmpty() ? EmptyCensusBudget : CensusBudget;
		if (InstanceRoles.Num() < FindClaimGapRoles.Num() && (Now - FindClaimStartTime) < Budget)
		{
			// Re-ping without resetting: a worker can miss the kickoff broadcast, and accumulating keeps those that already answered.
			if ((Now - FindClaimLastCensusTime) >= CensusRebroadcastInterval)
			{
				Pool->RequestWorkerCensus(/*bResetDiscovered=*/false);
				FindClaimLastCensusTime = Now;
			}

			return;
		}

		if (InstanceRoles.IsEmpty())
		{
			UE_LOGF(LogMTFE2EProc, Log, "MultiProcess find/claim: no assignable co-session workers discovered in %.0fs (%d responder(s)); spawning the gap", Budget, Discovered.Num());
			bFindClaimActive = false;
			SpawnGapAndConfigure();
			return;
		}

		for (const TPair<FGuid, FName>& Assignment : InstanceRoles)
		{
			FindClaimAssignedRoles.Add(Assignment.Value);
		}

		UE_LOGF(LogMTFE2EProc, Log, "MultiProcess find/claim: discovered %d worker(s); waking %d for the gap", Discovered.Num(), InstanceRoles.Num());
		Pool->BroadcastBootstrap(InstanceRoles);

		bFindClaimBootstrapSent = true;
		FindClaimBroadcastTime = Now;
		return;
	}

	// Wake phase: adopt each assigned role as it advertises into the pool's wire session.
	for (const FName& RoleTag : FindClaimAssignedRoles)
	{
		if (FindClaimAdoptedRoles.Contains(RoleTag))
		{
			continue;
		}

		FMessageAddress WorkerAddr;
		if (!Pool->HasWorkerAdvertised(RoleTag) || !Pool->GetAdvertisedWorkerAddress(RoleTag, WorkerAddr))
		{
			continue;
		}

		Pool->AdoptAdvertisedWorker(RoleTag, WorkerAddr, Pool->GetCoSessionAdoptLifetime(), SuiteConfigGuid);
		if (Pool->ClaimAdoptedSlot(RoleTag, SuiteConfigGuid))
		{
			RecordClaimedRole(RoleTag);
		}
		else
		{
			UE_LOGF(LogMTFE2EProc, Warning, "MultiProcess find/claim: adopted %ls had no claimable slot; leaving it for the spawn block", *RoleTag.ToString());
		}

		FindClaimAdoptedRoles.Add(RoleTag);
		UE_LOGF(LogMTFE2EProc, Log, "MultiProcess find/claim: adopted woken %ls", *RoleTag.ToString());
	}

	const bool bAllAdopted = FindClaimAdoptedRoles.Num() >= FindClaimAssignedRoles.Num();
	if (!bAllAdopted && (Now - FindClaimBroadcastTime) < WakeBudget)
	{
		return;
	}

	for (const FName& RoleTag : FindClaimAssignedRoles)
	{
		if (!FindClaimAdoptedRoles.Contains(RoleTag))
		{
			UE_LOGF(LogMTFE2EProc, Warning, "MultiProcess find/claim: woken %ls did not advertise within %.0fs", *RoleTag.ToString(), WakeBudget);
		}
	}

	bFindClaimActive = false;
	SpawnGapAndConfigure();
}

void FMTFMultiProcessBackend::BeginInit(const FMTFResolvedRoleConfig* InResolvedServer, const TArray<const FMTFResolvedRoleConfig*>& InResolvedClients, const TMap<FName, TMap<FString, FString>>& InRoleCVarOverrides, const TMap<FName, FMTFOpInvocation>& InRoleInitOps, const TMap<FName, FMTFOpInvocation>& InRoleCleanupOps)
{
	checkf(InResolvedServer != nullptr, TEXT("MultiProcess backend requires a server role"));

	const UModularTestSuite* OwningSuite = OwningEnv.IsValid() ? Cast<UModularTestSuite>(OwningEnv->GetOuter()) : nullptr;

	SuiteConfigGuid = UE::MTF::E2E::ComputeSuiteClaimIdentity(OwningSuite, *InResolvedServer, InResolvedClients);

	// Suite-only consent, no cvar term: the cvar can flip between this suite's init and its detach, so it gates at arm time instead. Recycling suites (declared or forced via -MTF.RecycleEnvBetweenTests) and suites that drive their own client connect need the full boundary.
	const UE2EModularTestSuite* OwningE2ESuite = Cast<UE2EModularTestSuite>(OwningSuite);
	const bool bRecyclesPerTest = OwningE2ESuite == nullptr || OwningE2ESuite->ShouldRecycleEnvBetweenTests() || FParse::Param(FCommandLine::Get(), TEXT("MTF.RecycleEnvBetweenTests"));
	bSuiteAllowsSharedEnvBoundary = OwningE2ESuite != nullptr && OwningE2ESuite->AllowSharedEnvBoundary() && OwningE2ESuite->ShouldFrameworkConnectClient() && !bRecyclesPerTest;

	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::EnsurePool();
	if (Pool == nullptr || Pool->GetWireSession() == nullptr)
	{
		Phase = EPhase::Failed;
		InitErrorText = TEXT("MultiProcess init: warm pool unavailable or pool WireSession null");
		UE_LOGF(LogMTFE2EProc, Error, "%ls", *InitErrorText);
		return;
	}

	if (!Pool->TryClaim(/*RequiredServers=*/1, RequestedClientCount, SuiteConfigGuid, ClaimedServers, ClaimedClientIndices))
	{
		Phase = EPhase::Failed;
		InitErrorText = TEXT("MultiProcess init: warm pool busy (another backend bound)");
		UE_LOGF(LogMTFE2EProc, Error, "%ls", *InitErrorText);
		return;
	}

	bUsingPool = true;

	// AdvanceInit resolves these as pool slots advertise; empty is fine while slots are still Spawning.
	ServerWorkerAddr = FMessageAddress();
	ClientWorkerAddrs.Reset();
	ClientWorkerAddrs.SetNum(RequestedClientCount);
	ClientEverConnected.Init(false, RequestedClientCount);
	ClientConnectRetryCounts.Init(0, RequestedClientCount);

	// Copy the spawn inputs now: the CVar/op maps are constructor-owned (dangle once the ctor returns) and the resolved configs are Env-owned; both must outlive a deferred find/claim poll.
	DeferredInit.ResolvedServer = *InResolvedServer;
	DeferredInit.ResolvedClients.Reset();
	DeferredInit.ResolvedClients.SetNum(RequestedClientCount);
	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		if (InResolvedClients.IsValidIndex(ClientIndex) && InResolvedClients[ClientIndex] != nullptr)
		{
			DeferredInit.ResolvedClients[ClientIndex] = *InResolvedClients[ClientIndex];
		}
	}

	DeferredInit.RoleCVarOverrides = InRoleCVarOverrides;
	DeferredInit.RoleInitOps = InRoleInitOps;
	DeferredInit.RoleCleanupOps = InRoleCleanupOps;
	DeferredInit.PoolSessionGuid = Pool->GetSessionGuid();
	DeferredInit.ExtraServerArgs = OwningSuite != nullptr ? OwningSuite->GetExtraServerCmdlineArgs() : FString();
	DeferredInit.ExtraClientArgs.Reset();
	DeferredInit.ExtraClientArgs.SetNum(RequestedClientCount);
	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		DeferredInit.ExtraClientArgs[ClientIndex] = OwningSuite != nullptr ? OwningSuite->GetExtraClientCmdlineArgs(ClientIndex) : FString();
	}

	int32 ClaimedClients = 0;
	for (bool bIndexClaimed : ClaimedClientIndices)
	{
		if (bIndexClaimed)
		{
			++ClaimedClients;
		}
	}

	SpawnTime = FPlatformTime::Seconds();
	const FMTFInitTimeouts InitTimeouts = GetInitTimeouts(GetCostMultiplier());
	UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: pool path armed (claimed=%dS+%dC handshake=%.1fs ceiling=%.1fs)", ClaimedServers, ClaimedClients, InitTimeouts.Handshake, InitTimeouts.Ceiling);

	// Only attempt co-session adoption when workers are expected; a standalone editor has none and must self-spawn.
	const int32 GapServers = 1 - ClaimedServers;
	const int32 GapClients = RequestedClientCount - ClaimedClients;
	if ((GapServers > 0 || GapClients > 0) && Pool->ExpectsCoSessionWorkers())
	{
		KickoffFindClaim(Pool, GapServers);
		return;
	}

	SpawnGapAndConfigure();
}

void FMTFMultiProcessBackend::SpawnGapAndConfigure()
{
	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();
	if (Pool == nullptr)
	{
		Phase = EPhase::Failed;
		InitErrorText = TEXT("MultiProcess init: warm pool vanished before gap spawn");
		UE_LOGF(LogMTFE2EProc, Error, "%ls", *InitErrorText);
		return;
	}

	int32 ClaimedClients = 0;
	for (bool bIndexClaimed : ClaimedClientIndices)
	{
		if (bIndexClaimed)
		{
			++ClaimedClients;
		}
	}

	const int32 GapServers = 1 - ClaimedServers;
	const int32 GapClients = RequestedClientCount - ClaimedClients;

	if (GapServers > 0 || GapClients > 0)
	{
		auto SpawnWorker = [](const FString& Args, FName Role, const FMTFResolvedRoleConfig& Resolved) -> TUniquePtr<FMonitoredProcess>
		{
			const FString Exe = UE::MTF::E2E::GetWorkerExecutable(Role, Resolved);

			UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: spawning %ls %ls %ls", *Role.ToString(), *Exe, *Args);

			// Pipes forward worker stdout/stderr to controller log; needed to see crashes that fire before the bus endpoint comes up.
			TUniquePtr<FMonitoredProcess> Proc = MakeUnique<FMonitoredProcess>(Exe, Args, /*bHidden=*/false, /*bCreatePipes=*/true);
			Proc->OnOutput().BindLambda([Role](FString Line)
			{
				UE_LOGF(LogMTFE2EProc, Log, "[Worker:%ls] %ls", *Role.ToString(), *Line);
			});

			if (!Proc->Launch())
			{
				return nullptr;
			}

			return Proc;
		};

		if (GapServers > 0)
		{
			const FString ServerArgs = UE::MTF::E2E::BuildServerCmdline(DeferredInit.PoolSessionGuid, DeferredInit.ResolvedServer, DeferredInit.ExtraServerArgs);
			ServerProc = SpawnWorker(ServerArgs, UE::MTF::E2E::NAME_Server, DeferredInit.ResolvedServer);
			if (!ServerProc.IsValid())
			{
				Phase = EPhase::Failed;
				InitErrorText = FString::Printf(TEXT("Failed to spawn server worker (exe=%ls)"), *UE::MTF::E2E::GetWorkerExecutable(UE::MTF::E2E::NAME_Server, DeferredInit.ResolvedServer));
				return;
			}
		}

		// Spawn exactly the unclaimed indices into ClientProcs at matching positions; the warm set can be non-contiguous, and RetainBackendWorkers re-uses these under their role tags.
		ClientProcs.SetNum(RequestedClientCount);
		for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
		{
			if (ClaimedClientIndices.IsValidIndex(ClientIndex) && ClaimedClientIndices[ClientIndex])
			{
				continue;
			}

			if (!DeferredInit.ResolvedClients.IsValidIndex(ClientIndex) || !DeferredInit.ResolvedClients[ClientIndex].IsSet())
			{
				Phase = EPhase::Failed;
				InitErrorText = FString::Printf(TEXT("Failed to spawn client%d worker: no resolved role config"), ClientIndex);
				return;
			}

			const FString ClientArgs = UE::MTF::E2E::BuildClientCmdline(ClientIndex, DeferredInit.PoolSessionGuid, DeferredInit.ResolvedClients[ClientIndex].GetValue(), DeferredInit.ExtraClientArgs[ClientIndex]);
			TUniquePtr<FMonitoredProcess> ClientProc = SpawnWorker(ClientArgs, UE::MTF::E2E::ClientRoleName(ClientIndex), DeferredInit.ResolvedClients[ClientIndex].GetValue());
			if (!ClientProc.IsValid())
			{
				Phase = EPhase::Failed;
				InitErrorText = FString::Printf(TEXT("Failed to spawn client%d worker (exe=%ls)"), ClientIndex, *UE::MTF::E2E::GetWorkerExecutable(UE::MTF::E2E::ClientRoleName(ClientIndex), DeferredInit.ResolvedClients[ClientIndex].GetValue()));
				return;
			}

			ClientProcs[ClientIndex] = MoveTemp(ClientProc);
		}
	}

	const FString ServerURL = UE::MTF::E2E::BuildServerURL(DeferredInit.ResolvedServer);

	const bool bSharedEnvBoundariesEnabled = CVarMTFSharedEnvBoundaries.GetValueOnGameThread() != 0;
	Pool->SetNextConfigureMayElide(bSharedEnvBoundariesEnabled && bSuiteAllowsSharedEnvBoundary);

	Pool->Configure(SuiteConfigGuid, ServerURL, DeferredInit.RoleCVarOverrides, DeferredInit.RoleInitOps, DeferredInit.RoleCleanupOps);

	// Per-role ops ride FMTFWorkerConfigure, which only reaches pool slots; gap-spawned workers self-configure from their cmdline and never see them.
	auto WarnIfGapRoleHasOps = [this](FName Role)
	{
		const FMTFOpInvocation* InitOp = DeferredInit.RoleInitOps.Find(Role);
		const FMTFOpInvocation* CleanupOp = DeferredInit.RoleCleanupOps.Find(Role);

		if ((InitOp != nullptr && InitOp->IsSet()) || (CleanupOp != nullptr && CleanupOp->IsSet()))
		{
			UE_LOGF(LogMTFE2EProc, Warning, "MultiProcess init: per-role Init/Cleanup op for gap-spawned role %ls will not run", *Role.ToString());
		}
	};

	if (GapServers > 0)
	{
		WarnIfGapRoleHasOps(UE::MTF::E2E::NAME_Server);
	}

	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		if (ClaimedClientIndices.IsValidIndex(ClientIndex) && ClaimedClientIndices[ClientIndex])
		{
			continue;
		}

		WarnIfGapRoleHasOps(UE::MTF::E2E::ClientRoleName(ClientIndex));
	}

	UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: gap spawned (%dS+%dC)", GapServers, GapClients);
}

void FMTFMultiProcessBackend::RecordClaimedRole(FName RoleTag)
{
	if (RoleTag == UE::MTF::E2E::NAME_Server)
	{
		++ClaimedServers;
		return;
	}

	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		if (RoleTag == UE::MTF::E2E::ClientRoleName(ClientIndex))
		{
			ClaimedClientIndices[ClientIndex] = true;
			return;
		}
	}
}

bool FMTFMultiProcessBackend::AreAllRolesSettled() const
{
	FMTFWireSession* ActiveSession = GetActiveWireSession();
	if (ActiveSession == nullptr)
	{
		return false;
	}

	if (!ActiveSession->IsRoleSettled(UE::MTF::E2E::NAME_Server))
	{
		return false;
	}

	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		if (!ActiveSession->IsRoleSettled(UE::MTF::E2E::ClientRoleName(ClientIndex)))
		{
			return false;
		}
	}

	return true;
}

bool FMTFMultiProcessBackend::IsAnyClaimedBaselineSlotRecycling() const
{
	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();
	if (Pool == nullptr)
	{
		return false;
	}

	if (Pool->IsClaimedSlotRecycling(UE::MTF::E2E::NAME_Server, SuiteConfigGuid))
	{
		return true;
	}

	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		if (Pool->IsClaimedSlotRecycling(UE::MTF::E2E::ClientRoleName(ClientIndex), SuiteConfigGuid))
		{
			return true;
		}
	}

	return false;
}

bool FMTFMultiProcessBackend::EvaluateRoleInitReadiness(FName RoleTag) const
{
	FMTFWireSession* ActiveSession = GetActiveWireSession();
	if (ActiveSession == nullptr)
	{
		return false;
	}

	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();

	UE::MTF::E2E::FMTFRoleInitReadinessInputs Inputs;
	Inputs.bWireReportsConfigured = ActiveSession->IsRoleConfigured(RoleTag);
	Inputs.bClaimedSlotRecycling = Pool != nullptr && Pool->IsClaimedSlotRecycling(RoleTag, SuiteConfigGuid);

	return UE::MTF::E2E::IsRoleReadyForInit(Inputs);
}

void FMTFMultiProcessBackend::AdvanceInit()
{
	if (Phase == EPhase::Failed || Phase == EPhase::Skipped)
	{
		return;
	}

	// The init ceiling owns init; after finalize the per-test deadlines own health, and a ceiling-flip to Failed here would stop the claimed-slot pump below.
	if ((Phase == EPhase::Pending || Phase == EPhase::Ready) && !UE::MTF::AreTimeoutsSuppressed() && SpawnTime > 0.0 && !AreAllRolesSettled())
	{
		const double TimeSinceSpawn = FPlatformTime::Seconds() - SpawnTime;
		const FMTFInitTimeouts InitTimeouts = GetInitTimeouts(GetCostMultiplier());
		if (TimeSinceSpawn > InitTimeouts.Ceiling)
		{
			Phase = EPhase::Failed;
			InitErrorText = FString::Printf(TEXT("Init overall ceiling (%.1fs) exceeded; backend never reached settled state"), InitTimeouts.Ceiling);
			UE_LOGF(LogMTFE2EProc, Error, "MultiProcess init: %ls", *InitErrorText);
			return;
		}
	}

	// A claimed slot can still be mid-reset after the backend finalizes - the suite-level ready-wait drives this loop too, so keep pumping or a pending re-Configure is orphaned until the next init.
	// Only Server + baseline clients are pumped in full; JIP slots belong to the claim path, except mid-transition states, which must keep draining or an abandoned slot parks until the next claim.
	if (bUsingPool)
	{
		if (UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool())
		{
			Pool->ProgressClaimedSlot(UE::MTF::E2E::NAME_Server);
			for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
			{
				Pool->ProgressClaimedSlot(UE::MTF::E2E::ClientRoleName(ClientIndex));
			}

			Pool->ProgressTransientSlots();
		}
	}

	// The retry's window is Ready/Finalized, which the Pending gate below excludes; probing health first converts a worker death into its own prompt verdict instead of connect retries at a dead address.
	if (Phase == EPhase::Ready || Phase == EPhase::Finalized)
	{
		ProbeWorkerHealth();
		if (Phase == EPhase::Failed)
		{
			return;
		}

		MaintainClientConnections();
	}

	if (Phase != EPhase::Pending)
	{
		return;
	}

	// Drive the census/wake poll until find/claim resolves; it spawns the residual gap + Configure on completion, after which the normal pool-progress path below picks up next tick.
	if (bFindClaimActive)
	{
		DriveFindClaim();
		return;
	}

	ProbeWorkerHealth();
	if (Phase != EPhase::Pending)
	{
		return;
	}

	// Every verdict below - content-unavailable, connect error, configured - reads wire state the worker published for the previous suite until its Reset lands. Defer the whole pass rather than skip or fail this suite on the previous one's answers. Death detection stays upstream.
	if (bUsingPool && IsAnyClaimedBaselineSlotRecycling())
	{
		return;
	}

	FMTFWireSession* ActiveSession = GetActiveWireSession();
	if (ActiveSession == nullptr)
	{
		return;
	}

	// Worker advertised the required map absent from its content; skip the suite before any handshake/connect/configured gate reads it as Failed.
	FString MissingContent;
	if (ActiveSession->IsRoleContentUnavailable(UE::MTF::E2E::NAME_Server, MissingContent))
	{
		Phase = EPhase::Skipped;
		InitSkipReason = FString::Printf(TEXT("Server lacks required content: %ls"), *MissingContent);
		UE_LOGF(LogMTFE2EProc, Display, "MultiProcess init: %ls", *InitSkipReason);
		return;
	}

	const FMTFInitTimeouts InitTimeouts = GetInitTimeouts(GetCostMultiplier());

	UE::MTF::E2E::FMTFE2EWarmPool* PoolForAddrResolve = FModularTestFrameworkModule::GetPool();

	// Pool's guid-disambiguated lookup wins over WireSession's RoleTag-keyed map; the wire map is the gap-spawn fallback.
	if (!ServerWorkerAddr.IsValid())
	{
		if (PoolForAddrResolve != nullptr)
		{
			ServerWorkerAddr = PoolForAddrResolve->GetClaimedWorkerAddress(UE::MTF::E2E::NAME_Server, SuiteConfigGuid);
		}

		if (!ServerWorkerAddr.IsValid())
		{
			ActiveSession->ResolveWorker(UE::MTF::E2E::NAME_Server, /*ShortPoll=*/0.0, ServerWorkerAddr);
		}
	}

	bool bAllClientsResolved = true;
	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		if (!ClientWorkerAddrs[ClientIndex].IsValid())
		{
			if (PoolForAddrResolve != nullptr)
			{
				ClientWorkerAddrs[ClientIndex] = PoolForAddrResolve->GetClaimedWorkerAddress(UE::MTF::E2E::ClientRoleName(ClientIndex), SuiteConfigGuid);
			}

			if (!ClientWorkerAddrs[ClientIndex].IsValid())
			{
				ActiveSession->ResolveWorker(UE::MTF::E2E::ClientRoleName(ClientIndex), /*ShortPoll=*/0.0, ClientWorkerAddrs[ClientIndex]);
			}

			if (!ClientWorkerAddrs[ClientIndex].IsValid())
			{
				bAllClientsResolved = false;
			}
		}
	}

	// Surface client travel failures immediately; otherwise the suite blocks on IsConnected forever under -MTF.NoTimeouts.
	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		FString ClientConnectError;
		if (ActiveSession->TryGetWorkerConnectError(UE::MTF::E2E::ClientRoleName(ClientIndex), ClientConnectError))
		{
			Phase = EPhase::Failed;
			InitErrorText = FString::Printf(TEXT("Client%d SetClientTravel failed: %ls"), ClientIndex, *ClientConnectError);
			UE_LOGF(LogMTFE2EProc, Error, "MultiProcess init: %ls", *InitErrorText);
			return;
		}
	}

	if (ServerWorkerAddr.IsValid() && bAllClientsResolved)
	{
		// Pool path: every role must report bConfigured before handshake; gating only on server lets a mid-mount client produce a checksum mismatch.
		if (bUsingPool)
		{
			if (!EvaluateRoleInitReadiness(UE::MTF::E2E::NAME_Server))
			{
				return;
			}
			bool bAllClientsConfigured = true;
			for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
			{
				if (!EvaluateRoleInitReadiness(UE::MTF::E2E::ClientRoleName(ClientIndex)))
				{
					bAllClientsConfigured = false;
					break;
				}
			}
			if (!bAllClientsConfigured)
			{
				return;
			}
		}

		// UdpMessaging multicast routing lags first advertisement; settle before direct Send.
		if (AllResolvedTime == 0.0)
		{
			AllResolvedTime = FPlatformTime::Seconds();
			UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: all workers resolved, settling bus for %.1fs (elapsed=%.1fs)", InitTimeouts.BusSettle, FPlatformTime::Seconds() - SpawnTime);
		}

		// Handshake on bus runs while client is still in GameDefaultMap; sending FMTFConnectToServer before handshake would race UClass lookups against a mid-Browse client.
		if (!bHandshakeAttempted && (FPlatformTime::Seconds() - AllResolvedTime) >= InitTimeouts.BusSettle)
		{
			bHandshakeAttempted = true;
			UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: starting handshake (elapsed=%.1fs)", FPlatformTime::Seconds() - SpawnTime);

			TArray<FMTFHandshakeEntry> Expected;
			BuildExpectedHandshake(Expected);

			// FTimespan::MaxValue is UE's "wait forever" idiom; matches TFuture::Get and TaskGraph defaults.
			const double HandshakeWaitSeconds = UE::MTF::AreTimeoutsSuppressed()
				? FTimespan::MaxValue().GetTotalSeconds()
				: InitTimeouts.Handshake;

			FString Err;
			const bool bServerOk = ActiveSession->ExecuteHandshake(ServerWorkerAddr, UE::MTF::E2E::NAME_Server, Expected, HandshakeWaitSeconds, Err,
				[this]()
				{
					return CheckRoleDied(UE::MTF::E2E::NAME_Server);
				});
			if (!bServerOk)
			{
				Phase = EPhase::Failed;
				InitErrorText = FString::Printf(TEXT("Server handshake failed: %ls"), *Err);
				UE_LOGF(LogMTFE2EProc, Error, "MultiProcess init: %ls", *InitErrorText);
				return;
			}

			for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
			{
				FString ClientErr;
				const bool bClientOk = ActiveSession->ExecuteHandshake(ClientWorkerAddrs[ClientIndex], UE::MTF::E2E::ClientRoleName(ClientIndex), Expected, HandshakeWaitSeconds, ClientErr,
					[this, ClientIndex]()
					{
						return CheckRoleDied(UE::MTF::E2E::ClientRoleName(ClientIndex));
					});
				if (!bClientOk)
				{
					Phase = EPhase::Failed;
					InitErrorText = FString::Printf(TEXT("Client%d handshake failed: %ls"), ClientIndex, *ClientErr);
					UE_LOGF(LogMTFE2EProc, Error, "MultiProcess init: %ls", *InitErrorText);
					return;
				}
			}

			UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: handshake complete after %.1fs", FPlatformTime::Seconds() - SpawnTime);
		}

		// Defer ConnectToServer until handshake settles - client doing TryFindTypeSlow on the bus thread mid-Browse races UClass lookups.
		if (bHandshakeAttempted && !bConnectToServerSent)
		{
			FString ServerListenAddress;
			if (ActiveSession->TryGetWorkerListenAddress(UE::MTF::E2E::NAME_Server, ServerListenAddress))
			{
				FString ClientURL = ServerListenAddress;
				// ?TimeoutScale= was a dead engine option (nothing parsed it) and is gone; a merely scaled run keeps its real net-connection timeout, only true suppression disables it.
				if (UE::MTF::AreTimeoutsSuppressed())
				{
					ClientURL += TEXT("?NoTimeouts");
				}

				const UE2EModularTestSuite* E2ESuite = OwningEnv.IsValid() ? Cast<UE2EModularTestSuite>(OwningEnv->GetOuter()) : nullptr;
				const bool bFrameworkConnects = E2ESuite == nullptr || E2ESuite->ShouldFrameworkConnectClient();

				if (!bFrameworkConnects)
				{
					UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: suite drives client connect (elapsed=%.1fs)", FPlatformTime::Seconds() - SpawnTime);
				}
				else
				{
					int32 DispatchedCount = 0;

					// Worker no-ops a connect to an already-open server, so framework clients get one unconditionally; an external-session client is joined by its session owner, and a framework connect would travel it off that session.
					for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
					{
						if (IsClientSessionExternal(ClientIndex))
						{
							continue;
						}

						ActiveSession->SendConnectToServer(ClientWorkerAddrs[ClientIndex], ClientURL);
						++DispatchedCount;
					}

					bFrameworkDrivesClientConnect = true;
					LastConnectRetryTime = FPlatformTime::Seconds();
					UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: connect dispatched to %d client(s) (url=%ls, elapsed=%.1fs)", DispatchedCount, *ClientURL, FPlatformTime::Seconds() - SpawnTime);
				}

				bConnectToServerSent = true;
				Phase = EPhase::Ready;

				// Deferred to Ready: pre-spawning during BeginInit stacks a fourth editor boot onto the baseline workers' boot window and can starve their liveness threads past the silent limit.
				// Suites declaring role launch state get no prewarm: the pool's additional-client spawn ignores the resolved config, so a prewarmed generic editor would sit under this suite's claim identity with the wrong args.
				if (E2ESuite != nullptr && !HasRoleLaunchOverrides())
				{
					if (UE::MTF::E2E::FMTFE2EWarmPool* PrewarmPool = FModularTestFrameworkModule::GetPool())
					{
						const int32 PrewarmCount = FMath::Min(E2ESuite->GetAdditionalClientPrewarmCount(), UMTFTimeoutSettings::Get()->MaxConcurrentWarmAdditionalClients);
						for (int32 PrewarmIndex = 0; PrewarmIndex < PrewarmCount; ++PrewarmIndex)
						{
							PrewarmPool->PreSpawnAdditionalClient(RequestedClientCount + PrewarmIndex);
						}
					}
				}
			}
		}
	}
}

void FMTFMultiProcessBackend::MaintainClientConnections()
{
	constexpr double ClientConnectRetryIntervalSeconds = 15.0;
	constexpr int32 BaseClientConnectRetries = 20;

	// The retry budget is the one init deadline that skipped scaling, so a slow host could not buy its way past it the way every other MultiProcess timeout can.
	const int32 MaxClientConnectRetries = FMath::Max(BaseClientConnectRetries, FMath::CeilToInt32(BaseClientConnectRetries * UE::MTF::GetEffectiveTimeoutScale() * GetCostMultiplier()));

	if (!bFrameworkDrivesClientConnect || (Phase != EPhase::Ready && Phase != EPhase::Finalized))
	{
		return;
	}

	FMTFWireSession* ActiveSession = GetActiveWireSession();
	if (ActiveSession == nullptr)
	{
		return;
	}

	// One-shot: the only evidence a healthy run leaves that this path is reachable at all, since every later line here fires only on a stalled client.
	if (!bLoggedConnectMaintenanceArmed)
	{
		bLoggedConnectMaintenanceArmed = true;
		UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: client connect maintenance armed for %d client(s)", RequestedClientCount);
	}

	bool bAnyAwaitingFirstConnect = false;
	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		// External-session clients connect on their owner's schedule; counting one here would burn the retry budget into a false init failure.
		if (IsClientSessionExternal(ClientIndex))
		{
			continue;
		}

		if (ClientEverConnected[ClientIndex])
		{
			continue;
		}

		if (ActiveSession->IsWorkerGameNetConnected(UE::MTF::E2E::ClientRoleName(ClientIndex)))
		{
			ClientEverConnected[ClientIndex] = true;
			continue;
		}

		bAnyAwaitingFirstConnect = true;
	}

	if (!bAnyAwaitingFirstConnect)
	{
		return;
	}

	FString ServerListenAddress;
	const bool bHasServerListenAddress = ActiveSession->TryGetWorkerListenAddress(UE::MTF::E2E::NAME_Server, ServerListenAddress);

	UE::MTF::E2E::FMTFClientConnectRetryInputs RetryInputs;
	RetryInputs.bFrameworkDrivesConnect = bFrameworkDrivesClientConnect;
	RetryInputs.bConnectDispatched = bConnectToServerSent;
	RetryInputs.bHasRecordedAttempt = LastConnectRetryTime > 0.0;
	RetryInputs.SecondsSinceLastAttempt = FPlatformTime::Seconds() - LastConnectRetryTime;
	RetryInputs.RetryIntervalSeconds = ClientConnectRetryIntervalSeconds;
	// Re-dispatching mid-restart lands on a dying listen socket; wait for the server to advertise a settled session again.
	RetryInputs.bServerSettled = ActiveSession->IsRoleSettled(UE::MTF::E2E::NAME_Server);
	RetryInputs.bHasServerListenAddress = bHasServerListenAddress;
	RetryInputs.MaxRetries = MaxClientConnectRetries;
	RetryInputs.bTimeoutsSuppressed = UE::MTF::AreTimeoutsSuppressed();

	FString ClientURL = ServerListenAddress;
	// ?TimeoutScale= was a dead engine option (nothing parsed it) and is gone; a merely scaled run keeps its real net-connection timeout, only true suppression disables it.
	if (UE::MTF::AreTimeoutsSuppressed())
	{
		ClientURL += TEXT("?NoTimeouts");
	}

	bool bAnyRedispatched = false;
	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		if (!ClientWorkerAddrs[ClientIndex].IsValid())
		{
			continue;
		}

		if (IsClientSessionExternal(ClientIndex))
		{
			continue;
		}

		RetryInputs.bClientEverConnected = ClientEverConnected[ClientIndex];
		RetryInputs.RetriesUsed = ClientConnectRetryCounts[ClientIndex];

		const UE::MTF::E2E::EMTFClientConnectRetry Action = UE::MTF::E2E::DecideClientConnectRetry(RetryInputs);

		if (Action == UE::MTF::E2E::EMTFClientConnectRetry::Wait)
		{
			continue;
		}

		// Every retry was dispatched against a settled server; exhaustion is a dead client, not a slow one. Fail now instead of stalling to the suite-setup ceiling.
		if (Action == UE::MTF::E2E::EMTFClientConnectRetry::Fail)
		{
			Phase = EPhase::Failed;
			InitErrorText = FString::Printf(TEXT("Client%d never connected after %d ConnectToServer retries against a settled server"), ClientIndex, MaxClientConnectRetries);
			UE_LOGF(LogMTFE2EProc, Error, "MultiProcess init: %ls", *InitErrorText);
			return;
		}

		ClientConnectRetryCounts[ClientIndex]++;
		bAnyRedispatched = true;

		ActiveSession->SendConnectToServer(ClientWorkerAddrs[ClientIndex], ClientURL);
		UE_LOGF(LogMTFE2EProc, Warning, "MultiProcess init: Client%d disconnected before first connect; re-dispatched ConnectToServer (retry %d/%d, url=%ls)", ClientIndex, ClientConnectRetryCounts[ClientIndex], MaxClientConnectRetries, *ClientURL);
	}

	if (bAnyRedispatched)
	{
		LastConnectRetryTime = FPlatformTime::Seconds();
	}
}

// FTSTicker / FAsyncLoading not pumped (reentrancy risk: EndPIE, Slate, async-load callbacks mid-test); for waits depending on those, override UModularTest::IsTestComplete on a UModularTest subclass instead.
bool FMTFMultiProcessBackend::TickUntilLambda(FStringView WaitLabel, TFunctionRef<bool()> Predicate, double TimeoutSeconds)
{
	UE_LOGF(LogMTFE2EProc, Verbose, "TickUntil enter: %.*ls (cap %.2fs)", WaitLabel.Len(), WaitLabel.GetData(), TimeoutSeconds);
	const double CallerDeadline = FPlatformTime::Seconds() + TimeoutSeconds;
	double LastHeartbeat = FPlatformTime::Seconds();

	// Map this site's unbounded-wait sentinel onto the heartbeat's non-positive cap.
	FMTFWaitHeartbeat WaitHeartbeat(WaitLabel, UE::MTF::AreTimeoutsSuppressed() ? 0.0 : TimeoutSeconds, FPlatformTime::Seconds());

	while (UE::MTF::AreTimeoutsSuppressed() || FPlatformTime::Seconds() < CallerDeadline)
	{
		if (GEngine != nullptr)
		{
			GEngine->DelayGarbageCollection();
		}

		AdvanceInit();

		if (Predicate())
		{
			return true;
		}

		const double Now = FPlatformTime::Seconds();
		if (Now - LastHeartbeat >= 1.0)
		{
#if WITH_MODULAR_TEST_RUNNER
			// Ping replies cannot arrive while this wait holds the game thread, so restart the lost-ping clock.
			// Do not tick the controller here: its pings go unanswered until the wait ends, and FAutomationControllerManager::HandlePongMessage can count the late replies against the next test (UE-405290).
			IAutomationControllerModule& AutomationControllerModule = IAutomationControllerModule::Get();
			AutomationControllerModule.GetAutomationController()->ResetDevicePingTimes();
#endif
			LastHeartbeat = Now;

			WaitHeartbeat.Tick(Now);
		}

		// 5ms gives AdvanceInit fresh bus-thread state inside one frame budget.
		FPlatformProcess::SleepNoStats(0.005f);
	}

	return false;
}

double FMTFMultiProcessBackend::GetCostMultiplier() const
{
	// Cross-process IPC + bus settle adds slack relative to in-process; 2.0 keeps per-test deadlines from biting on otherwise-healthy multi-process runs.
	return 2.0;
}

int32 FMTFMultiProcessBackend::GetSharedEnvElisionCount() const
{
	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();
	return Pool != nullptr ? Pool->GetElidedConfigureCount() : 0;
}

bool FMTFMultiProcessBackend::TryFinalize(TObjectPtr<UMTFServerRole>& OutServer, TArray<TObjectPtr<UMTFClientRole>>& OutClients)
{
	AdvanceInit();

	if (Phase == EPhase::Finalized)
	{
		OutServer = StagedServer;
		OutClients.Reset();
		for (const TObjectPtr<UMTFClientRole>& Client : StagedClients)
		{
			OutClients.Add(Client);
		}

		return true;
	}

	if (Phase != EPhase::Ready)
	{
		return false;
	}

	// Bail if the requesting suite was collected mid-init - otherwise remote roles outer to TransientPackage and survive until backend dtor.
	UMTFEnv* const OwningEnvObj = OwningEnv.Get();
	if (OwningEnvObj == nullptr)
	{
		Phase = EPhase::Failed;
		InitErrorText = TEXT("OwningEnv collected before finalize");
		UE_LOGF(LogMTFE2EProc, Error, "MultiProcess init: %ls", *InitErrorText);
		return false;
	}

	FMTFWireSession* const RoleWireSession = GetActiveWireSession();

	UMTFServerRole_Remote* ServerRemote = NewObject<UMTFServerRole_Remote>(OwningEnvObj);
	ServerRemote->SetWireContext(RoleWireSession, ServerWorkerAddr);
	StagedServer = ServerRemote;

	StagedClients.Reset();
	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		UMTFClientRole_Remote* ClientRole = NewObject<UMTFClientRole_Remote>(OwningEnvObj);
		ClientRole->SetWireContext(RoleWireSession, ClientWorkerAddrs[ClientIndex]);
		ClientRole->SetIndex(ClientIndex);
		StagedClients.Add(ClientRole);
	}

	Phase = EPhase::Finalized;
	UE_LOGF(LogMTFE2EProc, Log, "MultiProcess init: finalized (server=1 clients=%d)", RequestedClientCount);

	OutServer = StagedServer;
	OutClients.Reset();
	for (const TObjectPtr<UMTFClientRole>& Client : StagedClients)
	{
		OutClients.Add(Client);
	}

	return true;
}

bool FMTFMultiProcessBackend::IsInitFailed() const
{
	return Phase == EPhase::Failed;
}

FString FMTFMultiProcessBackend::GetInitFailureReason() const
{
	return Phase == EPhase::Failed ? InitErrorText : FString();
}

bool FMTFMultiProcessBackend::IsInitSkipped() const
{
	return Phase == EPhase::Skipped;
}

FString FMTFMultiProcessBackend::GetInitSkipReason() const
{
	return Phase == EPhase::Skipped ? InitSkipReason : FString();
}

TArray<FName> FMTFMultiProcessBackend::GetGatedRoles() const
{
	TArray<FName> GatedRoles;
	GatedRoles.Add(UE::MTF::E2E::NAME_Server);
	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		GatedRoles.Add(UE::MTF::E2E::ClientRoleName(ClientIndex));
	}

	return GatedRoles;
}

FString FMTFMultiProcessBackend::DescribeRolesAwaitingCompanions() const
{
	FMTFWireSession* ActiveSession = GetActiveWireSession();
	if (ActiveSession == nullptr)
	{
		return FString();
	}

	TArray<FString> WaitingRoles;
	for (const FName RoleTag : GetGatedRoles())
	{
		if (ActiveSession->AreRoleCompanionsPending(RoleTag))
		{
			WaitingRoles.Add(RoleTag.ToString());
		}
	}

	return WaitingRoles.IsEmpty() ? FString() : FString::Printf(TEXT("companions-pending=%ls"), *FString::Join(WaitingRoles, TEXT("+")));
}

bool FMTFMultiProcessBackend::AreWorkerCompanionsPending() const
{
	// A suite that will run no tests has nothing left to hold back.
	if (Phase == EPhase::Failed || Phase == EPhase::Skipped)
	{
		return false;
	}

	FMTFWireSession* ActiveSession = GetActiveWireSession();
	if (ActiveSession == nullptr)
	{
		return false;
	}

	for (const FName RoleTag : GetGatedRoles())
	{
		if (!ActiveSession->AreRoleCompanionsPending(RoleTag))
		{
			continue;
		}

		// A role that died cannot mount anything, so waiting on it only delays the dispatch that reports the death.
		if (CheckRoleDied(RoleTag).IsSet())
		{
			continue;
		}

		return true;
	}

	return false;
}

FString FMTFMultiProcessBackend::GetLiveStatusText() const
{
	// Pool-less runs still stall on companion mounting, and roles alone report that as a plain not-ready.
	const FString CompanionText = DescribeRolesAwaitingCompanions();

	// Roles cannot explain a stall that lives in the pool - a claimed slot stuck mid-reset holds server-ready at 0.
	if (!bUsingPool)
	{
		return CompanionText;
	}

	const UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();
	const FString PoolText = Pool != nullptr ? Pool->GetLiveStatusText() : FString();

	if (CompanionText.IsEmpty())
	{
		return PoolText;
	}

	if (PoolText.IsEmpty())
	{
		return CompanionText;
	}

	return FString::Printf(TEXT("%ls, %ls"), *CompanionText, *PoolText);
}

bool FMTFMultiProcessBackend::RequestAdditionalClient(int32 ReservedIdx)
{
	return RequestAdditionalClient(ReservedIdx, FMTFRoleSetupOp{}, FMTFRoleSetupOp{});
}

bool FMTFMultiProcessBackend::RequestAdditionalClient(int32 ReservedIdx, const FMTFRoleSetupOp& InInitOp, const FMTFRoleSetupOp& InCleanupOp)
{
	if (Phase != EPhase::Finalized)
	{
		UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: backend not finalized (phase=%d)", static_cast<int32>(Phase));
		return false;
	}

	if (!bUsingPool)
	{
		UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: MultiProcess Join In Progress requires pool path; fresh-spawn topology is not supported");
		return false;
	}

	// The pool's additional-client spawn runs the default launch path, so a topology declaring role launch state would get a worker with the wrong args.
	if (HasRoleLaunchOverrides())
	{
		UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: topology declares role launch state (external session, online services, rendering, or a standalone binary), which additional-client spawns do not honor");
		return false;
	}

	if (PendingJoinInProgress.IsSet())
	{
		UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: previous Join In Progress request still pending at slot %d", PendingJoinInProgress->SlotIndex);
		return false;
	}

	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();
	if (Pool == nullptr)
	{
		UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: module pool not found");
		return false;
	}

	const FName TargetRoleTag = UE::MTF::E2E::ClientRoleName(ReservedIdx);

	if (Pool->IsSlotResetting(TargetRoleTag) || Pool->IsSlotDisconnecting(TargetRoleTag))
	{
		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double Scale = UE::MTF::GetEffectiveTimeoutScale();
		const double ResetWaitSeconds = Settings->WorkerSilentSeconds * Scale * GetCostMultiplier();

		const bool bResetCleared = TickUntilLambda(TEXT("JIP slot transition"), [Pool, TargetRoleTag]() -> bool
		{
			Pool->ProgressAllSlots();
			return !Pool->IsSlotResetting(TargetRoleTag) && !Pool->IsSlotDisconnecting(TargetRoleTag);
		}, ResetWaitSeconds);

		if (!bResetCleared)
		{
			UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: slot %ls still transitioning after %.2fs", *TargetRoleTag.ToString(), ResetWaitSeconds);
			return false;
		}
	}

	// An abandoned claim's connect can land after its test ends, leaving this warm slot joined to a recycled session.
	// The claim must start from a disconnected client: the server's initial bunches would otherwise precede this claim's InitOp, and Iris stable-name binding is one-shot per connection.
	FMTFWireSession* const StaleCheckSession = GetActiveWireSession();
	if (StaleCheckSession != nullptr && StaleCheckSession->IsWorkerGameNetConnected(TargetRoleTag))
	{
		FMessageAddress StaleWorkerAddr;
		if (StaleCheckSession->ResolveWorker(TargetRoleTag, 0.0, StaleWorkerAddr) && StaleWorkerAddr.IsValid())
		{
			StaleCheckSession->SendDisconnectFromServer(StaleWorkerAddr);
			UE_LOGF(LogMTFE2EProc, Warning, "RequestAdditionalClient: slot %ls still connected to a previous test's session - disconnecting before claim", *TargetRoleTag.ToString());

			const UMTFTimeoutSettings* DrainSettings = UMTFTimeoutSettings::Get();
			const double DrainScale = UE::MTF::GetEffectiveTimeoutScale();
			const double DrainWaitSeconds = DrainSettings->WorkerSilentSeconds * DrainScale * GetCostMultiplier();

			const bool bLeftSession = TickUntilLambda(TEXT("JIP stale-connection drain"), [Pool, StaleCheckSession, TargetRoleTag]() -> bool
			{
				Pool->ProgressAllSlots();

				return !StaleCheckSession->IsWorkerGameNetConnected(TargetRoleTag);
			}, DrainWaitSeconds);

			if (!bLeftSession)
			{
				UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: slot %ls did not leave the previous session after %.2fs", *TargetRoleTag.ToString(), DrainWaitSeconds);
				return false;
			}
		}
	}

	const FMTFOpInvocation WireInitOp = ToWireInvocation(InInitOp);
	const FMTFOpInvocation WireCleanupOp = ToWireInvocation(InCleanupOp);

	FMessageAddress JoinInProgressAddr;
	FName JoinInProgressTag;
	if (!Pool->ClaimAdditionalClient(ReservedIdx, WireInitOp, WireCleanupOp, JoinInProgressAddr, JoinInProgressTag))
	{
		UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: pool could not provide an additional client slot");
		return false;
	}

	// ClaimAdditionalClient may have sent a dirty-slot Reset; drain it now so the Reset+Configure cycle completes before TryFinalize polls the wire-cached IsRoleConfigured (which would return stale-true and skip the wait).
	if (Pool->IsSlotResetting(JoinInProgressTag) || Pool->IsSlotDisconnecting(JoinInProgressTag))
	{
		const UMTFTimeoutSettings* PostClaimSettings = UMTFTimeoutSettings::Get();
		const double PostClaimScale = UE::MTF::GetEffectiveTimeoutScale();
		const double PostClaimResetWaitSeconds = PostClaimSettings->WorkerSilentSeconds * PostClaimScale * GetCostMultiplier();

		const bool bPostClaimResetCleared = TickUntilLambda(TEXT("JIP post-claim dirty-slot drain"), [Pool, JoinInProgressTag]() -> bool
		{
			Pool->ProgressAllSlots();
			return !Pool->IsSlotResetting(JoinInProgressTag) && !Pool->IsSlotDisconnecting(JoinInProgressTag);
		}, PostClaimResetWaitSeconds);

		if (!bPostClaimResetCleared)
		{
			UE_LOGF(LogMTFE2EProc, Error, "RequestAdditionalClient: slot %ls still transitioning after dirty-slot drain (%.2fs)", *JoinInProgressTag.ToString(), PostClaimResetWaitSeconds);
			Pool->AbandonAdditionalClientSlot(JoinInProgressTag);
			return false;
		}
	}

	FPendingJoinInProgress Pending;
	Pending.SlotIndex = ReservedIdx;
	Pending.WorkerAddr = JoinInProgressAddr;
	Pending.ClaimTime = FPlatformTime::Seconds();
	PendingJoinInProgress.Emplace(MoveTemp(Pending));

	UE_LOGF(LogMTFE2EProc, Log, "RequestAdditionalClient: pool claimed Join In Progress slot %d (tag=%ls addr-resolved=%d initOp=%llu cleanupOp=%llu)", ReservedIdx, *JoinInProgressTag.ToString(), JoinInProgressAddr.IsValid() ? 1 : 0, static_cast<uint64>(WireInitOp.OpHash), static_cast<uint64>(WireCleanupOp.OpHash));
	return true;
}

bool FMTFMultiProcessBackend::TryFinalizeAdditionalClient(int32 Index, TObjectPtr<UMTFClientRole>& OutClient)
{
	if (!PendingJoinInProgress.IsSet() || PendingJoinInProgress->SlotIndex != Index)
	{
		return false;
	}

	const FName ClientRoleTag = UE::MTF::E2E::ClientRoleName(PendingJoinInProgress->SlotIndex);

	UMTFEnv* const OwningEnvObj = OwningEnv.Get();
	if (OwningEnvObj == nullptr)
	{
		UE_LOGF(LogMTFE2EProc, Error, "TryFinalizeAdditionalClient: env collected before Join In Progress finalize at slot %d", Index);
		AbandonPendingJoinInProgress();
		return false;
	}

	FMTFWireSession* const ActiveSession = GetActiveWireSession();
	if (ActiveSession == nullptr)
	{
		UE_LOGF(LogMTFE2EProc, Error, "TryFinalizeAdditionalClient: wire session null at slot %d", Index);
		AbandonPendingJoinInProgress();
		return false;
	}

	UE::MTF::E2E::FMTFE2EWarmPool* const Pool = FModularTestFrameworkModule::GetPool();
	if (Pool == nullptr || !Pool->IsClaimedSlotAlive(ClientRoleTag))
	{
		const FString DeathReason = Pool != nullptr ? Pool->GetLastDeathReason(ClientRoleTag) : FString();
		UE_LOGF(LogMTFE2EProc, Error, "TryFinalizeAdditionalClient: Join In Progress slot %d worker died (tag=%ls): %ls", Index, *ClientRoleTag.ToString(), DeathReason.IsEmpty() ? TEXT("no exit code available") : *DeathReason);
		AbandonPendingJoinInProgress();
		return false;
	}

	Pool->ProgressClaimedSlot(ClientRoleTag);

	const FMTFInitTimeouts Timeouts = GetInitTimeouts(GetCostMultiplier());
	const double Elapsed = FPlatformTime::Seconds() - PendingJoinInProgress->ClaimTime;
	if (!UE::MTF::AreTimeoutsSuppressed() && Elapsed > Timeouts.Ceiling)
	{
		UE_LOGF(LogMTFE2EProc, Error, "TryFinalizeAdditionalClient: Join In Progress slot %d timed out after %.1fs (ceiling=%.1fs)", Index, Elapsed, Timeouts.Ceiling);
		AbandonPendingJoinInProgress();
		return false;
	}

	if (!PendingJoinInProgress->WorkerAddr.IsValid())
	{
		ActiveSession->ResolveWorker(ClientRoleTag, /*ShortPoll=*/0.0, PendingJoinInProgress->WorkerAddr);
		if (!PendingJoinInProgress->WorkerAddr.IsValid())
		{
			return false;
		}
	}

	if (!ActiveSession->IsRoleConfigured(ClientRoleTag))
	{
		return false;
	}

	const UE2EModularTestSuite* E2ESuite = OwningEnv.IsValid() ? Cast<UE2EModularTestSuite>(OwningEnv->GetOuter()) : nullptr;
	const bool bFrameworkConnects = E2ESuite == nullptr || E2ESuite->ShouldFrameworkConnectClient();

	if (!PendingJoinInProgress->bConnectToServerSent)
	{
		if (!bFrameworkConnects)
		{
			PendingJoinInProgress->bConnectToServerSent = true;

			UE_LOGF(LogMTFE2EProc, Log, "TryFinalizeAdditionalClient: suite drives client connect for Join In Progress slot %d (tag=%ls)", Index, *ClientRoleTag.ToString());
		}
		else
		{
			FString ServerListenAddress;
			if (!ActiveSession->TryGetWorkerListenAddress(UE::MTF::E2E::NAME_Server, ServerListenAddress))
			{
				return false;
			}

			FString ClientURL = ServerListenAddress;
			// ?TimeoutScale= was a dead engine option (nothing parsed it) and is gone; a merely scaled run keeps its real net-connection timeout, only true suppression disables it.
			if (UE::MTF::AreTimeoutsSuppressed())
			{
				ClientURL += TEXT("?NoTimeouts");
			}

			ActiveSession->SendConnectToServer(PendingJoinInProgress->WorkerAddr, ClientURL);
			PendingJoinInProgress->bConnectToServerSent = true;
			PendingJoinInProgress->LastConnectDispatchTime = FPlatformTime::Seconds();

			UE_LOGF(LogMTFE2EProc, Log, "TryFinalizeAdditionalClient: connect dispatched for Join In Progress slot %d (tag=%ls url=%ls)", Index, *ClientRoleTag.ToString(), *ClientURL);
		}
	}
	else if (bFrameworkConnects && !ActiveSession->IsWorkerGameNetConnected(ClientRoleTag))
	{
		// The worker no-ops a connect that lands mid-travel; a one-shot dispatch would then wait on a join that never started.
		constexpr double JoinInProgressConnectRetrySeconds = 15.0;
		constexpr int32 MaxJoinInProgressConnectRetries = 20;

		const double Now = FPlatformTime::Seconds();
		if (Now - PendingJoinInProgress->LastConnectDispatchTime >= JoinInProgressConnectRetrySeconds)
		{
			// Exhaustion is a dead client, not a slow one; this cap stays live under timeout suppression so a never-joining client cannot re-dispatch forever.
			if (PendingJoinInProgress->ConnectRetryCount >= MaxJoinInProgressConnectRetries)
			{
				UE_LOGF(LogMTFE2EProc, Error, "TryFinalizeAdditionalClient: Join In Progress slot %d (tag=%ls) never connected after %d ConnectToServer retries", Index, *ClientRoleTag.ToString(), MaxJoinInProgressConnectRetries);
				AbandonPendingJoinInProgress();
				return false;
			}

			FString ServerListenAddress;
			if (ActiveSession->TryGetWorkerListenAddress(UE::MTF::E2E::NAME_Server, ServerListenAddress))
			{
				FString ClientURL = ServerListenAddress;
				// ?TimeoutScale= was a dead engine option (nothing parsed it) and is gone; a merely scaled run keeps its real net-connection timeout, only true suppression disables it.
				if (UE::MTF::AreTimeoutsSuppressed())
				{
					ClientURL += TEXT("?NoTimeouts");
				}

				ActiveSession->SendConnectToServer(PendingJoinInProgress->WorkerAddr, ClientURL);
				PendingJoinInProgress->LastConnectDispatchTime = Now;
				PendingJoinInProgress->ConnectRetryCount++;

				UE_LOGF(LogMTFE2EProc, Log, "TryFinalizeAdditionalClient: connect re-dispatched for Join In Progress slot %d (tag=%ls retry %d/%d url=%ls)", Index, *ClientRoleTag.ToString(), PendingJoinInProgress->ConnectRetryCount, MaxJoinInProgressConnectRetries, *ClientURL);
			}
		}
	}

	FString ConnectError;
	if (ActiveSession->TryGetWorkerConnectError(ClientRoleTag, ConnectError))
	{
		UE_LOGF(LogMTFE2EProc, Error, "TryFinalizeAdditionalClient: Join In Progress slot %d SetClientTravel failed: %ls", Index, *ConnectError);
		AbandonPendingJoinInProgress();
		return false;
	}

	if (!ActiveSession->IsWorkerGameNetConnected(ClientRoleTag))
	{
		return false;
	}

	if (!ActiveSession->IsRoleSettled(ClientRoleTag))
	{
		return false;
	}

	UMTFClientRole_Remote* JoinInProgressClient = NewObject<UMTFClientRole_Remote>(OwningEnvObj);
	JoinInProgressClient->SetWireContext(ActiveSession, PendingJoinInProgress->WorkerAddr);
	JoinInProgressClient->SetIndex(Index);
	StagedClients.Add(JoinInProgressClient);

	UE_LOGF(LogMTFE2EProc, Log, "TryFinalizeAdditionalClient: Join In Progress slot %d connected after %.2fs (tag=%ls)", Index, Elapsed, *ClientRoleTag.ToString());

	OutClient = JoinInProgressClient;
	PendingJoinInProgress.Reset();
	return true;
}

void FMTFMultiProcessBackend::AbandonPendingJoinInProgress()
{
	if (!PendingJoinInProgress.IsSet())
	{
		return;
	}

	const int32 SlotIndex = PendingJoinInProgress->SlotIndex;
	const FName ClientRoleTag = UE::MTF::E2E::ClientRoleName(SlotIndex);

	// The Env route releases the pool only while its backend is bound; the direct release is idempotent and covers every other shape.
	if (UMTFEnv* Env = OwningEnv.Get())
	{
		Env->AbandonAdditionalClientSlot(SlotIndex);
	}

	if (UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool())
	{
		Pool->AbandonAdditionalClientSlot(ClientRoleTag);
	}

	PendingJoinInProgress.Reset();
}

void FMTFMultiProcessBackend::AbandonAdditionalClient(int32 ReservedIdx)
{
	if (PendingJoinInProgress.IsSet() && PendingJoinInProgress->SlotIndex == ReservedIdx)
	{
		PendingJoinInProgress.Reset();
	}

	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();
	if (Pool == nullptr)
	{
		return;
	}

	Pool->AbandonAdditionalClientSlot(UE::MTF::E2E::ClientRoleName(ReservedIdx));
}

void FMTFMultiProcessBackend::ResetPerTestState()
{
	if (PendingJoinInProgress.IsSet())
	{
		UE_LOGF(LogMTFE2EProc, Warning, "ResetPerTestState: abandoning unfinalized Join In Progress slot %d", PendingJoinInProgress->SlotIndex);
		AbandonPendingJoinInProgress();
	}

	// Release any finalized additional-client slots back to warm-retained (bInUse=false). Without this the next test's ClaimAdditionalClient refuses on bInUse=true even though the slot is idle and re-usable.
	if (UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool())
	{
		Pool->ReleaseAdditionalClientSlots();
	}

	// Staged late-join roles die with their released slots; the Finalized fast-path in TryFinalize would otherwise copy them into the next test's roster.
	if (StagedClients.Num() > RequestedClientCount)
	{
		StagedClients.SetNum(RequestedClientCount);
	}
}

FMonitoredProcess* FMTFMultiProcessBackend::ResolveBackendOwnedProc(FName RoleTag) const
{
	if (RoleTag == UE::MTF::E2E::NAME_Server)
	{
		return ServerProc.Get();
	}

	for (int32 ClientIndex = 0; ClientIndex < ClientProcs.Num(); ++ClientIndex)
	{
		if (RoleTag == UE::MTF::E2E::ClientRoleName(ClientIndex))
		{
			return ClientProcs[ClientIndex].Get();
		}
	}

	return nullptr;
}

TOptional<FString> FMTFMultiProcessBackend::CheckRoleDied(FName RoleTag) const
{
	// Backend-owned procs report their own death; pool-claimed roles read the pool's cached reason.
	if (FMonitoredProcess* const BackendOwnedProc = ResolveBackendOwnedProc(RoleTag))
	{
		if (!BackendOwnedProc->Update())
		{
			return UE::MTF::E2E::ClassifyWorkerExitCode(BackendOwnedProc->GetReturnCode());
		}
		return TOptional<FString>();
	}

	if (bUsingPool)
	{
		UE::MTF::E2E::FMTFE2EWarmPool* const Pool = FModularTestFrameworkModule::GetPool();

		// Nothing else progresses the pool's slots while this call is inside ExecuteHandshake's blocking wait, so this call must pump the slot itself to catch a mid-wait death.
		if (Pool != nullptr)
		{
			Pool->ProgressClaimedSlot(RoleTag);
		}

		if (Pool == nullptr || !Pool->IsClaimedSlotAlive(RoleTag))
		{
			const FString CachedReason = Pool != nullptr ? Pool->GetLastDeathReason(RoleTag) : FString();
			return CachedReason.IsEmpty() ? FString(TEXT("worker died, no exit code available")) : CachedReason;
		}
	}

	return TOptional<FString>();
}

void FMTFMultiProcessBackend::ProbeWorkerHealth()
{
	if (const TOptional<FString> ServerDeathReason = CheckRoleDied(UE::MTF::E2E::NAME_Server))
	{
		Phase = EPhase::Failed;
		InitErrorText = FString::Printf(TEXT("Server worker died during init: %ls"), **ServerDeathReason);
		return;
	}

	for (int32 ClientIndex = 0; ClientIndex < RequestedClientCount; ++ClientIndex)
	{
		if (const TOptional<FString> ClientDeathReason = CheckRoleDied(UE::MTF::E2E::ClientRoleName(ClientIndex)))
		{
			Phase = EPhase::Failed;
			InitErrorText = FString::Printf(TEXT("Client%d worker died during init: %ls"), ClientIndex, **ClientDeathReason);
			return;
		}
	}
}

bool FMTFMultiProcessBackend::IsServerSessionExternal() const
{
	return DeferredInit.ResolvedServer.SessionAuthority == EMTFSessionAuthority::External;
}

bool FMTFMultiProcessBackend::IsClientSessionExternal(int32 ClientIndex) const
{
	return DeferredInit.ResolvedClients.IsValidIndex(ClientIndex) && DeferredInit.ResolvedClients[ClientIndex].IsSet() && DeferredInit.ResolvedClients[ClientIndex]->SessionAuthority == EMTFSessionAuthority::External;
}

bool FMTFMultiProcessBackend::IsClientRendering(int32 ClientIndex) const
{
	return DeferredInit.ResolvedClients.IsValidIndex(ClientIndex) && DeferredInit.ResolvedClients[ClientIndex].IsSet() && DeferredInit.ResolvedClients[ClientIndex]->bRendering;
}

static bool DeclaresLaunchState(const FMTFResolvedRoleConfig& Resolved)
{
	return Resolved.SessionAuthority == EMTFSessionAuthority::External || Resolved.bOnlineServices || Resolved.bRendering || !Resolved.WorkerExecutable.IsEmpty() || !Resolved.WorkerBaseDir.IsEmpty();
}

bool FMTFMultiProcessBackend::HasRoleLaunchOverrides() const
{
	if (DeclaresLaunchState(DeferredInit.ResolvedServer))
	{
		return true;
	}

	for (const TOptional<FMTFResolvedRoleConfig>& ResolvedClient : DeferredInit.ResolvedClients)
	{
		if (ResolvedClient.IsSet() && DeclaresLaunchState(ResolvedClient.GetValue()))
		{
			return true;
		}
	}

	return false;
}

void FMTFMultiProcessBackend::KillNonRetainableGapWorkers(bool bRetainableRun, TArray<FKilledWorker>& OutKilledWorkers)
{
	// Kill decisions are per role: an external-session worker is consumed by the session it joined (its session identity outlives the match in-process), while a framework-session sibling in the same topology stays retainable.
	const bool bKillServer = ServerProc.IsValid() && (!bRetainableRun || IsServerSessionExternal());

	TArray<bool> KillClients;
	KillClients.SetNum(ClientProcs.Num());

	for (int32 ClientIndex = 0; ClientIndex < ClientProcs.Num(); ++ClientIndex)
	{
		KillClients[ClientIndex] = ClientProcs[ClientIndex].IsValid() && (!bRetainableRun || IsClientSessionExternal(ClientIndex));
	}

	if (bKillServer)
	{
		ServerProc->Cancel(/*KillTree=*/true);
		OutKilledWorkers.Add(FKilledWorker{UE::MTF::E2E::NAME_Server, ServerWorkerAddr});
	}

	for (int32 ClientIndex = 0; ClientIndex < ClientProcs.Num(); ++ClientIndex)
	{
		if (KillClients[ClientIndex])
		{
			ClientProcs[ClientIndex]->Cancel(/*KillTree=*/true);
			OutKilledWorkers.Add(FKilledWorker{UE::MTF::E2E::ClientRoleName(ClientIndex), ClientWorkerAddrs.IsValidIndex(ClientIndex) ? ClientWorkerAddrs[ClientIndex] : FMessageAddress()});
		}
	}

	// Cancel only flips an atomic; the resets below wait for the monitor thread to issue TerminateProc. The advertisement park, not process exit, is what stops a corpse address from re-registering.
	if (bKillServer)
	{
		ServerProc.Reset();
	}

	for (int32 ClientIndex = 0; ClientIndex < ClientProcs.Num(); ++ClientIndex)
	{
		if (KillClients[ClientIndex])
		{
			ClientProcs[ClientIndex].Reset();
		}
	}
}

void FMTFMultiProcessBackend::ClearAdvertisementsForKilledWorkers(const TArray<FKilledWorker>& KilledWorkers)
{
	if (KilledWorkers.IsEmpty())
	{
		return;
	}

	// Killing a worker is not enough: the wire session still maps its RoleTag to the dead address, and the next run resolves that corpse and handshakes into the void until the init ceiling fires.
	FMTFWireSession* SessionForClear = GetActiveWireSession();
	if (SessionForClear == nullptr)
	{
		return;
	}

	for (const FKilledWorker& KilledWorker : KilledWorkers)
	{
		// The park only arms with a valid address; when the session cannot resolve one, the address latched at handshake still rejects an in-flight advertisement from the corpse.
		FMessageAddress KilledAddr;
		if (!SessionForClear->ResolveWorker(KilledWorker.RoleTag, /*TimeoutSeconds=*/0.0, KilledAddr))
		{
			KilledAddr = KilledWorker.LatchedAddr;
		}

		SessionForClear->ClearAdvertisedWorker(KilledWorker.RoleTag, KilledAddr);
	}
}

void FMTFMultiProcessBackend::ShutdownWorkers()
{
	UE::MTF::E2E::FMTFE2EWarmPool* Pool = FModularTestFrameworkModule::GetPool();

	if (bUsingPool && Pool != nullptr)
	{
		// Detach pool-claimed slots: clears bInUse + per-test wire state, slots stay claimed for next backend's TryClaim re-attach. Full Release happens on module shutdown / topology change.
		// External workers never enter the pool (find/claim skips external roles; teardown kills instead of retaining), and a kill here would take other suites' warm claimed slots with it.
		Pool->DetachBackend(bSuiteAllowsSharedEnvBoundary);
	}

	bUsingPool = false;

	bool bHasGapWorkers = ServerProc.IsValid();
	if (!bHasGapWorkers)
	{
		for (const TUniquePtr<FMonitoredProcess>& ClientProc : ClientProcs)
		{
			if (ClientProc.IsValid())
			{
				bHasGapWorkers = true;
				break;
			}
		}
	}

	if (bHasGapWorkers)
	{
		// Retain only when init reached a healthy phase. A failed init may have left workers mid-Configure or partially handshaked; handing them to the pool would cascade the failure into the next test's TryClaim.
		const bool bRetainableRun = Phase != EPhase::Failed && Pool != nullptr;

		TArray<FKilledWorker> KilledWorkers;
		KillNonRetainableGapWorkers(bRetainableRun, KilledWorkers);
		ClearAdvertisementsForKilledWorkers(KilledWorkers);

		bool bAnySurvivor = ServerProc.IsValid();
		for (const TUniquePtr<FMonitoredProcess>& ClientProc : ClientProcs)
		{
			bAnySurvivor |= ClientProc.IsValid();
		}

		if (bRetainableRun && bAnySurvivor)
		{
			Pool->RetainBackendWorkers(SuiteConfigGuid, MoveTemp(ServerProc), ServerWorkerAddr, MoveTemp(ClientProcs), ClientWorkerAddrs);
		}
	}

	ServerProc.Reset();
	ClientProcs.Reset();
	ServerWorkerAddr = FMessageAddress();
	ClientWorkerAddrs.Reset();
}

void FMTFMultiProcessBackend::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(StagedServer);
	Collector.AddReferencedObjects(StagedClients);
}

FString FMTFMultiProcessBackend::GetReferencerName() const
{
	return TEXT("FMTFMultiProcessBackend");
}

void FMTFMultiProcessBackend::BuildExpectedHandshake(TArray<FMTFHandshakeEntry>& OutExpected) const
{
	FClassNetCacheMgr CacheMgr;

	TArray<UClass*> ServerOpClasses;
	GetDerivedClasses(UMTFServerOpHandler::StaticClass(), ServerOpClasses, /*bRecursive=*/true);
	TArray<UClass*> ClientOpClasses;
	GetDerivedClasses(UMTFClientOpHandler::StaticClass(), ClientOpClasses, /*bRecursive=*/true);

	TArray<UClass*> AllOpClasses;
	AllOpClasses.Append(ServerOpClasses);
	AllOpClasses.Append(ClientOpClasses);

	const UClass* const ServerBase = UMTFServerOpHandler::StaticClass();
	const UClass* const ClientBase = UMTFClientOpHandler::StaticClass();

	for (UClass* OpClass : AllOpClasses)
	{
		if (!OpClass || OpClass->HasAnyClassFlags(CLASS_Abstract))
		{
			continue;
		}

		// IncludeSuper so UFUNCTIONs declared on abstract op-handler bases get checksum/wire-safety pre-flighted against the concrete leaf class that the dispatcher actually sends over the wire.
		for (TFieldIterator<UFunction> FnIt(OpClass, EFieldIterationFlags::IncludeSuper); FnIt; ++FnIt)
		{
			UFunction* Fn = *FnIt;
			if (!Fn || !Fn->HasAllFunctionFlags(FUNC_Native))
			{
				continue;
			}

			const UClass* const OwnerClass = Fn->GetOwnerClass();
			if (OwnerClass == nullptr)
			{
				continue;
			}

			const bool bIsUserServerOp = OwnerClass->IsChildOf(ServerBase) && OwnerClass != ServerBase;
			const bool bIsUserClientOp = OwnerClass->IsChildOf(ClientBase) && OwnerClass != ClientBase;
			if (!bIsUserServerOp && !bIsUserClientOp)
			{
				continue;
			}

			const FString FnName = Fn->GetName();
			if (FnName.StartsWith(TEXT("ExecuteUbergraph")) || FnName.StartsWith(TEXT("__")))
			{
				continue;
			}

			FMTFHandshakeEntry Entry;
			Entry.HandlerClass = FName(*OpClass->GetPathName());
			Entry.FunctionName = Fn->GetFName();
			Entry.Checksum = CacheMgr.GetFunctionChecksum(Fn, /*InitialChecksum=*/0);
			OutExpected.Add(Entry);
		}
	}

	// GetDerivedClasses + TFieldIterator have no order guarantee; sort so CI logs reproduce the same drift index.
	OutExpected.StableSort([](const FMTFHandshakeEntry& Left, const FMTFHandshakeEntry& Right)
	{
		const int32 ClassCompare = Left.HandlerClass.Compare(Right.HandlerClass);
		if (ClassCompare != 0)
		{
			return ClassCompare < 0;
		}
		return Left.FunctionName.Compare(Right.FunctionName) < 0;
	});
}

namespace UE::MTF::MultiProcess
{
	TUniquePtr<IMTFBackendState> CreateBackendState(UMTFEnv& Env, FMTFEnvBuilder& Builder, TObjectPtr<UMTFServerRole>& OutServer, TArray<TObjectPtr<UMTFClientRole>>& OutClients)
	{
		return MakeUnique<FMTFMultiProcessBackend>(&Env, Builder);
	}
}
