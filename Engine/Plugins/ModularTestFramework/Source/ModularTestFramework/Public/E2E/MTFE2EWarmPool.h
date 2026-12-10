// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "E2E/MTFWireMessages.h"
#include "IMessageContext.h"
#include "Templates/UniquePtr.h"

class FMonitoredProcess;
class FMTFWireSession;

namespace UE::MTF::E2E
{
	enum class EWarmPoolSlotState : uint8
	{
		Spawning,
		Idle,
		// Connected client leaving its game session before the server's Configure-driven travel tears it down under the client.
		Disconnecting,
		Resetting,
		Failed
	};

	// Lifetime ownership of a worker. Borrowed: MTF did not spawn it but may ask it to exit; Foreign: an external owner reaps it, MTF only drops tracking.
	enum class EWorkerLifetime : uint8
	{
		Owned,
		Borrowed,
		Foreign
	};

	struct FWarmPoolSlot
	{
		FName RoleTag;
		TUniquePtr<FMonitoredProcess> Process;
		// Owned slots carry a controller-spawned Process to reap; Borrowed/Foreign leave Process null and are reached only by WorkerAddr.
		EWorkerLifetime Lifetime = EWorkerLifetime::Owned;
		FMessageAddress WorkerAddr;
		EWarmPoolSlotState State = EWarmPoolSlotState::Spawning;
		// bClaimed is independent of State so backend can claim mid-Spawning. Stays true across backend detach so the next backend re-attaches without Release/Claim ceremony.
		bool bClaimed = false;
		// bInUse: an active backend is currently bound to this slot. Cleared on DetachBackend, set on TryClaim / re-attach.
		bool bInUse = false;
		// Set when claimed via ClaimAdditionalClient (JIP). DetachBackend disconnects + drops these slots; a normal claim stays warm for re-attach.
		bool bClaimedAsAdditional = false;
		bool bConfigureSent = false;
		// Next Configure travels to the slot's current map instead of the staging map; back-to-back travels can wedge a heavy GameFeature batch load on travel.
		bool bRecycleSessionOnConfigure = false;
		// False only for a never-used fresh boot, whose travel-Configure holds until settled. Retained workers count as configured.
		bool bHasEverConfigured = false;
		bool bLoggedConfigureHold = false;
		// Once-per-stuck-episode warn latch; per-slot so a healthy same-tag spare cannot re-arm a stuck sibling. Mutable: written from the const live-status path.
		mutable bool bStuckWarnLogged = false;
		double SpawnTime = 0.0;
		double ResetSentTime = 0.0;
		double DisconnectSentTime = 0.0;

		// Per-slot setup ops shipped via Configure; populated by ClaimAdditionalClient or by Configure-time per-role lookup. Empty FMTFOpInvocation means no setup.
		FMTFOpInvocation PendingInitOp;
		FMTFOpInvocation PendingCleanupOp;

		FGuid LoadedConfigurationGuid;

		// Signature of the last Configure actually sent to this worker; a shared-env boundary elides only when the incoming Configure resolves to the same signature.
		FString LastAppliedConfigSignature;
	};

	// Copyable read-only view of one slot for UI consumption; never holds the slot's Process.
	struct FWarmPoolSlotSnapshot
	{
		FName RoleTag;
		// Same disambiguator TryClaim/ClaimAdoptedSlot use - RoleTag alone can collide across guid families, so this is the row's real identity.
		FGuid LoadedConfigurationGuid;
		EWarmPoolSlotState State = EWarmPoolSlotState::Spawning;
		EWorkerLifetime Lifetime = EWorkerLifetime::Owned;
		int32 ProcessId = 0;
		bool bClaimed = false;
		bool bInUse = false;
		double SpawnTime = 0.0;
		// RoleTag-scoped, not guid-scoped.
		double LastActivityTime = 0.0;
	};

	// Parses -MTF.E2E.SessionGuid=<guid>; unset when absent or invalid. Single source of truth for the explicit seed, shared by ResolvePoolSessionGuid (seed-wins branch) and the pool's co-session-workers gate so the two cannot drift.
	MODULARTESTFRAMEWORK_API TOptional<FGuid> ParseExplicitSessionSeed(const TCHAR* CommandLine);

	// Explicit -MTF.E2E.SessionGuid=<guid> wins; otherwise keys off the FApp session id when in a controller session so the bootstrap broadcast matches, or mints fresh when standalone.
	MODULARTESTFRAMEWORK_API FGuid ResolvePoolSessionGuid(const TCHAR* CommandLine, bool bInSession, const FGuid& AppSessionId);

	// Owned/Borrowed recycle via Reset on Release; Foreign is dropped, never reset (we did not spawn it).
	MODULARTESTFRAMEWORK_API bool ShouldResetOnRecycle(EWorkerLifetime Lifetime);

	// Borrowed exits via Shutdown on ReleaseAndKill; Owned is reaped by its process, Foreign is only dropped.
	MODULARTESTFRAMEWORK_API bool ShouldShutdownOnKill(EWorkerLifetime Lifetime);

	// Classifies a worker's exit code for failure reporting; -1 covers both an explicit cancel and a Unix signal-kill (crash), since neither has a readable exit code.
	MODULARTESTFRAMEWORK_API FString ClassifyWorkerExitCode(int32 ExitCode);

#if !UE_BUILD_SHIPPING
	// Test-visible record of a teardown wire-send so a pure-pool test can assert ownership-correct dispatch without spawning a worker.
	struct FMTFWireSendRecord
	{
		FName Kind;
		FMessageAddress Target;
	};
#endif

	class FMTFE2EWarmPool
	{
	public:
		MODULARTESTFRAMEWORK_API FMTFE2EWarmPool();
		MODULARTESTFRAMEWORK_API ~FMTFE2EWarmPool();

#if !UE_BUILD_SHIPPING
		// Test seam: starts the wire session under InSessionGuid instead of the process-wide one, so a pure-pool test neither hears nor is corrupted by advertisements from real workers sharing the bus. Expects no co-session workers.
		MODULARTESTFRAMEWORK_API explicit FMTFE2EWarmPool(const FGuid& InSessionGuid);
#endif

		// Eager-spawn the default Server + Client0 pair so they reach Idle in parallel with editor boot; suites with a null SuiteConfigGuid claim them directly.
		void KickPreSpawn();

		bool HasSlots() const;
		MODULARTESTFRAMEWORK_API int32 GetSlotCount() const;
		int32 GetIdleClientCount() const;
		bool HasIdleServer() const;

		// Backend uses this to fail fast when a slot it claimed died (ProgressAllSlots removes dead slots from the array).
		bool IsClaimedSlotAlive(FName RoleTag) const;

		// Classified reason for a role's most recent slot death; consumed on read so a later unrelated "not alive" observation cannot see a stale reason.
		FString GetLastDeathReason(FName RoleTag);

		// Guid-disambiguated lookup (WireSession's RoleTag-only map collides across guid families); invalid until the matching slot advertises.
		FMessageAddress GetClaimedWorkerAddress(FName RoleTag, const FGuid& ConfigurationGuid) const;

		MODULARTESTFRAMEWORK_API bool IsSlotResetting(FName RoleTag) const;

		MODULARTESTFRAMEWORK_API bool IsSlotDisconnecting(FName RoleTag) const;

		// Scoped to the one claimed slot in ConfigurationGuid's family. IsSlotResetting / IsSlotDisconnecting deliberately scan wider so the JIP pre-claim drain still matches an unclaimed leftover slot; a leftover under a shared RoleTag must never answer for the claimed one.
		MODULARTESTFRAMEWORK_API bool IsClaimedSlotRecycling(FName RoleTag, const FGuid& ConfigurationGuid) const;

		// Counts not Builder so this header stays free of MTFEnv.h. OutClaimedClientIndices[Index] true means ClientRoleName(Index) is warm; the warm set can be non-contiguous, so callers spawn exactly the false entries. False return only on bInUse contention.
		MODULARTESTFRAMEWORK_API bool TryClaim(int32 RequiredServers, int32 RequiredClients, const FGuid& RequiredConfigurationGuid, int32& OutClaimedServers, TArray<bool>& OutClaimedClientIndices);

		// Insert a worker MTF did not spawn as an Idle, Process-less slot under ConfigurationGuid so the existing TryClaim selects it.
		MODULARTESTFRAMEWORK_API bool AdoptAdvertisedWorker(FName RoleTag, const FMessageAddress& WorkerAddr, EWorkerLifetime Lifetime, const FGuid& ConfigurationGuid);

		// Claims one already-adopted Idle slot into the active backend, skipping TryClaim's bInUse guard (which refuses once the first claim bound the pool). False when no unclaimed slot matches RoleTag + guid.
		bool ClaimAdoptedSlot(FName RoleTag, const FGuid& ConfigurationGuid);

		// Wakes the in-session workers named in InstanceRoles (keyed by instance id) so each takes its assigned role, mounts companions, and advertises into this pool's WireSession.
		void BroadcastBootstrap(const TMap<FGuid, FName>& InstanceRoles);

		// Censuses in-session workers via FAutomation FindWorkers unioned with a doorbell ping (async); poll GetDiscoveredWorkers across ticks for the result. bResetDiscovered clears prior responders: true for the initial census, false to re-ping and accumulate.
		void RequestWorkerCensus(bool bResetDiscovered);
		TArray<FMTFDiscoveredWorker> GetDiscoveredWorkers() const;

		// True once the role has advertised into this pool's WireSession (a woken worker advertises after its endpoint starts).
		bool HasWorkerAdvertised(FName RoleTag) const;

		// Address a role last advertised from, for adopting a woken worker; false until it advertises.
		bool GetAdvertisedWorkerAddress(FName RoleTag, FMessageAddress& OutAddress);

		// Drops a role's stale wire advertisement before a wake so HasWorkerAdvertised reads false until the woken worker re-advertises; teardown does not clear it.
		void ClearWorkerAdvertisement(FName RoleTag);

		// Lifetime find/claim adopts a co-session worker with: Foreign when an external owner (Gauntlet) reaps the process (-MTF.E2E.AdoptForeign), else Borrowed (MTF woke it and shuts it down). Foreign also skips inter-test Reset.
		EWorkerLifetime GetCoSessionAdoptLifetime() const;

		// Lifetime of the first slot matching RoleTag; false when no such slot exists.
		MODULARTESTFRAMEWORK_API bool TryGetSlotLifetime(FName RoleTag, EWorkerLifetime& OutLifetime) const;

		// Claims the slot for ClientRoleName(ReservedIdx) for Join-In-Progress. Reuses if an existing slot has that exact tag and is not currently bInUse; else spawns it. ReservedIdx is the env-side slot index; passing it through guarantees pool RoleTag == ClientRoleName(env-idx). OutAddress may be unresolved if Spawning; backend polls WireSession->ResolveWorker(OutRoleTag) and calls ProgressClaimedSlot(OutRoleTag) each tick to advance Spawning -> Idle + Configure dispatch.
		MODULARTESTFRAMEWORK_API bool ClaimAdditionalClient(int32 ReservedIdx, FMessageAddress& OutAddress, FName& OutRoleTag);

		// Same as above plus per-slot InitOp/CleanupOp that travel with the per-slot Configure dispatch. Empty FMTFOpInvocation values are the no-op default.
		bool ClaimAdditionalClient(int32 ReservedIdx, const FMTFOpInvocation& InitOp, const FMTFOpInvocation& CleanupOp, FMessageAddress& OutAddress, FName& OutRoleTag);

		// Spawns an unclaimed slot for ClientRoleName(ReservedIdx) so the first ClaimAdditionalClient reuses a warm worker instead of blocking its test on a cold boot. No-op when the slot already exists.
		MODULARTESTFRAMEWORK_API void PreSpawnAdditionalClient(int32 ReservedIdx);

		// Releases a slot held by ClaimAdditionalClient back to the unclaimed warm-pool set. Sends Reset for slots past Spawning so the worker rolls back to a clean state; Spawning slots just clear bClaimed and let the spawn complete normally. Counterpart to the env-side AbandonAdditionalClientSlot - both must be called when a Join-In-Progress finalize fails terminally.
		void AbandonAdditionalClientSlot(FName RoleTag);

		// Returns bClaimedAsAdditional slots to warm-retained between tests so the next RequestAdditionalClient re-claims by RoleTag instead of refusing on bInUse.
		MODULARTESTFRAMEWORK_API void ReleaseAdditionalClientSlots();

		// Caller-driven slot progress. The pool no longer self-ticks; backends call ProgressClaimedSlot every wait iteration so Spawning -> Idle + Configure dispatch advance without depending on FTSTicker (which TickUntilLambda starves). TryClaim calls ProgressAllSlots before its topology check so pre-spawned slots resolve in time.
		void ProgressAllSlots();
		MODULARTESTFRAMEWORK_API void ProgressClaimedSlot(FName RoleTag);

		// An abandoned additional-client slot leaves the pumped baseline set mid-transition; its disconnect/reset must keep advancing between claims or it parks there and the next claim inherits the full transition wait.
		void ProgressTransientSlots();

		// Reaches only claimed slots matching TargetConfigurationGuid; the guid filter keeps a new suite's Configure off slots DetachBackend left claimed under another family.
		MODULARTESTFRAMEWORK_API void Configure(const FGuid& TargetConfigurationGuid, const FString& ServerMapURL, const TMap<FName, TMap<FString, FString>>& RoleCVarOverrides);

		// Same as above plus per-role InitOp/CleanupOp dispatched in HandleConfigure / HandleReset. Empty maps are equivalent to the no-op overload.
		void Configure(
			const FGuid& TargetConfigurationGuid,
			const FString& ServerMapURL,
			const TMap<FName, TMap<FString, FString>>& RoleCVarOverrides,
			const TMap<FName, FMTFOpInvocation>& RoleInitOps,
			const TMap<FName, FMTFOpInvocation>& RoleCleanupOps);

		// Armed by the backend before Configure when the incoming suite tolerates a shared boundary; one-shot, consumed by the next Configure call.
		void SetNextConfigureMayElide(bool bIncomingSuiteAllows);

		MODULARTESTFRAMEWORK_API int32 GetElidedConfigureCount() const;

		// Backend disconnecting between iterations / suite swaps. Slots stay claimed so the next backend re-attaches via TryClaim without paying Pool->Release + worker reset. Final pool teardown still goes through Release / ReleaseAndKill. bSuiteAllowsSharedEnvBoundary records whether the DEPARTING suite tolerates the next suite reusing its live world; both sides must allow before a Configure elides.
		void DetachBackend(bool bSuiteAllowsSharedEnvBoundary = false);

		// Fresh-spawn counterpart to DetachBackend: backend-owned processes enter the pool under SuiteConfigGuid for the next matching TryClaim; null/empty entries are roles the pool already covered.
		void RetainBackendWorkers(
			const FGuid& SuiteConfigGuid,
			TUniquePtr<FMonitoredProcess> ServerProc,
			const FMessageAddress& ServerAddr,
			TArray<TUniquePtr<FMonitoredProcess>> ClientProcs,
			const TArray<FMessageAddress>& ClientAddrs);

		MODULARTESTFRAMEWORK_API void Release();

		MODULARTESTFRAMEWORK_API void ReleaseAndKill();

		// RoleTag alone can collide across guid families.
		MODULARTESTFRAMEWORK_API bool KillSlot(FName RoleTag, const FGuid& ConfigurationGuid, int32 ExpectedProcessId = 0);

		// Snapshot of every current slot for UI display; safe to call every frame.
		MODULARTESTFRAMEWORK_API TArray<FWarmPoolSlotSnapshot> GetSlotSnapshots() const;

		// NAME_Server is private to this module; UI consumers that only need role-class grouping (client vs server) go through this instead.
		MODULARTESTFRAMEWORK_API static bool IsServerRoleTag(FName RoleTag);

		void ShutdownAll();

		const FGuid& GetSessionGuid() const;

		// True when this process is configured to expect co-session workers it can find/claim: an explicit -MTF.E2E.SessionGuid seed is set (Gauntlet/automation controller), or -SessionId placed it in a messaging session. Gates the backend's find/claim attempt; a plain standalone editor self-spawns instead.
		bool ExpectsCoSessionWorkers() const;

		FMTFWireSession* GetWireSession() const;
		FMessageAddress GetServerWorkerAddr() const;
		TArray<FMessageAddress> GetClientWorkerAddrs() const;

		// Per-slot progress detail for a live status readout; empty when every slot is an unclaimed warm spare.
		FString GetLiveStatusText() const;

#if !UE_BUILD_SHIPPING
		const TArray<FMTFWireSendRecord>& GetWireSendLog() const { return WireSendLog; }
		void ResetWireSendLog() { WireSendLog.Reset(); }

		// Test seam: marks the role configured so a pure-pool recycle test can reach the Configure-time Reset path without a live worker advertisement.
		MODULARTESTFRAMEWORK_API void SetRoleConfiguredForTest(FName RoleTag, bool bConfigured);

		// Test seam: reads back the wire's configured flag so a pure-pool test can assert a recycle path cleared it.
		MODULARTESTFRAMEWORK_API bool IsRoleConfiguredForTest(FName RoleTag) const;

		// Test seam: marks the role game-net connected so a pure-pool test can reach the Configure-time leave-session path without a live worker advertisement.
		MODULARTESTFRAMEWORK_API void SetRoleGameNetConnectedForTest(FName RoleTag, bool bConnected);

		// Test seam: stamps the role's advertisement clock so a pure-pool test can satisfy ProgressSlotImpl's post-Reset and post-Disconnect freshness fences without a live worker.
		MODULARTESTFRAMEWORK_API void MarkRoleAdvertisedForTest(FName RoleTag);
#endif

	private:

		// WireSession's RoleTag-keyed map last-write-wins, so mismatching-guid slots must die before the incoming claim's workers advertise.
		void DropMismatchingGuidSlots(const FGuid& KeepGuid);
		void ClearPendingConfigure();

		// Shared Adopt* insertion: Idle (never Spawning, which the stdout-silence reaper would false-kill) and Process-less.
		bool InsertAdoptedSlot(FName RoleTag, const FMessageAddress& WorkerAddr, EWorkerLifetime Lifetime, const FGuid& ConfigurationGuid);

		void RecordWireSend(FName Kind, const FMessageAddress& Target);

		// Processes one slot in place. May RemoveAt(SlotIndex) on death/silent-timeout; caller's iteration must respect the array change.
		void ProgressSlotImpl(int32 SlotIndex, double Now, double WorkerSilentSeconds);

		// Logs + cancels the process + clears the wire advertisement + removes the slot. Used by both silent-timeout branches in ProgressSlotImpl.
		void KillSlotForSilentTimeout(int32 SlotIndex, double WorkerSilentSeconds, const TCHAR* Reason);

		// Mechanical teardown shared by the silent-timeout reaper and the explicit KillSlot: cancel-or-shutdown, clear the wire advertisement, remove the slot. Caller logs first - Slots[SlotIndex] is still valid for that log line before this runs.
		void TerminateSlotAtIndex(int32 SlotIndex);

		// Windows-only: no cross-platform PID query exists on FProcHandle in this engine's public API.
		static int32 GetSlotProcessId(const FWarmPoolSlot& Slot);

		void DispatchConfigureToSlot(FWarmPoolSlot& Slot);

		// Dispatch wrapper applying the clients-out-first gate: a Configure that will ServerTravel is held until every claimed client has left the game session, so the travel never rips the session down under a live client.
		void TryDispatchPendingConfigure(FWarmPoolSlot& Slot);

		bool AreClientsClearOfSession() const;

		// Sends FMTFDisconnectFromServer over the wire (graceful UNetDriver::Shutdown), clears the wire advertisement, cancels the process, and removes the slot. Caller must be on the game thread and must respect the Slots array RemoveAt.
		void DropAdditionalSlot_GameThreadOnly(int32 SlotIndex);

		// Written on the pipe-reader thread, read by ProgressSlotImpl on the game thread; the Spawning silent-timeout trusts stdout because workers boot for minutes before the bus endpoint exists.
		void NotifySlotStdout(FName RoleTag);
		double GetLastStdoutTime(FName RoleTag) const;

		// Alive/dead comes from the process handle; stdout age rides along as detail and is never a death verdict.
		FString DescribeSlotLiveness(const FWarmPoolSlot& Slot, double Now) const;

		FString DescribeSlotWireState(const FWarmPoolSlot& Slot, double Now) const;

		// Predicts HandleConfigure's travel decision from the server's advertised state; any uncertainty reads as will-travel so clients are never left connected under a traveling server.
		bool WillServerTravelForConfigure(const FString& ServerMapURL) const;

		// Signature of the pending Configure as this slot would receive it, built from the same effective values DispatchConfigureToSlot sends.
		FString BuildPendingConfigSignatureForSlot(const FWarmPoolSlot& Slot) const;

		// True when every claimed slot in the pending guid family is already configured, settled, connected, and signature-identical to the pending Configure, so nothing needs sending.
		bool CanElidePendingConfigure() const;

		FGuid SessionGuid;
		bool bExpectsCoSessionWorkers = false;
		bool bAdoptCoSessionWorkersForeign = false;
		TUniquePtr<FMTFWireSession> WireSession;
		TArray<FWarmPoolSlot> Slots;
		FString PendingConfigureURL;
		TMap<FName, TMap<FString, FString>> PendingRoleCVarOverrides;
		TMap<FName, FMTFOpInvocation> PendingRoleInitOps;
		TMap<FName, FMTFOpInvocation> PendingRoleCleanupOps;
		bool bHasPendingConfigure = false;
		bool bPendingConfigureWillTravelServer = false;
		FGuid PendingConfigureTargetGuid;

		bool bNextConfigureMayElide = false;
		bool bPrevSuiteAllowedSharedBoundary = false;
		int32 ElidedConfigureCount = 0;

		mutable FCriticalSection LastStdoutLock;
		TMap<FName, double> LastStdoutTimePerRole;

		// Written by ProgressSlotImpl before RemoveAt destroys the dead slot's process; read once and cleared by GetLastDeathReason, all on the game thread so no lock needed.
		TMap<FName, FString> LastDeathReasonPerRole;

#if !UE_BUILD_SHIPPING
		TArray<FMTFWireSendRecord> WireSendLog;
#endif
	};
}
