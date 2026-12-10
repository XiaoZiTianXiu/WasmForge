// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFWireMessages.h"
#include "IMessageContext.h"
#include "Misc/Optional.h"
#include "UObject/ObjectPtr.h"

class FMonitoredProcess;
class FMTFWireSession;
class FMTFEnvBuilder;
class FMTFRoleSpec;
struct FMTFHandshakeEntry;

namespace UE::MTF::E2E { class FMTFE2EWarmPool; }

class FMTFMultiProcessBackend : public IMTFBackendState
{
public:
	FMTFMultiProcessBackend(UMTFEnv* InOwningEnv, const FMTFEnvBuilder& Builder);
	virtual ~FMTFMultiProcessBackend();

	virtual bool TickUntilLambda(FStringView WaitLabel, TFunctionRef<bool()> Predicate, double TimeoutSeconds) override;
	virtual double GetCostMultiplier() const override;
	virtual bool TryFinalize(TObjectPtr<UMTFServerRole>& OutServer, TArray<TObjectPtr<UMTFClientRole>>& OutClients) override;
	virtual bool IsInitFailed() const override;
	virtual FString GetInitFailureReason() const override;
	virtual bool IsInitSkipped() const override;
	virtual FString GetInitSkipReason() const override;
	virtual FString GetLiveStatusText() const override;
	virtual bool AreWorkerCompanionsPending() const override;

	using IMTFBackendState::RequestAdditionalClient;
	virtual bool RequestAdditionalClient(int32 ReservedIdx) override;
	virtual bool RequestAdditionalClient(int32 ReservedIdx, const FMTFRoleSetupOp& InInitOp, const FMTFRoleSetupOp& InCleanupOp) override;
	virtual bool TryFinalizeAdditionalClient(int32 Index, TObjectPtr<UMTFClientRole>& OutClient) override;
	virtual void AbandonAdditionalClient(int32 ReservedIdx) override;
	virtual void ResetPerTestState() override;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;

	virtual int32 GetSharedEnvElisionCount() const override;

private:
	enum class EPhase : uint8
	{
		Pending,
		Ready,
		Failed,
		Skipped,
		Finalized
	};

	void BeginInit(
		const FMTFResolvedRoleConfig* InResolvedServer,
		const TArray<const FMTFResolvedRoleConfig*>& InResolvedClients,
		const TMap<FName, TMap<FString, FString>>& InRoleCVarOverrides,
		const TMap<FName, FMTFOpInvocation>& InRoleInitOps,
		const TMap<FName, FMTFOpInvocation>& InRoleCleanupOps);

	// Clears stale gap-role advertisements before census so find/claim adopts a freshly-woken worker, not a dead address.
	void KickoffFindClaim(UE::MTF::E2E::FMTFE2EWarmPool* Pool, int32 GapServers);

	void DriveFindClaim();

	// Pins already-woken responders to their role, then fills the rest by capability: Server needs a dedicated-server process, clients need a non-server. Unmatched roles fall through to the spawn block.
	void BuildFindClaimAssignment(const TArray<FMTFDiscoveredWorker>& Discovered, TMap<FGuid, FName>& OutInstanceRoles) const;

	void SpawnGapAndConfigure();

	void RecordClaimedRole(FName RoleTag);

	void ProbeWorkerHealth();
	void ShutdownWorkers();
	void BuildExpectedHandshake(TArray<FMTFHandshakeEntry>& OutExpected) const;
	void AbandonPendingJoinInProgress();

	// This backend's own gap-spawned process for RoleTag, or null if the role is pool-claimed instead.
	FMonitoredProcess* ResolveBackendOwnedProc(FName RoleTag) const;

	// Classified death reason for RoleTag if its worker has already died; unset while still alive.
	TOptional<FString> CheckRoleDied(FName RoleTag) const;

	// Re-entrant: called from both TryFinalize and TickUntilLambda.
	void AdvanceInit();

	// Re-dispatches ConnectToServer for a client kicked by server instability before its first successful connect; once a client has ever advertised connected its connection belongs to the tests.
	void MaintainClientConnections();

	bool AreAllRolesSettled() const;

	// True while any claimed baseline slot is mid-recycle, i.e. every wire-published verdict for it still belongs to the previous suite.
	bool IsAnyClaimedBaselineSlotRecycling() const;

	bool EvaluateRoleInitReadiness(FName RoleTag) const;

	TArray<FName> GetGatedRoles() const;

	// Names the roles whose test companions have not finished mounting, so a wait that only they can explain says so in the heartbeat.
	FString DescribeRolesAwaitingCompanions() const;

	bool IsServerSessionExternal() const;
	bool IsClientSessionExternal(int32 ClientIndex) const;
	bool IsClientRendering(int32 ClientIndex) const;

	// Any role declaring launch state (session authority, online services, standalone binary); the pool's additional-client spawn path honors none of it.
	bool HasRoleLaunchOverrides() const;

	// The wire address latched at handshake rides along because the clear site needs it when the session can no longer resolve the killed role.
	struct FKilledWorker
	{
		FName RoleTag;
		FMessageAddress LatchedAddr;
	};

	void KillNonRetainableGapWorkers(bool bRetainableRun, TArray<FKilledWorker>& OutKilledWorkers);
	void ClearAdvertisementsForKilledWorkers(const TArray<FKilledWorker>& KilledWorkers);

	TWeakObjectPtr<UMTFEnv> OwningEnv;
	EPhase Phase = EPhase::Pending;
	FString InitErrorText;
	FString InitSkipReason;

	// Settings->OverallCeilingSeconds is the backstop for "process alive, bus never came up"; -MTF.NoTimeouts (AreTimeoutsSuppressed) disables it.
	double SpawnTime = 0.0;
	double AllResolvedTime = 0.0;
	bool bHandshakeAttempted = false;
	bool bConnectToServerSent = false;
	int32 RequestedClientCount = 0;

	// Initial-connect maintenance state; only meaningful when the framework (not the suite) dispatched ConnectToServer.
	bool bFrameworkDrivesClientConnect = false;
	TArray<bool> ClientEverConnected;
	TArray<int32> ClientConnectRetryCounts;
	double LastConnectRetryTime = 0.0;
	bool bLoggedConnectMaintenanceArmed = false;

	// True when TryClaim re-attached existing pool slots; false when this backend fresh-spawned its own. Drives the ShutdownWorkers branch: re-attach detaches, fresh-spawn hands processes to the pool via RetainBackendWorkers.
	bool bUsingPool = false;

	// Computed once at BeginInit from the flag + owning suite's consent; arms the pool's Configure elision and is recorded at DetachBackend as the departing suite's consent.
	bool bSuiteAllowsSharedEnvBoundary = false;

	// Stored at BeginInit so AdvanceInit can ask Pool->GetClaimedWorkerAddress for the correct slot's addr (RoleTag-keyed WireSession map collides when multiple guid families share the same RoleTag).
	FGuid SuiteConfigGuid;

	// Claim bookkeeping carried across the deferred find/claim poll; SpawnGapAndConfigure reads these to compute the residual gap.
	int32 ClaimedServers = 0;
	TArray<bool> ClaimedClientIndices;

	// Spawn inputs copied at BeginInit: the CVar/op maps are constructor-owned (would dangle once the ctor returns) and the resolved configs must not be held as pointers into the Env across deferred ticks.
	struct FDeferredInit
	{
		FMTFResolvedRoleConfig ResolvedServer;
		TArray<TOptional<FMTFResolvedRoleConfig>> ResolvedClients;
		TMap<FName, TMap<FString, FString>> RoleCVarOverrides;
		TMap<FName, FMTFOpInvocation> RoleInitOps;
		TMap<FName, FMTFOpInvocation> RoleCleanupOps;
		FString ExtraServerArgs;
		TArray<FString> ExtraClientArgs;
		FGuid PoolSessionGuid;
	};
	FDeferredInit DeferredInit;

	// Find/claim runs as an AdvanceInit poll instead of a BeginInit blocking wait; these track its census -> wake -> adopt progress.
	bool bFindClaimActive = false;
	bool bFindClaimBootstrapSent = false;
	double FindClaimStartTime = 0.0;
	double FindClaimBroadcastTime = 0.0;
	double FindClaimLastCensusTime = 0.0;
	TArray<FName> FindClaimGapRoles;
	TArray<FName> FindClaimAssignedRoles;
	TSet<FName> FindClaimAdoptedRoles;

	FMTFWireSession* GetActiveWireSession() const;

	TUniquePtr<FMonitoredProcess> ServerProc;
	TArray<TUniquePtr<FMonitoredProcess>> ClientProcs;

	FMessageAddress ServerWorkerAddr;
	TArray<FMessageAddress> ClientWorkerAddrs;

	TObjectPtr<UMTFServerRole> StagedServer;
	TArray<TObjectPtr<UMTFClientRole>> StagedClients;

	struct FPendingJoinInProgress
	{
		int32 SlotIndex = INDEX_NONE;
		FMessageAddress WorkerAddr;
		double ClaimTime = 0.0;
		bool bConnectToServerSent = false;
		double LastConnectDispatchTime = 0.0;
		int32 ConnectRetryCount = 0;
	};

	TOptional<FPendingJoinInProgress> PendingJoinInProgress;
};
