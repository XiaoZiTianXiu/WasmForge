// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "E2E/MTFInProcessRoles.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFHandleResolveCache.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFWaitHeartbeat.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/EditorEngineDelegates.h"
#include "Editor/UnrealEdEngine.h"
#include "Interfaces/IMainFrameModule.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#if WITH_MODULAR_TEST_RUNNER
#include "IAutomationControllerModule.h"
#endif
#include "Misc/CommandLine.h"
#include "Misc/Optional.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "MTFScopedSuspendErrorCapture.h"
#include "MTFTimeoutSettings.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tickable.h"
#include "UnrealEngine.h"
#include "HAL/ThreadSafeBool.h"
#include "UnrealEdGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogMTFE2EInProc, Log, All);

namespace UE::MTF::Internal
{
	// AddPendingLateJoinClient and PlayInEditorSessionInfo are protected on UEditorEngine. Explicit template
	// instantiation grants access without an engine API touch (CWG141 resolution; standards-compliant).
	template <auto MemberPtr>
	struct TAddPendingLateJoinClientPtrCarrier
	{
		friend constexpr auto GetAddPendingLateJoinClientMemberPtr() { return MemberPtr; }
	};
	constexpr auto GetAddPendingLateJoinClientMemberPtr();
	template struct TAddPendingLateJoinClientPtrCarrier<&UEditorEngine::AddPendingLateJoinClient>;

	template <auto MemberPtr>
	struct TPlayInEditorSessionInfoPtrCarrier
	{
		friend constexpr auto GetPlayInEditorSessionInfoMemberPtr() { return MemberPtr; }
	};
	constexpr auto GetPlayInEditorSessionInfoMemberPtr();
	template struct TPlayInEditorSessionInfoPtrCarrier<&UEditorEngine::PlayInEditorSessionInfo>;

	template <auto MemberPtr>
	struct TCancelPendingPtrCarrier
	{
		friend constexpr auto GetCancelPendingMemberPtr() { return MemberPtr; }
	};
	constexpr auto GetCancelPendingMemberPtr();
	template struct TCancelPendingPtrCarrier<static_cast<void (UEngine::*)(FWorldContext&)>(&UEngine::CancelPending)>;
}

// RequestPlaySession queues for next editor tick and fires PostPIEStarted when ready.
// SOverlay attaches and project GameInstance hooks run in their normal order.
class FMTFInProcessBackend : public IMTFBackendState
{
public:
	enum class EStartupPhase : uint8
	{
		Queued,     // prior InProcess session still tearing down; requesting now would race CancelRequestPlaySession
		Pending,    // our RequestPlaySession is in flight; waiting for PostPIEStarted
		Ready,
		Failed,
		Skipped,    // host cannot run PIE (no level editor viewport); world test skips
		Finalized
	};

	TWeakObjectPtr<UMTFEnv> OwningEnv;
	int32 RequestedClientCount = 0;
	EStartupPhase Phase = EStartupPhase::Queued;
	FString FailureReason;
	FString SkipReason;
	double StartTimeSeconds = 0.0;

	FDelegateHandle PostStartedHandle;
	FDelegateHandle CancelledHandle;
	FDelegateHandle NetworkFailureHandle;
	FDelegateHandle TravelFailureHandle;

	FString ClientConnectFailureReason;
	FString LastStagingShortfall;
	bool bConnectWindowClosed = false;
	bool bAwaitingDeferredPIEInstances = false;

	// Held through pre-start; PlaySettings rooted via AddReferencedObjects below.
	FRequestPlaySessionParams Params;
	TObjectPtr<ULevelEditorPlaySettings> PlaySettings;

	TObjectPtr<UMTFServerRole_InProcess> StagedServer;
	TArray<TObjectPtr<UMTFClientRole_InProcess>> StagedClients;

	// Test-only injection point; null = default in-process roles.
	TSubclassOf<UMTFServerRole> ServerRoleClassOverride;
	TSubclassOf<UMTFClientRole> ClientRoleClassOverride;

	TArray<FString> AppliedCVarOverrideNames;

	// Late-dispatched Slate lambdas may outlive us; dtor flips *Alive=false first, lambdas check before touching `this`.
	TSharedRef<FThreadSafeBool, ESPMode::ThreadSafe> Alive = MakeShared<FThreadSafeBool, ESPMode::ThreadSafe>(true);

	// Guards reentrant TickAllStagedWorlds: timer / replication / gameplay code firing inside
	// World->Tick may call back into Env::TickUntil. UWorld::bInTick fires its own ensure on
	// reentrant World->Tick, so we drop reentrant invocations here before reaching that path.
	bool bInTickAllStagedWorlds = false;

	TArray<TWeakObjectPtr<UGameInstance>> KnownClientGameInstances;
	TOptional<int32> PendingAdditionalClientIdx;
	double AdditionalClientStartTime = 0.0;

	// Terminal late-join failures, keyed by slot index. Outlives the pending state (which AbandonPendingAdditionalClient resets) so the waiter can report the reason; cleared per-It in ResetPerTestState.
	TMap<int32, FString> FailedAdditionalClients;

	FMTFRoleSetupOp StoredCleanupOp;
	bool bHasStoredCleanupOp = false;
	bool bAdditionalClientStaged = false;

	// PIE has no single-instance teardown, so abandoned late-join instances idle on ParkMapURL until suite EndPlayMap.
	TArray<TObjectPtr<UMTFClientRole_InProcess>> ParkedClients;
	FString ParkMapURL;
	FString ServerConnectURL;
	TWeakObjectPtr<UNetConnection> PendingReclaimOldConnection;

	// RequestLateJoin has no cancel: an abandoned-while-pending spawn still materializes, so gate fresh drains to avoid double-spawning a ghost.
	int32 OutstandingLateJoinSpawns = 0;

	void ResetPendingAdditionalClient()
	{
		PendingAdditionalClientIdx.Reset();
		bAdditionalClientStaged = false;
		PendingReclaimOldConnection.Reset();

		// The snapshot must outlive an uncancelable in-flight spawn, or the next request's adoption scan reads every existing client as unknown and adopts the baseline client.
		if (OutstandingLateJoinSpawns == 0)
		{
			KnownClientGameInstances.Reset();
		}
	}

	void DispatchStoredCleanupOpIfPresent()
	{
		if (!bHasStoredCleanupOp || !StoredCleanupOp.IsSet())
		{
			return;
		}

		TMap<uint64, UE::MTF::FOpHandler>& CleanupRegistry = StoredCleanupOp.bServerSide
			? UE::MTF::GetServerOpRegistry()
			: UE::MTF::GetClientOpRegistry();
		UE::MTF::FOpHandler* CleanupHandler = CleanupRegistry.Find(static_cast<uint64>(StoredCleanupOp.OpHash));

		if (CleanupHandler == nullptr || CleanupHandler->TrampolineFn == nullptr)
		{
			UE_LOGF(LogMTFE2EInProc, Error, "DispatchStoredCleanupOpIfPresent: CleanupOp hash=%llu not registered in %ls registry", static_cast<uint64>(StoredCleanupOp.OpHash), StoredCleanupOp.bServerSide ? TEXT("server") : TEXT("client"));
		}
		else
		{
			UWorld* CleanupWorld = GEditor != nullptr ? GEditor->GetEditorWorldContext().World() : nullptr;
			FString CleanupErrorText;
			TArray<uint8> CleanupReplyBytes;
			CleanupHandler->TrampolineFn(CleanupWorld, StoredCleanupOp.MarshalledArgs, CleanupReplyBytes, CleanupErrorText);

			if (!CleanupErrorText.IsEmpty())
			{
				UE_LOGF(LogMTFE2EInProc, Error, "DispatchStoredCleanupOpIfPresent: CleanupOp hash=%llu failed: %ls", static_cast<uint64>(StoredCleanupOp.OpHash), *CleanupErrorText);
			}
		}

		StoredCleanupOp = FMTFRoleSetupOp{};
		bHasStoredCleanupOp = false;
	}

	void AbandonPendingAdditionalClient()
	{
		DispatchStoredCleanupOpIfPresent();

		if (PendingAdditionalClientIdx.IsSet())
		{
			const int32 PendingIdx = PendingAdditionalClientIdx.GetValue();

			if (UMTFEnv* Env = OwningEnv.Get())
			{
				Env->AbandonAdditionalClientSlot(PendingIdx);
			}
		}

		ResetPendingAdditionalClient();
	}

	void ParkAdditionalClient(int32 Index)
	{
		if (!StagedClients.IsValidIndex(Index) || StagedClients[Index] == nullptr)
		{
			return;
		}

		UMTFClientRole_InProcess* ParkingClient = StagedClients[Index];
		UWorld* ParkingWorld = ParkingClient->GetHandlerWorld();

		if (ParkingWorld == nullptr)
		{
			StagedClients[Index] = nullptr;
			return;
		}

		// Client travel is the orderly session-leave flow; a deliberate travel never enters the network-failure fallback path.
		// Assumes the park map package is resident (it booted the session); if LoadMap ever failed, engine travel-failure handling would fall back to the game default map.
		if (!ParkMapURL.IsEmpty() && GEngine != nullptr)
		{
			GEngine->SetClientTravel(ParkingWorld, *ParkMapURL, TRAVEL_Absolute);
		}

		ParkedClients.Add(ParkingClient);
		StagedClients[Index] = nullptr;

		UE_LOGF(LogMTFE2EInProc, Display, "ParkAdditionalClient: slot %d parked for re-claim via travel to '%ls'", Index, *ParkMapURL);
	}

	bool IsGameInstanceTracked(const UGameInstance* GameInst) const
	{
		if (StagedServer != nullptr && StagedServer->GameInstance.Get() == GameInst)
		{
			return true;
		}

		for (const UMTFClientRole_InProcess* Staged : StagedClients)
		{
			if (Staged != nullptr && Staged->GameInstance.Get() == GameInst)
			{
				return true;
			}
		}

		for (const UMTFClientRole_InProcess* Parked : ParkedClients)
		{
			if (Parked != nullptr && Parked->GameInstance.Get() == GameInst)
			{
				return true;
			}
		}

		return false;
	}

	void ParkUntrackedClientInstances()
	{
		if (GEngine == nullptr)
		{
			return;
		}

		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (Ctx.WorldType != EWorldType::PIE || Ctx.OwningGameInstance == nullptr || Ctx.World() == nullptr)
			{
				continue;
			}

			const ENetMode CtxNetMode = Ctx.World()->GetNetMode();
			if (CtxNetMode == NM_DedicatedServer || CtxNetMode == NM_ListenServer)
			{
				continue;
			}
			if (IsGameInstanceTracked(Ctx.OwningGameInstance))
			{
				continue;
			}

			// An unadopted late-join may still be mid-connect; cancel it so the park settles instead of racing a doomed travel.
			if (Ctx.PendingNetGame != nullptr)
			{
				if (FWorldContext* MutableCtx = GEngine->GetWorldContextFromWorld(Ctx.World()))
				{
					(GEngine->*UE::MTF::Internal::GetCancelPendingMemberPtr())(*MutableCtx);
				}
			}

			UMTFClientRole_InProcess* OrphanRole = NewObject<UMTFClientRole_InProcess>(OwningEnv.IsValid() ? static_cast<UObject*>(OwningEnv.Get()) : GetTransientPackage());
			OrphanRole->GameInstance = Ctx.OwningGameInstance;

			UWorld* OrphanWorld = OrphanRole->GetHandlerWorld();
			if (OrphanWorld != nullptr && !ParkMapURL.IsEmpty())
			{
				GEngine->SetClientTravel(OrphanWorld, *ParkMapURL, TRAVEL_Absolute);
			}

			ParkedClients.Add(OrphanRole);
			UE_LOGF(LogMTFE2EInProc, Warning, "ResetPerTestState: parked an untracked late-join client instance left behind by the previous test");
		}
	}

	bool AreParkedClientsSettled() const
	{
		for (const UMTFClientRole_InProcess* Parked : ParkedClients)
		{
			UWorld* ParkedWorld = Parked != nullptr ? Parked->GetHandlerWorld() : nullptr;
			if (ParkedWorld == nullptr)
			{
				continue;
			}

			UNetDriver* ParkedNetDriver = ParkedWorld->GetNetDriver();
			if (ParkedNetDriver != nullptr && ParkedNetDriver->ServerConnection != nullptr)
			{
				return false;
			}

			FWorldContext* ParkedCtx = GEngine != nullptr ? GEngine->GetWorldContextFromWorld(ParkedWorld) : nullptr;
			if (ParkedCtx != nullptr && ParkedCtx->PendingNetGame != nullptr)
			{
				return false;
			}
		}

		// The server runs its close handling (logout, player controller teardown) a tick after the departing client releases its connection; settling on the client side alone leaks that handling's log spew into the next test's capture window.
		UWorld* ServerWorld = StagedServer != nullptr ? StagedServer->GetHandlerWorld() : nullptr;
		UNetDriver* ServerNetDriver = ServerWorld != nullptr ? ServerWorld->GetNetDriver() : nullptr;

		if (ServerNetDriver != nullptr)
		{
			int32 ConnectedStagedClients = 0;

			for (const UMTFClientRole_InProcess* Staged : StagedClients)
			{
				UWorld* StagedWorld = Staged != nullptr ? Staged->GetHandlerWorld() : nullptr;
				UNetDriver* StagedNetDriver = StagedWorld != nullptr ? StagedWorld->GetNetDriver() : nullptr;

				if (StagedNetDriver != nullptr && StagedNetDriver->ServerConnection != nullptr)
				{
					++ConnectedStagedClients;
				}
			}

			if (ServerNetDriver->ClientConnections.Num() > ConnectedStagedClients)
			{
				return false;
			}
		}

		return true;
	}

	virtual void AbandonAdditionalClient(int32 ReservedIdx) override
	{
		if (PendingAdditionalClientIdx.IsSet() && PendingAdditionalClientIdx.GetValue() == ReservedIdx)
		{
			DispatchStoredCleanupOpIfPresent();
			ParkAdditionalClient(ReservedIdx);
			ResetPendingAdditionalClient();
			return;
		}

		ParkAdditionalClient(ReservedIdx);
	}

	virtual void ResetPerTestState() override
	{
		AbandonPendingAdditionalClient();

		for (int32 Index = RequestedClientCount; Index < StagedClients.Num(); ++Index)
		{
			ParkAdditionalClient(Index);
		}

		ParkUntrackedClientInstances();

		// A drain abandoned mid-flight must not gate the next test's fresh drain; anything it spawned is tracked by now or gets swept on a later reset.
		OutstandingLateJoinSpawns = 0;

		if (!UE::MTF::AreTimeoutsSuppressed() && !AreParkedClientsSettled())
		{
			const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
			const double SettleCap = Settings->InProcessStartupSeconds * UE::MTF::GetEffectiveTimeoutScale();

			bool bSettled = false;

			{
				// The server's departure handling (logout, player controller teardown) spews during the drain.
				[[maybe_unused]] FMTFScopedSuspendErrorCapture SuppressDepartureNoise;

				// Runs inside the owning test's EndTest phase: drain noise and a failed settle land on the leaking test's window, never the next test's.
				bSettled = TickUntilLambda(TEXT("parked clients settle"), [this]() -> bool { return AreParkedClientsSettled(); }, SettleCap);
			}

			if (!bSettled)
			{
				UE_LOGF(LogMTFE2EInProc, Error, "ResetPerTestState: parked clients did not settle within %.0fs; leaked state may bleed into the next test", SettleCap);
			}
		}

		FailedAdditionalClients.Reset();
		ClientConnectFailureReason.Reset();
		bConnectWindowClosed = true;
		UE::MTF::Private::FMTFHandleResolveCache::Get().Clear();
	}

	// Suites that connect clients themselves never trip the all-connected close, so the test-start edge bounds the watch to suite setup.
	virtual void NotifyTestStarting() override
	{
		bConnectWindowClosed = true;
	}

	virtual bool IsShutdownComplete() const override
	{
		if (IsEngineExitRequested())
		{
			return true;
		}

		return GEditor == nullptr || GEditor->PlayWorld == nullptr;
	}

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override
	{
		Collector.AddReferencedObject(PlaySettings);
		Collector.AddReferencedObject(StagedServer);
		Collector.AddReferencedObjects(StagedClients);
		Collector.AddReferencedObjects(ParkedClients);
	}
	virtual FString GetReferencerName() const override { return TEXT("FMTFInProcessBackend"); }
	virtual bool IsInitFailed() const override { return Phase == EStartupPhase::Failed || !ClientConnectFailureReason.IsEmpty(); }
	virtual FString GetInitFailureReason() const override { return FailureReason.IsEmpty() ? ClientConnectFailureReason : FailureReason; }
	virtual bool IsInitSkipped() const override { return Phase == EStartupPhase::Skipped; }
	virtual FString GetInitSkipReason() const override { return SkipReason; }
	virtual double GetCostMultiplier() const override { return 1.0; }

	virtual bool RequestAdditionalClient(int32 ReservedIdx, const FMTFRoleSetupOp& InInitOp, const FMTFRoleSetupOp& InCleanupOp) override
	{
		if (InInitOp.IsSet())
		{
			TMap<uint64, UE::MTF::FOpHandler>& InitRegistry = InInitOp.bServerSide
				? UE::MTF::GetServerOpRegistry()
				: UE::MTF::GetClientOpRegistry();
			UE::MTF::FOpHandler* InitHandler = InitRegistry.Find(static_cast<uint64>(InInitOp.OpHash));

			if (InitHandler == nullptr || InitHandler->TrampolineFn == nullptr)
			{
				UE_LOGF(LogMTFE2EInProc, Error, "RequestAdditionalClient: InitOp hash=%llu not registered in %ls registry", static_cast<uint64>(InInitOp.OpHash), InInitOp.bServerSide ? TEXT("server") : TEXT("client"));
				return false;
			}

			UWorld* InitWorld = GEditor != nullptr ? GEditor->GetEditorWorldContext().World() : nullptr;
			FString InitErrorText;
			TArray<uint8> InitReplyBytes;
			InitHandler->TrampolineFn(InitWorld, InInitOp.MarshalledArgs, InitReplyBytes, InitErrorText);

			if (!InitErrorText.IsEmpty())
			{
				UE_LOGF(LogMTFE2EInProc, Error, "RequestAdditionalClient: InitOp hash=%llu failed: %ls", static_cast<uint64>(InInitOp.OpHash), *InitErrorText);
				return false;
			}

			UE_LOGF(LogMTFE2EInProc, Display, "RequestAdditionalClient: InitOp hash=%llu dispatched OK", static_cast<uint64>(InInitOp.OpHash));
		}

		DispatchStoredCleanupOpIfPresent();

		StoredCleanupOp = InCleanupOp;
		bHasStoredCleanupOp = InCleanupOp.IsSet();

		return RequestAdditionalClient(ReservedIdx);
	}

	virtual bool RequestAdditionalClient(int32 ReservedIdx) override
	{
		if (Phase != EStartupPhase::Finalized)
		{
			UE_LOGF(LogMTFE2EInProc, Error, "RequestAdditionalClient: backend not finalized (phase=%d)", static_cast<int32>(Phase));
			return false;
		}
		if (PendingAdditionalClientIdx.IsSet())
		{
			UE_LOGF(LogMTFE2EInProc, Error, "RequestAdditionalClient: a previous request is still pending at idx %d", PendingAdditionalClientIdx.GetValue());
			return false;
		}
		if (GEditor == nullptr)
		{
			UE_LOGF(LogMTFE2EInProc, Error, "RequestAdditionalClient: GEditor unavailable");
			return false;
		}

		TOptional<FPlayInEditorSessionInfo>& SessionInfoRef = GEditor->*UE::MTF::Internal::GetPlayInEditorSessionInfoMemberPtr();
		if (!SessionInfoRef.IsSet())
		{
			UE_LOGF(LogMTFE2EInProc, Error, "RequestAdditionalClient: PlayInEditorSessionInfo not set; cannot late-join without an active InProcess session");
			return false;
		}

		while (ParkedClients.Num() > 0)
		{
			UMTFClientRole_InProcess* Candidate = ParkedClients.Pop();
			if (Candidate == nullptr || Candidate->GetHandlerWorld() == nullptr)
			{
				continue;
			}
			if (ServerConnectURL.IsEmpty())
			{
				ParkedClients.Add(Candidate);
				break;
			}

			UWorld* CandidateWorld = Candidate->GetHandlerWorld();
			UNetDriver* CandidateNetDriver = CandidateWorld->GetNetDriver();
			PendingReclaimOldConnection.Reset();
			if (CandidateNetDriver != nullptr)
			{
				PendingReclaimOldConnection = CandidateNetDriver->ServerConnection;
			}

			GEngine->SetClientTravel(CandidateWorld, *ServerConnectURL, TRAVEL_Absolute);

			Candidate->SetIndex(ReservedIdx);
			if (StagedClients.Num() <= ReservedIdx)
			{
				StagedClients.SetNum(ReservedIdx + 1);
			}
			StagedClients[ReservedIdx] = Candidate;

			AdditionalClientStartTime = FPlatformTime::Seconds();
			PendingAdditionalClientIdx = ReservedIdx;
			bAdditionalClientStaged = true;

			UE_LOGF(LogMTFE2EInProc, Display, "RequestAdditionalClient: re-claimed a parked client for slot %d", ReservedIdx);
			return true;
		}

		if (OutstandingLateJoinSpawns == 0)
		{
			TArray<TWeakObjectPtr<UGameInstance>> LocalKnownClientGameInstances;
			for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			{
				if (Ctx.WorldType != EWorldType::PIE)
				{
					continue;
				}
				UWorld* World = Ctx.World();
				UGameInstance* GameInst = Ctx.OwningGameInstance;
				if (World == nullptr || GameInst == nullptr)
				{
					continue;
				}
				if (World->GetNetMode() == NM_Client)
				{
					LocalKnownClientGameInstances.Add(GameInst);
				}
			}

			// RequestLateJoin sets PlayInEditorSessionInfo->bLateJoinRequested; UEditorEngine::Tick drains it next frame.
			// We cannot drive GEditor->Tick from inside FEngineLoop::Tick (re-enters EmitDynamicResolutionEvent), so run
			// the drain block ourselves via the CWG141 carrier.
			GEditor->RequestLateJoin();
			if (SessionInfoRef->bLateJoinRequested)
			{
				(GEditor->*UE::MTF::Internal::GetAddPendingLateJoinClientMemberPtr())();
			}

			KnownClientGameInstances = MoveTemp(LocalKnownClientGameInstances);
			++OutstandingLateJoinSpawns;

			UE_LOGF(LogMTFE2EInProc, Display, "RequestAdditionalClient: InProcess late-join requested at slot %d", ReservedIdx);
		}
		else
		{
			UE_LOGF(LogMTFE2EInProc, Display, "RequestAdditionalClient: reusing in-flight late-join spawn for slot %d", ReservedIdx);
		}

		AdditionalClientStartTime = FPlatformTime::Seconds();
		PendingAdditionalClientIdx = ReservedIdx;
		bAdditionalClientStaged = false;

		return true;
	}

	virtual bool TryFinalizeAdditionalClient(int32 Index, TObjectPtr<UMTFClientRole>& OutClient) override
	{
		if (!PendingAdditionalClientIdx.IsSet() || PendingAdditionalClientIdx.GetValue() != Index)
		{
			return false;
		}

		UMTFEnv* Env = OwningEnv.Get();
		if (Env == nullptr)
		{
			UE_LOGF(LogMTFE2EInProc, Error, "TryFinalizeAdditionalClient: env null");
			AbandonPendingAdditionalClient();
			return false;
		}

		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double LateJoinCap = Settings->InProcessStartupSeconds * UE::MTF::GetEffectiveTimeoutScale();
		if (!UE::MTF::AreTimeoutsSuppressed() && FPlatformTime::Seconds() - AdditionalClientStartTime > LateJoinCap)
		{
			const FString LateJoinFailureReason = bAdditionalClientStaged
				? FString::Printf(TEXT("late-join client staged but never connected within %.0fs; the server rejected the join (e.g. the match has already started)"), LateJoinCap)
				: FString::Printf(TEXT("no new client world appeared within %.0fs"), LateJoinCap);

			UE_LOGF(LogMTFE2EInProc, Error, "TryFinalizeAdditionalClient: late-join slot %d failed: %ls", Index, *LateJoinFailureReason);

			FailedAdditionalClients.Add(Index, LateJoinFailureReason);
			OutstandingLateJoinSpawns = 0;
			AbandonPendingAdditionalClient();
			return false;
		}

		if (!bAdditionalClientStaged)
		{
			UGameInstance* NewGameInstance = nullptr;
			for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			{
				if (Ctx.WorldType != EWorldType::PIE)
				{
					continue;
				}
				UWorld* World = Ctx.World();
				UGameInstance* GameInst = Ctx.OwningGameInstance;
				if (World == nullptr || GameInst == nullptr)
				{
					continue;
				}
				if (World->GetNetMode() != NM_Client)
				{
					continue;
				}

				bool bAlreadyKnown = false;
				for (const TWeakObjectPtr<UGameInstance>& Known : KnownClientGameInstances)
				{
					if (Known.Get() == GameInst)
					{
						bAlreadyKnown = true;
						break;
					}
				}
				if (!bAlreadyKnown)
				{
					NewGameInstance = GameInst;
					break;
				}
			}

			if (NewGameInstance == nullptr)
			{
				return false;
			}

			UClass* LateJoinClientClass = ClientRoleClassOverride != nullptr ? ClientRoleClassOverride.Get() : UMTFClientRole_InProcess::StaticClass();
			UMTFClientRole_InProcess* NewClient = NewObject<UMTFClientRole_InProcess>(Env, LateJoinClientClass);
			NewClient->GameInstance = NewGameInstance;
			NewClient->SetIndex(Index);
			if (StagedClients.Num() <= Index)
			{
				StagedClients.SetNum(Index + 1);
			}
			StagedClients[Index] = NewClient;
			bAdditionalClientStaged = true;
			OutstandingLateJoinSpawns = FMath::Max(0, OutstandingLateJoinSpawns - 1);
			UE_LOGF(LogMTFE2EInProc, Display, "TryFinalizeAdditionalClient: new InProcess client GameInstance staged at slot %d", Index);
		}

		UMTFClientRole_InProcess* StagedClient = StagedClients[Index];
		if (StagedClient == nullptr || !StagedClient->IsConnected())
		{
			return false;
		}

		if (PendingReclaimOldConnection.IsValid())
		{
			UWorld* CandidateWorld = StagedClient->GetHandlerWorld();
			UNetDriver* CandidateNetDriver = CandidateWorld != nullptr ? CandidateWorld->GetNetDriver() : nullptr;
			if (CandidateNetDriver == nullptr || CandidateNetDriver->ServerConnection == PendingReclaimOldConnection.Get())
			{
				return false;
			}
		}

		// The PIE server is stable for the suite lifetime, so the first captured connect URL stays valid for every re-claim.
		UWorld* ConnectedWorld = StagedClient->GetHandlerWorld();
		UNetDriver* ConnectedNetDriver = ConnectedWorld != nullptr ? ConnectedWorld->GetNetDriver() : nullptr;
		if (ConnectedNetDriver != nullptr && ConnectedNetDriver->ServerConnection != nullptr)
		{
			ServerConnectURL = ConnectedNetDriver->ServerConnection->URL.ToString();
		}

		OutClient = StagedClient;
		ResetPendingAdditionalClient();
		UE_LOGF(LogMTFE2EInProc, Display, "TryFinalizeAdditionalClient: late-join client at slot %d connected after %.2fs", Index, FPlatformTime::Seconds() - AdditionalClientStartTime);
		return true;
	}

	virtual bool IsAdditionalClientFailed(int32 Index, FString& OutReason) const override
	{
		if (const FString* Reason = FailedAdditionalClients.Find(Index))
		{
			OutReason = *Reason;
			return true;
		}

		return false;
	}

	// Detach on terminal transitions so late PostPIEStarted can't mutate StagedServer after the suite moved on.
	void UnregisterPIEDelegates()
	{
		if (PostStartedHandle.IsValid())
		{
			UE::Editor::PIE::OnPostStarted.Remove(PostStartedHandle);
			PostStartedHandle.Reset();
		}
		if (CancelledHandle.IsValid())
		{
			UE::Editor::PIE::OnCancel.Remove(CancelledHandle);
			CancelledHandle.Reset();
		}
	}

	void MarkFailed(const FString& Reason)
	{
		FailureReason = Reason;
		Phase = EStartupPhase::Failed;
		UnregisterPIEDelegates();
	}

	void MarkSkipped(const FString& Reason)
	{
		SkipReason = Reason;
		Phase = EStartupPhase::Skipped;
		UnregisterPIEDelegates();
	}

	virtual ~FMTFInProcessBackend() override
	{
		// Sentinel flip must precede UnregisterPIEDelegates so late lambdas see `dead` first.
		*Alive = false;

		UnregisterPIEDelegates();
		UnregisterConnectFailureWatch();

		for (const FString& Name : AppliedCVarOverrideNames)
		{
			IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
			if (CVar != nullptr)
			{
				CVar->Unset(ECVF_SetByGameOverride);
			}
		}
		AppliedCVarOverrideNames.Reset();

		UE::MTF::Private::FMTFHandleResolveCache::Get().Clear();

		if (GEditor != nullptr && GEditor->PlayWorld != nullptr)
		{
			GEditor->RequestEndPlayMap();
		}
	}

	void TickAllStagedWorlds(float DeltaSeconds)
	{
		// GEditor->Tick from a test re-enters the outer engine tick; tick worlds directly instead.
		if (bInTickAllStagedWorlds)
		{
			return;
		}
		TOptional<TGuardValue<bool>> TickGuard;
		TickGuard.Emplace(bInTickAllStagedWorlds, true);

		// UEngine::TickWorldTravel drives PendingNetGame::Tick which advances the connect handshake; without
		// it late-join clients stall forever in our test loop. Each per-role tick is wrapped in
		// FScopedConditionalWorldSwitcher so GWorld is set during tick and restored on scope exit (mirrors
		// the engine's own viewport tick pattern).
		TSet<const UWorld*> PumpedWorlds;

		if (StagedServer != nullptr)
		{
			if (UGameInstance* ServerGI = StagedServer->GameInstance.Get())
			{
				if (FWorldContext* ServerCtx = ServerGI->GetWorldContext())
				{
					if (UWorld* ServerWorld = ServerCtx->World())
					{
						FScopedConditionalWorldSwitcher ServerSwitcher(ServerWorld);
						GEngine->TickWorldTravel(*ServerCtx, DeltaSeconds);
						if (UWorld* CurrentServerWorld = ServerCtx->World())
						{
							CurrentServerWorld->Tick(LEVELTICK_All, DeltaSeconds);
							CurrentServerWorld->UpdateLevelStreaming();
							PumpedWorlds.Add(CurrentServerWorld);
						}
					}
				}
			}
		}

		for (UMTFClientRole_InProcess* Client : StagedClients)
		{
			if (Client == nullptr)
			{
				continue;
			}
			UGameInstance* ClientGI = Client->GameInstance.Get();
			if (ClientGI == nullptr)
			{
				continue;
			}
			FWorldContext* ClientCtx = ClientGI->GetWorldContext();
			if (ClientCtx == nullptr)
			{
				continue;
			}
			UWorld* ClientWorld = ClientCtx->World();
			if (ClientWorld == nullptr)
			{
				continue;
			}

			FScopedConditionalWorldSwitcher ClientSwitcher(ClientWorld);
			GEngine->TickWorldTravel(*ClientCtx, DeltaSeconds);
			if (UWorld* CurrentClientWorld = ClientCtx->World())
			{
				CurrentClientWorld->Tick(LEVELTICK_All, DeltaSeconds);
				CurrentClientWorld->UpdateLevelStreaming();
				PumpedWorlds.Add(CurrentClientWorld);
			}
		}

		{
			// Parked worlds outlive test boundaries and this pump runs every tick, so their noise cannot attribute to whichever test happens to be running.
			[[maybe_unused]] FMTFScopedSuspendErrorCapture SuppressParkedNoise(EMTFSuppressionOwner::Framework);

			// Parked clients left StagedClients, so this is the only site that pumps their travel; without it AreParkedClientsSettled never flips.
			for (UMTFClientRole_InProcess* Parked : ParkedClients)
			{
				if (Parked == nullptr)
				{
					continue;
				}
				UWorld* ParkedWorld = Parked->GetHandlerWorld();
				if (ParkedWorld == nullptr || PumpedWorlds.Contains(ParkedWorld))
				{
					continue;
				}
				FWorldContext* ParkedCtx = GEngine->GetWorldContextFromWorld(ParkedWorld);
				if (ParkedCtx == nullptr)
				{
					continue;
				}

				FScopedConditionalWorldSwitcher ParkedSwitcher(ParkedWorld);
				GEngine->TickWorldTravel(*ParkedCtx, DeltaSeconds);
				if (UWorld* CurrentParkedWorld = ParkedCtx->World())
				{
					CurrentParkedWorld->Tick(LEVELTICK_All, DeltaSeconds);
					CurrentParkedWorld->UpdateLevelStreaming();
					PumpedWorlds.Add(CurrentParkedWorld);
				}
			}
		}

		// UWorld::Tick only ticks world-bound tickables. World-less ones, such as the StreamableManager's deferred completion delegates, would otherwise stall for the whole wait.
		// The worlds are done for this pass, so drop the reentrancy guard first: a completion delegate that waits with
		// TickUntil must be able to advance the staged worlds.
		TickGuard.Reset();
		if (!PumpedWorlds.IsEmpty())
		{
			FTickableGameObject::TickObjects(nullptr, LEVELTICK_All, /*bIsPaused=*/false, DeltaSeconds);
		}

		// FTimerManager bucket selection, AsyncTrace eviction, and ~200 (GFrameCounter & N) heuristics
		// rely on this advancing; without it timers / async traces stall in our world-tick loop.
		++GFrameCounter;
	}

	// FTSTicker / FAsyncLoading not pumped (reentrancy risk: EndPIE, Slate, async-load callbacks mid-test); for waits depending on those, override UModularTest::IsTestComplete on a UModularTest subclass instead.
	virtual bool TickUntilLambda(FStringView WaitLabel, TFunctionRef<bool()> Predicate, double TimeoutSeconds) override
	{
		UE_LOGF(LogMTFE2EInProc, Verbose, "TickUntil enter: %.*ls (cap %.2fs)", WaitLabel.Len(), WaitLabel.GetData(), TimeoutSeconds);

		// A Python-driven test drives this wait inside FEditorScriptExecutionGuard (GAllowActorScriptExecutionInEditor=true), which makes
		// GetFunctionCallspace route every RPC Local; a client pawn's ServerMove would then run its server handler on a non-authority copy.
		TGuardValue<bool> DisallowScriptExecutionGuard(GAllowActorScriptExecutionInEditor, false);

		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		double LastHeartbeat = FPlatformTime::Seconds();

		// Map this site's unbounded-wait sentinel onto the heartbeat's non-positive cap.
		FMTFWaitHeartbeat WaitHeartbeat(WaitLabel, UE::MTF::AreTimeoutsSuppressed() ? 0.0 : TimeoutSeconds, FPlatformTime::Seconds());

		while (UE::MTF::AreTimeoutsSuppressed() || FPlatformTime::Seconds() < Deadline)
		{
			if (GEngine != nullptr)
			{
				GEngine->DelayGarbageCollection();
			}

			if (Predicate())
			{
				return true;
			}
			TickAllStagedWorlds(1.0f / 60.0f);
			if (UMTFEnv* Env = OwningEnv.Get())
			{
				Env->OnPostWorldsTicked.Broadcast();
			}

			const double Now = FPlatformTime::Seconds();
			if (Now - LastHeartbeat >= 1.0)
			{
#if WITH_MODULAR_TEST_RUNNER
				// Ping replies cannot arrive while this loop holds the game thread, so restart the lost-ping clock.
				// Do not tick the controller here: its pings go unanswered until the loop ends, and FAutomationControllerManager::HandlePongMessage can count the late replies against the next test (UE-405290).
				IAutomationControllerModule& AutomationControllerModule = IAutomationControllerModule::Get();
				AutomationControllerModule.GetAutomationController()->ResetDevicePingTimes();
#endif
				LastHeartbeat = Now;

				WaitHeartbeat.Tick(Now);
			}
		}
		return false;
	}

	virtual bool TryFinalize(TObjectPtr<UMTFServerRole>& OutServer, TArray<TObjectPtr<UMTFClientRole>>& OutClients) override
	{
		if (Phase == EStartupPhase::Finalized)
		{
			if (!bConnectWindowClosed && AreAllRequestedClientsConnected())
			{
				bConnectWindowClosed = true;
			}

			return true;
		}

		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double StartupCap = Settings->InProcessStartupSeconds * UE::MTF::GetEffectiveTimeoutScale();

		if (Phase == EStartupPhase::Queued)
		{
			IMainFrameModule* MainFrame = FModuleManager::GetModulePtr<IMainFrameModule>(TEXT("MainFrame"));
			if (MainFrame == nullptr || !MainFrame->GetParentWindow().IsValid())
			{
				const FString Reason = TEXT("InProcess PIE backend needs the editor main window; run world tests via a child editor");
				UE_LOGF(LogMTFE2EInProc, Display, "%ls", *Reason);
				MarkSkipped(Reason);
				return false;
			}

			// Prior session's async CancelRequestPlaySession would kill our RequestPlaySession.
			if (GEditor == nullptr || GEditor->PlayWorld != nullptr)
			{
				if (!UE::MTF::AreTimeoutsSuppressed() && FPlatformTime::Seconds() - StartTimeSeconds > StartupCap)
				{
					const FString Reason = FString::Printf(TEXT("Pre-start timeout (%.0fs): prior InProcess session did not tear down"), StartupCap);
					UE_LOGF(LogMTFE2EInProc, Error, "%ls", *Reason);
					MarkFailed(Reason);
				}
				return false;
			}

			if (GUnrealEd == nullptr)
			{
				const FString Reason = TEXT("GUnrealEd went null between Create and request");
				UE_LOGF(LogMTFE2EInProc, Error, "%ls", *Reason);
				MarkFailed(Reason);
				return false;
			}
			RegisterPIEDelegates();
			RegisterConnectFailureWatch();
			StartTimeSeconds = FPlatformTime::Seconds();
			GUnrealEd->RequestPlaySession(Params);
			Phase = EStartupPhase::Pending;
			return false;
		}
		if (Phase == EStartupPhase::Pending)
		{
			if (bAwaitingDeferredPIEInstances)
			{
				if (TryStagePIEInstances())
				{
					bAwaitingDeferredPIEInstances = false;
				}

				if (Phase == EStartupPhase::Failed)
				{
					return false;
				}
			}

			if (Phase == EStartupPhase::Pending && !UE::MTF::AreTimeoutsSuppressed() && FPlatformTime::Seconds() - StartTimeSeconds > StartupCap)
			{
				const FString WaitingOn = bAwaitingDeferredPIEInstances ? FString::Printf(TEXT("deferred PIE instances (%ls)"), *LastStagingShortfall) : FString(TEXT("PostPIEStarted"));
				const FString Reason = FString::Printf(TEXT("RequestPlaySession timeout (%.0fs) waiting for %ls"), StartupCap, *WaitingOn);
				UE_LOGF(LogMTFE2EInProc, Error, "%ls", *Reason);
				MarkFailed(Reason);
			}
			return false;
		}
		if (Phase == EStartupPhase::Failed || Phase == EStartupPhase::Skipped)
		{
			return false;
		}

		// AddReferencedObjects keeps staged refs rooted through in-test TickUntil loops.
		OutServer = StagedServer;
		OutClients.Reset();
		for (UMTFClientRole_InProcess* Client : StagedClients)
		{
			OutClients.Add(Client);
		}
		Phase = EStartupPhase::Finalized;
		UnregisterPIEDelegates();
		return true;
	}

	void OnPostPIEStarted(bool /*bSimulateInEditor*/)
	{
		// Late Slate dispatch after Unregister: Alive guards lifetime, Phase guards mid-session state.
		if (Phase != EStartupPhase::Pending)
		{
			return;
		}

		// Online PIE creates game instances as each login completes, so the full topology may not exist yet; TryFinalize keeps rescanning.
		if (!TryStagePIEInstances())
		{
			bAwaitingDeferredPIEInstances = Phase == EStartupPhase::Pending;
		}
	}

	bool TryStagePIEInstances()
	{
		UMTFEnv* Env = OwningEnv.Get();
		if (Env == nullptr)
		{
			const FString Reason = TEXT("OwningEnv became null during PIE startup");
			UE_LOGF(LogMTFE2EInProc, Error, "%ls", *Reason);
			MarkFailed(Reason);
			return false;
		}

		UGameInstance* FoundServerGI = nullptr;
		TArray<UGameInstance*> FoundClientGIs;
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (Ctx.WorldType != EWorldType::PIE)
			{
				continue;
			}
			UWorld* W = Ctx.World();
			UGameInstance* GI = Ctx.OwningGameInstance;
			if (W == nullptr || GI == nullptr)
			{
				continue;
			}
			// GameInstance is the stable handle; client UWorld may seamless-travel but GameInstance persists.
			const ENetMode NetMode = W->GetNetMode();
			if (NetMode == NM_ListenServer || NetMode == NM_Standalone || NetMode == NM_DedicatedServer)
			{
				// Second server-netmode world means topology is ambiguous (stale prior-InProcess context, leaked state, etc.).
				if (FoundServerGI != nullptr)
				{
					const FString Reason = FString::Printf(TEXT("PostPIEStarted: multiple server-netmode worlds found (first=%ls, second=%ls)"), *FoundServerGI->GetName(), *GI->GetName());
					UE_LOGF(LogMTFE2EInProc, Error, "%ls", *Reason);
					MarkFailed(Reason);
					return false;
				}
				FoundServerGI = GI;
			}
			else if (NetMode == NM_Client)
			{
				FoundClientGIs.Add(GI);
			}
		}

		if (FoundServerGI == nullptr)
		{
			LastStagingShortfall = FString::Printf(TEXT("no server GameInstance, %d client(s) present"), FoundClientGIs.Num());
			UE_LOGF(LogMTFE2EInProc, Verbose, "TryStagePIEInstances: %ls", *LastStagingShortfall);
			return false;
		}

		// Engine clamps client instances to min 1, so a 0-client topology produces one spurious client world we don't bind.
		const int32 ExpectedPIEClientCount = FMath::Max(RequestedClientCount, 1);
		if (FoundClientGIs.Num() > ExpectedPIEClientCount)
		{
			const FString Reason = FString::Printf(TEXT("InProcess produced %d client GameInstance(s); expected %d (topology=%d)"), FoundClientGIs.Num(), ExpectedPIEClientCount, RequestedClientCount);
			UE_LOGF(LogMTFE2EInProc, Error, "%ls", *Reason);
			MarkFailed(Reason);
			return false;
		}

		if (FoundClientGIs.Num() < ExpectedPIEClientCount)
		{
			LastStagingShortfall = FString::Printf(TEXT("%d/%d client GameInstance(s) present"), FoundClientGIs.Num(), ExpectedPIEClientCount);
			UE_LOGF(LogMTFE2EInProc, Verbose, "TryStagePIEInstances: %ls", *LastStagingShortfall);
			return false;
		}

		UE_LOGF(LogMTFE2EInProc, Display, "PostPIEStarted: server GameInstance=%ls, found %d client GameInstance(s) (topology=%d) after %.2fs",
			*FoundServerGI->GetName(), FoundClientGIs.Num(), RequestedClientCount, FPlatformTime::Seconds() - StartTimeSeconds);

		UClass* ServerClass = ServerRoleClassOverride != nullptr ? ServerRoleClassOverride.Get() : UMTFServerRole_InProcess::StaticClass();
		StagedServer = NewObject<UMTFServerRole_InProcess>(Env, ServerClass);
		StagedServer->GameInstance = FoundServerGI;

		UClass* ClientClass = ClientRoleClassOverride != nullptr ? ClientRoleClassOverride.Get() : UMTFClientRole_InProcess::StaticClass();
		StagedClients.Reset();
		for (int32 Index = 0; Index < RequestedClientCount; ++Index)
		{
			UMTFClientRole_InProcess* ClientRole = NewObject<UMTFClientRole_InProcess>(Env, ClientClass);
			ClientRole->GameInstance = FoundClientGIs[Index];
			ClientRole->SetIndex(Index);
			StagedClients.Add(ClientRole);
		}

		Phase = EStartupPhase::Ready;
		return true;
	}

	void OnCancelPIE()
	{
		const FString Reason = TEXT("Failed to set up PIE (Play-In-Editor cancelled during InProcess backend startup)");
		UE_LOGF(LogMTFE2EInProc, Error, "%ls", *Reason);
		MarkFailed(Reason);
	}

	// Registered post-drain so prior suites' async CancelPIE broadcasts can't reach us.
	void RegisterPIEDelegates()
	{
		FMTFInProcessBackend* SelfPtr = this;
		TSharedRef<FThreadSafeBool, ESPMode::ThreadSafe> AliveRef = Alive;
		PostStartedHandle = UE::Editor::PIE::OnPostStarted.AddLambda(
			[SelfPtr, AliveRef](const bool bSimulateInEditor)
			{
				if (!*AliveRef)
				{
					return;
				}
				SelfPtr->OnPostPIEStarted(bSimulateInEditor);
			});
		CancelledHandle = UE::Editor::PIE::OnCancel.AddLambda(
			[SelfPtr, AliveRef]()
			{
				if (!*AliveRef)
				{
					return;
				}
				SelfPtr->OnCancelPIE();
			});
	}

	bool AreAllRequestedClientsConnected() const
	{
		if (Phase != EStartupPhase::Finalized || StagedClients.Num() < RequestedClientCount)
		{
			return false;
		}

		for (UMTFClientRole_InProcess* StagedClient : StagedClients)
		{
			if (StagedClient != nullptr && !StagedClient->IsConnected())
			{
				return false;
			}
		}

		return true;
	}

	// Pending-connection failures broadcast with a null World (UEngine::TickWorldTravel), so a null World must not disqualify.
	void HandleConnectFailure(const UWorld* World, const TCHAR* FailureKind, const FString& ErrorString)
	{
		if (bConnectWindowClosed || Phase == EStartupPhase::Failed || !ClientConnectFailureReason.IsEmpty())
		{
			return;
		}

		if (AreAllRequestedClientsConnected())
		{
			bConnectWindowClosed = true;
			return;
		}

		if (World != nullptr && World->WorldType != EWorldType::PIE)
		{
			return;
		}

		ClientConnectFailureReason = FString::Printf(TEXT("client connection failed during suite setup: %ls: %ls"), FailureKind, *ErrorString);
		UE_LOGF(LogMTFE2EInProc, Error, "%ls", *ClientConnectFailureReason);
	}

	void RegisterConnectFailureWatch()
	{
		FMTFInProcessBackend* SelfPtr = this;
		TSharedRef<FThreadSafeBool, ESPMode::ThreadSafe> AliveRef = Alive;
		NetworkFailureHandle = GEngine->OnNetworkFailure().AddLambda(
			[SelfPtr, AliveRef](UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& ErrorString)
			{
				if (!*AliveRef)
				{
					return;
				}
				SelfPtr->HandleConnectFailure(World, ENetworkFailure::ToString(FailureType), ErrorString);
			});
		TravelFailureHandle = GEngine->OnTravelFailure().AddLambda(
			[SelfPtr, AliveRef](UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString)
			{
				if (!*AliveRef)
				{
					return;
				}
				SelfPtr->HandleConnectFailure(World, ETravelFailure::ToString(FailureType), ErrorString);
			});
	}

	void UnregisterConnectFailureWatch()
	{
		if (GEngine == nullptr)
		{
			return;
		}

		if (NetworkFailureHandle.IsValid())
		{
			GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
			NetworkFailureHandle.Reset();
		}

		if (TravelFailureHandle.IsValid())
		{
			GEngine->OnTravelFailure().Remove(TravelFailureHandle);
			TravelFailureHandle.Reset();
		}
	}

	static TUniquePtr<IMTFBackendState> Create(UMTFEnv& Env, FMTFEnvBuilder& Builder)
	{
		if (GEditor == nullptr || GUnrealEd == nullptr)
		{
			UE_LOGF(LogMTFE2EInProc, Error, "InProcess backend requires editor (GEditor/GUnrealEd null)");
			return nullptr;
		}

		const TSubclassOf<UMTFServerRole> ServerOverride = Builder.GetServerRoleClass();
		if (ServerOverride != nullptr && !ServerOverride->IsChildOf(UMTFServerRole_InProcess::StaticClass()))
		{
			UE_LOGF(LogMTFE2EInProc, Error, "WithServerRoleClass(%ls) is not a UMTFServerRole_InProcess subclass; InProcess backend requires backend-matching role classes", *ServerOverride->GetName());
			return nullptr;
		}

		const TSubclassOf<UMTFClientRole> ClientOverride = Builder.GetClientRoleClass();
		if (ClientOverride != nullptr && !ClientOverride->IsChildOf(UMTFClientRole_InProcess::StaticClass()))
		{
			UE_LOGF(LogMTFE2EInProc, Error, "WithClientRoleClass(%ls) is not a UMTFClientRole_InProcess subclass; InProcess backend requires backend-matching role classes", *ClientOverride->GetName());
			return nullptr;
		}

		int32 NumClients = 0;
		for (const FMTFRoleSpec& Spec : Builder.GetRoles())
		{
			if (!Spec.IsServer())
			{
				++NumClients;
			}
		}

		TUniquePtr<FMTFInProcessBackend> Self = MakeUnique<FMTFInProcessBackend>();
		Self->OwningEnv = &Env;
		Self->RequestedClientCount = NumClients;
		Self->StartTimeSeconds = FPlatformTime::Seconds();
		Self->ServerRoleClassOverride = Builder.GetServerRoleClass();
		Self->ClientRoleClassOverride = Builder.GetClientRoleClass();

		Self->PlaySettings = NewObject<ULevelEditorPlaySettings>();

		const int32 EffectivePlayClientCount = FMath::Max(NumClients, 1);
		Self->PlaySettings->SetPlayNetMode(PIE_Client);
		Self->PlaySettings->SetPlayNumberOfClients(EffectivePlayClientCount);
		Self->PlaySettings->SetRunUnderOneProcess(true);
		Self->PlaySettings->bLaunchSeparateServer = false;

		TSubclassOf<AGameModeBase> GameModeOverride = AGameModeBase::StaticClass();
		FString MapOverride = TEXT("/Engine/Maps/Entry");
		const TArray<FMTFRoleSpec>& Roles = Builder.GetRoles();
		for (int32 RoleIdx = 0; RoleIdx < Roles.Num(); ++RoleIdx)
		{
			if (!Roles[RoleIdx].IsServer())
			{
				continue;
			}

			const FMTFResolvedRoleConfig& Resolved = Env.GetResolvedRoleConfig(RoleIdx);
			GameModeOverride = Resolved.GameMode;
			MapOverride = Resolved.Map;
			break;
		}

		if (!MapOverride.IsEmpty() && GameModeOverride != nullptr)
		{
			Self->ParkMapURL = FString::Printf(TEXT("%s?Game=%s"), *MapOverride, *GameModeOverride->GetPathName());
		}

		Self->Params.EditorPlaySettings = Self->PlaySettings;
		Self->Params.WorldType = EPlaySessionWorldType::PlayInEditor;
		Self->Params.GlobalMapOverride = MapOverride;
		// OSS login callbacks never fire headless without credentials; tests would hang SuiteSetup.
		Self->Params.bAllowOnlineSubsystem = false;
		Self->Params.GameModeOverride = GameModeOverride;

		// Controller and worker share this process; apply cvars now so OnGameStateSet sees the override when InProcess worlds spawn.
		for (const FMTFRoleSpec& Spec : Builder.GetRoles())
		{
			for (const TPair<FString, FString>& Override : Spec.GetCVarOverrides())
			{
				IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Override.Key);
				if (CVar == nullptr)
				{
					UE_LOGF(LogMTFE2EInProc, Warning, "InProcess WithCVar: cvar '%ls' not found; skipping", *Override.Key);
					continue;
				}

				CVar->Set(*Override.Value, ECVF_SetByGameOverride);

				const uint32 OwnerPriority = CVar->GetFlags() & ECVF_SetByMask;
				if (OwnerPriority > static_cast<uint32>(ECVF_SetByGameOverride))
				{
					UE_LOGF(LogMTFE2EInProc, Error, "InProcess WithCVar: cvar '%ls' Set outranked by higher-priority source; wanted='%ls' (try unsetting cmdline / console override)", *Override.Key, *Override.Value);
					continue;
				}

				Self->AppliedCVarOverrideNames.AddUnique(Override.Key);
				UE_LOGF(LogMTFE2EInProc, Log, "InProcess WithCVar: applied cvar '%ls'='%ls'", *Override.Key, *Override.Value);
			}
		}

		return TUniquePtr<IMTFBackendState>(Self.Release());
	}
};

namespace UE::MTF::InProcess
{
	MODULARTESTFRAMEWORK_API TUniquePtr<IMTFBackendState> CreateBackendState(UMTFEnv& Env, FMTFEnvBuilder& Builder, TObjectPtr<UMTFServerRole>& /*OutServer*/, TArray<TObjectPtr<UMTFClientRole>>& /*OutClients*/)
	{
		// Without -nomcp, online-services log noise drowns real failures in the log.
		if (!FParse::Param(FCommandLine::Get(), TEXT("nomcp")))
		{
			UE_LOGF(LogMTFE2EInProc, Warning,
				"Running MTF E2E without -nomcp. Online services may reject identity-less PIE clients and the log will contain online-services errors. Add -nomcp for a clean run.");
		}
		return FMTFInProcessBackend::Create(Env, Builder);
	}
}

#endif // WITH_EDITOR
