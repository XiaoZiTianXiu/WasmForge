// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFEnv.h"

#include "E2E/MTFBuiltInOps.h"
#include "E2E/MTFOpMacros.h"
#include "E2E/MTFProjectSettings.h"
#include "E2E/MTFRoles.h"
#include "E2E/MTFWorkerEndpoint.h"
#include "MTFResolutionPreference.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "Iris/ReplicationSystem/NetRefHandle.h"
#include "Iris/ReplicationSystem/ObjectReplicationBridge.h"
#include "Iris/ReplicationSystem/ReplicationSystem.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Timespan.h"
#include "ModularTest.h"
#include "ModularTestLog.h"
#include "ModularTestSuite.h"

#include <atomic>

FMTFRoleSpec& FMTFRoleSpec::WithMap(const FString& InMap)
{
	InitialMap = InMap;
	return *this;
}

FMTFRoleSpec& FMTFRoleSpec::WithGameMode(TSubclassOf<AGameModeBase> InGameModeClass)
{
	checkf(bIsServer, TEXT("FMTFRoleSpec::WithGameMode: GameMode is server-authority in UE; call only on RequireServer()"));
	// Null is permitted - falls through to cmdline / content / project / framework default layers via the resolver. Guard the non-null check separately so
	// the format string can't deref InGameModeClass even if a future macro variant evaluates args eagerly.
	if (InGameModeClass != nullptr)
	{
		checkf(!InGameModeClass->HasAnyClassFlags(CLASS_Abstract),
			TEXT("FMTFRoleSpec::WithGameMode: %ls is abstract; server spawn will fail"),
			*InGameModeClass->GetPathName());
	}
	GameModeClass = InGameModeClass;
	return *this;
}

FMTFRoleSpec& FMTFRoleSpec::WithCVar(const FString& Name, const FString& Value)
{
	checkf(!Name.IsEmpty(), TEXT("FMTFRoleSpec::WithCVar: Name must be non-empty"));
	CVarOverrides.Emplace(Name, Value);
	return *this;
}

FMTFRoleSpec& FMTFRoleSpec::WithExternalSession()
{
	SessionAuthority = EMTFSessionAuthority::External;
	return *this;
}

FMTFRoleSpec& FMTFRoleSpec::WithOnlineServices()
{
	bOnlineServices = true;
	return *this;
}

FMTFRoleSpec& FMTFRoleSpec::WithRendering()
{
	checkf(!bIsServer, TEXT("FMTFRoleSpec::WithRendering: a dedicated server worker never renders; call only on RequireClient()"));
	bRendering = true;
	return *this;
}

FMTFRoleSpec& FMTFRoleSpec::WithWorkerExecutable(const FString& ExePath, const FString& BaseDir)
{
	checkf(!ExePath.IsEmpty(), TEXT("FMTFRoleSpec::WithWorkerExecutable: ExePath must be non-empty; omit the call to use the controller's own executable"));
	WorkerExecutable = ExePath;
	WorkerBaseDir = BaseDir;
	return *this;
}

const TArray<FMTFRoleSpec>& FMTFEnvBuilder::GetRoles() const
{
	return Roles;
}

FMTFRoleSpec& FMTFEnvBuilder::RequireServer()
{
	FMTFRoleSpec& Spec = Roles.AddDefaulted_GetRef();
	Spec.bIsServer = true;
	Spec.RoleName = TEXT("Server");
	return Spec;
}

FMTFRoleSpec& FMTFEnvBuilder::RequireClient()
{
	FMTFRoleSpec& Spec = Roles.AddDefaulted_GetRef();
	Spec.bIsServer = false;
	Spec.RoleName = FName(*FString::Printf(TEXT("Client%d"), ClientCount));
	++ClientCount;
	return Spec;
}

void FMTFEnvBuilder::RequireClients(int32 Count)
{
	checkf(Count >= 1, TEXT("FMTFEnvBuilder::RequireClients: Count must be >= 1 (got %d)"), Count);
	for (int32 ClientIndex = 0; ClientIndex < Count; ++ClientIndex)
	{
		RequireClient();
	}
}

void FMTFEnvBuilder::RequireClientsAtLeast(int32 Count)
{
	// Script feeds this and the runner reaches it during scheduling, so a garbage count would hang the whole run before any test starts.
	static constexpr int32 MaxDeclaredClients = 64;

	const int32 ClampedCount = FMath::Min(Count, MaxDeclaredClients);
	if (Count > MaxDeclaredClients)
	{
		UE_LOGF(LogModularTest, Warning, "FMTFEnvBuilder::RequireClientsAtLeast: declared client count %d exceeds the %d cap; clamping.", Count, MaxDeclaredClients);
	}

	for (int32 ClientIndex = ClientCount; ClientIndex < ClampedCount; ++ClientIndex)
	{
		RequireClient();
	}
}

void FMTFEnvBuilder::RequireClientRendering(int32 ClientIndex)
{
	int32 SeenClients = 0;

	for (FMTFRoleSpec& Spec : Roles)
	{
		if (Spec.bIsServer)
		{
			continue;
		}

		if (SeenClients == ClientIndex)
		{
			Spec.WithRendering();
			return;
		}

		++SeenClients;
	}
}

void FMTFEnvBuilder::RequireServerMapWhereUnset(const FString& Map)
{
	if (Map.IsEmpty())
	{
		return;
	}

	for (FMTFRoleSpec& Spec : Roles)
	{
		if (Spec.bIsServer && Spec.InitialMap.IsEmpty())
		{
			Spec.WithMap(Map);
			return;
		}
	}
}

void FMTFEnvBuilder::RequireServerGameModeWhereUnset(TSubclassOf<AGameModeBase> GameModeClass)
{
	if (GameModeClass == nullptr || GameModeClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return;
	}

	for (FMTFRoleSpec& Spec : Roles)
	{
		if (Spec.bIsServer && Spec.GameModeClass == nullptr)
		{
			Spec.WithGameMode(GameModeClass);
			return;
		}
	}
}

FMTFEnvBuilder& FMTFEnvBuilder::RequireBackend(EMTFBackend Backend)
{
	checkf(Backend != EMTFBackend::Unknown, TEXT("FMTFEnvBuilder::RequireBackend: backend must not be Unknown"));
	RequiredBackend = Backend;
	return *this;
}

FMTFEnvBuilder& FMTFEnvBuilder::WithServerRoleClass(TSubclassOf<UMTFServerRole> InClass)
{
	ServerRoleClass = InClass;
	return *this;
}

FMTFEnvBuilder& FMTFEnvBuilder::WithClientRoleClass(TSubclassOf<UMTFClientRole> InClass)
{
	ClientRoleClass = InClass;
	return *this;
}

EMTFBackend UMTFEnv::GetBackend() const
{
	return Backend;
}

UMTFServerRole* UMTFEnv::GetServer() const
{
	return Server;
}

const FMTFResolvedRoleConfig& UMTFEnv::GetResolvedRoleConfig(int32 RoleIndex) const
{
	check(ResolvedRoleConfigs.IsValidIndex(RoleIndex));
	return ResolvedRoleConfigs[RoleIndex];
}

UMTFServerRole* UMTFEnv::GetServerAt(int32 Idx) const
{
	return Idx == 0 ? Server.Get() : nullptr;
}

int32 UMTFEnv::GetServerCount() const
{
	return Server != nullptr ? 1 : 0;
}

UMTFClientRole* UMTFEnv::GetClient(int32 Idx) const
{
	return Clients.IsValidIndex(Idx) ? Clients[Idx].Get() : nullptr;
}

int32 UMTFEnv::GetClientCount() const
{
	return Clients.Num();
}

UMTFEditorOpHandler* UMTFEnv::GetEditorOpsByClass(TSubclassOf<UMTFEditorOpHandler> HandlerClass)
{
	check(IsInGameThread());

	if (HandlerClass == nullptr)
	{
		return nullptr;
	}

	UClass* Key = HandlerClass.Get();

	if (Key->HasAnyClassFlags(CLASS_Abstract))
	{
		UE_LOGF(LogModularTest, Error, "GetEditorOpsByClass: %ls is abstract", *Key->GetName());
		return nullptr;
	}

	if (TObjectPtr<UMTFEditorOpHandler>* Existing = EditorHandlerInstances.Find(Key))
	{
		return *Existing;
	}

	UMTFEditorOpHandler* NewHandler = NewObject<UMTFEditorOpHandler>(this, HandlerClass);
	EditorHandlerInstances.Add(Key, NewHandler);

	return NewHandler;
}

void UMTFEnv::ClearEditorHandlers()
{
	for (TMap<TObjectPtr<UClass>, TObjectPtr<UMTFEditorOpHandler>>::TIterator It = EditorHandlerInstances.CreateIterator(); It; ++It)
	{
		if (It.Value() != nullptr && It.Value()->ShouldPersistPerSuite())
		{
			continue;
		}

		It.RemoveCurrent();
	}
}

int32 UMTFEnv::ClaimAdditionalClientSlot(bool& bOutGrew)
{
	bOutGrew = false;

	// A late-join needs an established baseline; before finalize stamps the roster boundary, no slot can be classified as additional.
	if (BaselineClientCount == INDEX_NONE)
	{
		return INDEX_NONE;
	}

	int32 NewIdx = Clients.Num();
	for (int32 Idx = BaselineClientCount; Idx < Clients.Num(); ++Idx)
	{
		if (Clients[Idx] == nullptr && !PendingAdditionalClientIndices.Contains(Idx))
		{
			NewIdx = Idx;
			break;
		}
	}

	bOutGrew = (NewIdx == Clients.Num());

	WarnIfAdditionalClientDrift(NewIdx);

	return NewIdx;
}

void UMTFEnv::FinalizeAdditionalClientSlot(int32 NewIdx, bool bGrew)
{
	if (bGrew)
	{
		Clients.Add(nullptr);
	}

	PendingAdditionalClientIndices.Add(NewIdx);
}

void UMTFEnv::SetDeclaredAdditionalClientPrewarm(int32 Count)
{
	DeclaredAdditionalClientPrewarm = Count;
}

void UMTFEnv::WarnIfAdditionalClientDrift(int32 NewIdx) const
{
	// Only suites that opted into prewarm (declared > 0) are held to their count; a suite declaring 0 opted out and cold-spawns silently.
	if (DeclaredAdditionalClientPrewarm <= 0)
	{
		return;
	}

	const int32 ConcurrentAdditionalClients = (NewIdx - BaselineClientCount) + 1;
	if (ConcurrentAdditionalClients <= DeclaredAdditionalClientPrewarm)
	{
		return;
	}

	const FString DriftMessage = FString::Printf(TEXT("Test claimed %d concurrent additional client(s) but the suite's GetAdditionalClientPrewarmCount declares %d; client %d cold-spawns. Raise the declared count to prewarm it."), ConcurrentAdditionalClients, DeclaredAdditionalClientPrewarm, NewIdx);

	// Route through the owning suite so the warning lands in the test report; FAutomation's warning-log capture is off by default.
	if (UModularTestSuite* OwningSuite = GetTypedOuter<UModularTestSuite>())
	{
		OwningSuite->AddWarning(DriftMessage);
	}
	else
	{
		UE_LOGF(LogModularTest, Warning, "%ls", *DriftMessage);
	}
}

int32 UMTFEnv::RequestAdditionalClient()
{
	if (!BackendState.IsValid())
	{
		return INDEX_NONE;
	}

	bool bGrew = false;
	const int32 NewIdx = ClaimAdditionalClientSlot(bGrew);
	if (NewIdx == INDEX_NONE)
	{
		return INDEX_NONE;
	}

	if (!BackendState->RequestAdditionalClient(NewIdx))
	{
		return INDEX_NONE;
	}

	FinalizeAdditionalClientSlot(NewIdx, bGrew);
	return NewIdx;
}

bool UMTFEnv::IsAdditionalClientReady(int32 Idx)
{
	// A finalized slot removed its pending index, so the connected check must come first for the result to stay stable after first true; the baseline bound keeps the misuse ensure below reachable for non-late-join indices.
	if (BaselineClientCount != INDEX_NONE && Idx >= BaselineClientCount && Clients.IsValidIndex(Idx) && Clients[Idx] != nullptr)
	{
		return true;
	}

	if (BackendState.IsValid())
	{
		FString TerminalReason;
		if (BackendState->IsAdditionalClientFailed(Idx, TerminalReason))
		{
			return false;
		}
	}

	if (!ensureMsgf(PendingAdditionalClientIndices.Contains(Idx), TEXT("IsAdditionalClientReady(%d) called for an index that was not returned by RequestAdditionalClient"), Idx))
	{
		return false;
	}

	if (!Clients.IsValidIndex(Idx))
	{
		return false;
	}
	if (!BackendState.IsValid())
	{
		return false;
	}

	TObjectPtr<UMTFClientRole> NewClient;
	if (!BackendState->TryFinalizeAdditionalClient(Idx, NewClient))
	{
		return false;
	}

	checkf(NewClient != nullptr, TEXT("Backend returned ready=true with null OutClient at idx %d"), Idx);

	NewClient->SetIndex(Idx);
	Clients[Idx] = NewClient;
	PendingAdditionalClientIndices.Remove(Idx);
	return true;
}

bool UMTFEnv::WaitForAdditionalClientReady(int32 Idx, FMTFWaitOptions Opts)
{
	if (!Opts.MaxSeconds.IsSet())
	{
		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		Opts.MaxSeconds = Settings->OverallCeilingSeconds;
	}

	const FString Label = FString::Printf(TEXT("Additional client %d ready"), Idx);

	// Worker provisioning is not test logic, so it must not be charged against the per-test deadline.
	const double ProvisioningStart = FPlatformTime::Seconds();
	const FMTFDeadline SavedDeadline = TestDeadline;
	TestDeadline = FMTFDeadline{};

	TickUntil(Label, [this, Idx]()
	{
		if (Clients.IsValidIndex(Idx) && Clients[Idx] != nullptr)
		{
			return true;
		}

		if (!PendingAdditionalClientIndices.Contains(Idx))
		{
			return true;
		}

		return IsAdditionalClientReady(Idx);
	}, Opts);

	TestDeadline = SavedDeadline;
	if (TestDeadline.IsActive())
	{
		TestDeadline.DeadlineWallClock += FPlatformTime::Seconds() - ProvisioningStart;
	}

	if (Clients.IsValidIndex(Idx) && Clients[Idx] != nullptr)
	{
		return true;
	}

	FString FailureReason;
	const bool bTerminalFailure = BackendState.IsValid() && BackendState->IsAdditionalClientFailed(Idx, FailureReason);

	const bool bWaitStillOwnsSlot = PendingAdditionalClientIndices.Contains(Idx);

	// A test-driven abandon mid-wait is an expected exit, not a join failure; any other exit that leaves this wait owning the slot is reported and released.
	if (!bWaitStillOwnsSlot && !bTerminalFailure)
	{
		return false;
	}

	if (FailureReason.IsEmpty())
	{
		FailureReason = TEXT("late-join client never connected (server rejected the join or it timed out)");
	}

	UE_LOGF(LogModularTest, Error, "Additional client %d failed to join: %ls", Idx, *FailureReason);

	if (bWaitStillOwnsSlot)
	{
		AbandonAdditionalClientSlot(Idx);
	}

	return false;
}

void UMTFEnv::AbandonAdditionalClientSlot(int32 Idx)
{
	if (BackendState.IsValid())
	{
		BackendState->AbandonAdditionalClient(Idx);
	}

	PendingAdditionalClientIndices.Remove(Idx);

	if (BaselineClientCount != INDEX_NONE && Idx >= BaselineClientCount && Clients.IsValidIndex(Idx))
	{
		Clients[Idx] = nullptr;
	}
}

bool UMTFEnv::TickUntil(FStringView WaitLabel, TFunctionRef<bool()> Predicate, FMTFWaitOptions Opts)
{
	if (!BackendState.IsValid())
	{
		return false;
	}

	const double Start = FPlatformTime::Seconds();

	if (UE::MTF::AreTimeoutsSuppressed())
	{
		// FTimespan::MaxValue is UE's "wait forever" idiom (TFuture::Get, TaskGraph defaults). The loop only exits when the predicate becomes true; a false return here means non-timeout backend bail (shutdown, GC interrupt) and the backend already logged the cause - do not stamp a misleading Timeout failure.
		const double EffectivelyUnlimitedSeconds = FTimespan::MaxValue().GetTotalSeconds();
		FMTFDeadlineScope DeadlineGuard(this, EffectivelyUnlimitedSeconds);
		return BackendState->TickUntilLambda(WaitLabel, Predicate, EffectivelyUnlimitedSeconds);
	}

	const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double BackendCost = GetBackendCostMultiplier();
	const double DefaultCap = Settings->TickUntilDefaultSeconds * Scale * BackendCost;
	const double RequestedCap = Opts.MaxSeconds.IsSet() ? (Opts.MaxSeconds.GetValue() * Scale * BackendCost) : DefaultCap;
	const double Remaining = TestDeadline.Remaining();
	const double EffectiveCap = FMath::Min(RequestedCap, Remaining);

	// Tighten the per-test deadline for the duration of this wait so nested TickUntil / op-dispatch waits clamp to this outer cap.
	FMTFDeadlineScope DeadlineGuard(this, EffectiveCap);
	const bool bResult = BackendState->TickUntilLambda(WaitLabel, Predicate, EffectiveCap);
	if (!bResult)
	{
		const double Elapsed = FPlatformTime::Seconds() - Start;
		const bool bDeadlineWasLimiter = RequestedCap > Remaining;
		const FName StageThatExhausted = bDeadlineWasLimiter ? FName(TEXT("TestTotal")) : FName(TEXT("TickUntil"));

		if (!Opts.bExpectTimeout || bDeadlineWasLimiter)
		{
			PopulateAndLogTimeout(FName(TEXT("TickUntil")), WaitLabel, Elapsed, EffectiveCap, FStringView(), StageThatExhausted);
		}
		else
		{
			LastTimeout = FMTFTimeoutFailure{};
		}
	}
	return bResult;
}

bool UMTFEnv::WaitForReplication(UMTFClientRole* Client, FMTFObjectHandle Handle, FMTFWaitOptions Opts)
{
	if (Client == nullptr)
	{
		return false;
	}

	UMTFBuiltInClientOps* ClientOps = Client->GetOps<UMTFBuiltInClientOps>();
	if (ClientOps == nullptr)
	{
		return false;
	}

	return TickUntil(TEXT("client mirrors handle"),
		[ClientOps, Handle]() -> bool
		{
			return ClientOps->HasReplicatedObject(Handle);
		}, Opts);
}

bool UMTFEnv::WaitForUnreplication(UMTFClientRole* Client, FMTFObjectHandle Handle, FMTFWaitOptions Opts)
{
	if (Client == nullptr)
	{
		return false;
	}

	return TickUntilInline(Opts, Client, MTF_OP(TEXT("client unmirrors handle")),
		[](UWorld* ClientWorldPtr, FMTFObjectHandle TargetHandle) -> bool
		{
			UObject* Resolved = TargetHandle.ResolveByNetIdentity(ClientWorldPtr);
			if (Resolved == nullptr)
			{
				return true;
			}

			if (Resolved->GetWorld() != ClientWorldPtr)
			{
				return true;
			}

			UNetDriver* ClientNetDriver = ClientWorldPtr->GetNetDriver();
			UReplicationSystem* ClientRepSystem = ClientNetDriver != nullptr ? ClientNetDriver->GetReplicationSystem() : nullptr;
			UObjectReplicationBridge* ClientBridge = ClientRepSystem != nullptr ? ClientRepSystem->GetReplicationBridgeAs<UObjectReplicationBridge>() : nullptr;
			if (ClientBridge == nullptr)
			{
				return true;
			}

			const UE::Net::FNetRefHandle ClientRefHandle = ClientBridge->GetReplicatedRefHandle(Resolved);
			return !ClientRefHandle.IsValid();
		}, Handle);
}

bool UMTFEnv::WaitForReplicationBindAware(UMTFServerRole* InServer, UMTFClientRole* Client, FMTFObjectHandle& Handle, FMTFWaitOptions Opts)
{
	if (InServer == nullptr || Client == nullptr)
	{
		return false;
	}

	UMTFBuiltInServerOps* ServerOps = InServer->GetOps<UMTFBuiltInServerOps>();
	UMTFBuiltInClientOps* ClientOps = Client->GetOps<UMTFBuiltInClientOps>();
	if (ServerOps == nullptr || ClientOps == nullptr)
	{
		return false;
	}

	const FMTFObjectHandle OriginalHandle = Handle;

	const bool bMirrored = TickUntil(TEXT("client mirrors handle (bind-aware)"),
		[ServerOps, ClientOps, &Handle]() -> bool
		{
			Handle = ServerOps->RefreshHandle(Handle);
			return ClientOps->HasReplicatedObject(Handle);
		}, Opts);

	if (!bMirrored)
	{
		Handle = OriginalHandle;
	}

	return bMirrored;
}

bool UMTFEnv::TickAll(int32 NumTicks, FMTFWaitOptions Opts)
{
	if (NumTicks <= 0)
	{
		return true;
	}

	int32 TicksRemaining = NumTicks;
	return TickUntil(TEXT("TickAll"), [&TicksRemaining]() -> bool { return --TicksRemaining < 0; }, Opts);
}

bool UMTFEnv::TickUntilByName(const FString& WaitLabel, UObject* Role, FName OpName, const TArray<FInstancedStruct>& Args)
{
	return TickUntilByName(WaitLabel, Role, OpName, Args, FMTFWaitOptions{});
}

bool UMTFEnv::TickUntilByName(const FString& WaitLabel, UObject* Role, FName OpName, const TArray<FInstancedStruct>& Args, FMTFWaitOptions Opts)
{
	if (Role == nullptr)
	{
		UE_LOGF(LogModularTest, Error, "TickUntilByName: Role is null for op '%ls'", *OpName.ToString());
		return false;
	}

	UMTFServerRole* ServerRole = Cast<UMTFServerRole>(Role);
	UMTFClientRole* ClientRole = (ServerRole != nullptr) ? nullptr : Cast<UMTFClientRole>(Role);

	if (ServerRole == nullptr && ClientRole == nullptr)
	{
		UE_LOGF(LogModularTest, Error, "TickUntilByName: Role is neither UMTFServerRole nor UMTFClientRole (op '%ls')", *OpName.ToString());
		return false;
	}

	return TickUntil(WaitLabel, [ServerRole, ClientRole, OpName, &Args]() -> bool
	{
		FInstancedStruct OutResult = FInstancedStruct::Make<FMTFBoolResult>();

		const bool bDispatched = (ServerRole != nullptr)
			? ServerRole->InvokeServerOpByName(OpName, Args, OutResult)
			: ClientRole->InvokeClientOpByName(OpName, Args, OutResult);

		if (!bDispatched)
		{
			UE_LOGF(LogModularTest, Warning, "TickUntilByName: invoke failed for op '%ls'", *OpName.ToString());
			return false;
		}

		const FMTFBoolResult* Result = OutResult.GetPtr<FMTFBoolResult>();
		if (Result == nullptr)
		{
			UE_LOGF(LogModularTest, Warning, "TickUntilByName: op '%ls' did not return FMTFBoolResult", *OpName.ToString());
			return false;
		}

		return Result->bValue;
	}, Opts);
}

void UE::MTF::Private::ReportFailuresThroughEnv(UMTFEnv* Env, const TArray<FMTFRemoteFailure>& Failures, const FString& OpCallSite)
{
	if (Env != nullptr)
	{
		Env->ReportRemoteFailures(Failures, OpCallSite);
	}
}

void UMTFEnv::ReportRemoteFailures(const TArray<FMTFRemoteFailure>& Failures, const FString& OpCallSite)
{
	if (Failures.IsEmpty())
	{
		return;
	}

	UModularTest* Test = UE::MTF::Private::GetActiveMTFTest();
	if (Test == nullptr)
	{
		for (const FMTFRemoteFailure& Failure : Failures)
		{
			UE_LOGF(LogModularTest, Warning, "Remote failure with no active test: %ls [%ls:%d] [op %ls]", *Failure.FormattedMessage, *Failure.File, Failure.Line, *OpCallSite);
		}
		return;
	}

	for (const FMTFRemoteFailure& Failure : Failures)
	{
		const FString Loc = FString::Printf(TEXT("%ls [%ls:%d] [op %ls]"), *Failure.FormattedMessage, *Failure.File, Failure.Line, *OpCallSite);

		if (Failure.Severity == EMTFRemoteFailureSeverity::Require)
		{
			Test->RequireTrue(Loc, false);
		}
		else
		{
			Test->AssertTrue(Loc, false);
		}
	}
}

bool UMTFEnv::TickUntilRolesReady(FMTFWaitOptions Opts)
{
	return TickUntil(TEXT("roles ready"), [this]() -> bool
	{
		if (Server == nullptr || !Server->IsReady())
		{
			return false;
		}
		for (const TObjectPtr<UMTFClientRole>& Client : Clients)
		{
			if (Client == nullptr)
			{
				continue;
			}
			if (!Client->IsConnected())
			{
				return false;
			}
		}
		return true;
	}, Opts);
}

bool UMTFEnv::RunUntilDone(FStringView WaitLabel, TFunctionRef<void(const FMTFDone&)> InKick, FMTFWaitOptions Opts)
{
	struct FDoneState
	{
		std::atomic<bool> bDone{false};
	};
	TSharedRef<FDoneState> State = MakeShared<FDoneState>();

	FMTFDone Done = FMTFDone::CreateLambda([WeakState = TWeakPtr<FDoneState>(State)]()
	{
		if (TSharedPtr<FDoneState> Pinned = WeakState.Pin())
		{
			Pinned->bDone.store(true, std::memory_order_release);
		}
	});

	InKick(Done);

	if (State->bDone.load(std::memory_order_acquire))
	{
		return true;
	}

	return TickUntil(WaitLabel, [State]() -> bool { return State->bDone.load(std::memory_order_acquire); }, Opts);
}

void UMTFEnv::StartTest(double TotalSeconds)
{
	if (BackendState.IsValid())
	{
		BackendState->NotifyTestStarting();
	}

	// Non-positive or non-finite TotalSeconds = unstamped (no per-test deadline; wait sites still gate on AreTimeoutsSuppressed for "no timeouts").
	if (!FMath::IsFinite(TotalSeconds) || TotalSeconds <= 0.0)
	{
		TestDeadline.DeadlineWallClock = -1.0;
	}
	else
	{
		TestDeadline.DeadlineWallClock = FPlatformTime::Seconds() + TotalSeconds;
	}
	LastTimeout = FMTFTimeoutFailure{};
}

void UMTFEnv::EndTest()
{
	if (BackendState.IsValid())
	{
		BackendState->ResetPerTestState();
	}

	if (BaselineClientCount != INDEX_NONE && Clients.Num() > BaselineClientCount)
	{
		Clients.SetNum(BaselineClientCount);
	}

	PendingAdditionalClientIndices.Reset();

	TestDeadline = FMTFDeadline{};
}

const FMTFDeadline& UMTFEnv::Deadline() const
{
	return TestDeadline;
}

const FMTFTimeoutFailure& UMTFEnv::LastTimeoutFailure() const
{
	return LastTimeout;
}

double UMTFEnv::GetBackendCostMultiplier() const
{
	return BackendState.IsValid() ? BackendState->GetCostMultiplier() : 1.0;
}

int32 UMTFEnv::GetSharedEnvBoundaryElisionCount() const
{
	return BackendState.IsValid() ? BackendState->GetSharedEnvElisionCount() : 0;
}

void UMTFEnv::PopulateAndLogTimeout(FName Stage, FStringView WaitLabel, double ElapsedSeconds, double EffectiveBudget, FStringView InFlightContext, FName StageThatExhaustedBudget)
{
	LastTimeout.Stage = Stage;
	LastTimeout.WaitLabel = FString(WaitLabel);
	LastTimeout.ElapsedSeconds = ElapsedSeconds;
	LastTimeout.EffectiveBudget = EffectiveBudget;
	LastTimeout.InFlightContext = FString(InFlightContext);
	LastTimeout.StageThatExhaustedBudget = StageThatExhaustedBudget;

	UE_LOGF(LogModularTest, Error, "Timeout: stage=%ls label=%ls elapsed=%.2fs budget=%.2fs exhausted=%ls in-flight=%ls",
		*Stage.ToString(), *LastTimeout.WaitLabel, ElapsedSeconds, EffectiveBudget,
		*StageThatExhaustedBudget.ToString(), *LastTimeout.InFlightContext);
}

#if WITH_EDITOR
namespace UE::MTF::InProcess
{
	MODULARTESTFRAMEWORK_API TUniquePtr<IMTFBackendState> CreateBackendState(UMTFEnv& Env, FMTFEnvBuilder& Builder, TObjectPtr<UMTFServerRole>& OutServer, TArray<TObjectPtr<UMTFClientRole>>& OutClients);
}
namespace UE::MTF::MultiProcess
{
	MODULARTESTFRAMEWORK_API TUniquePtr<IMTFBackendState> CreateBackendState(UMTFEnv& Env, FMTFEnvBuilder& Builder, TObjectPtr<UMTFServerRole>& OutServer, TArray<TObjectPtr<UMTFClientRole>>& OutClients);
}
#endif

// Game-thread-only; the UI toggle and every backend consumer run on the GT, so no locking.
static TOptional<EMTFBackend> GRequestedBackendOverride;

void UMTFEnv::SetRequestedBackendOverride(TOptional<EMTFBackend> Override)
{
	check(IsInGameThread());

	GRequestedBackendOverride = Override;
}

EMTFBackend UMTFEnv::GetRequestedBackend()
{
	if (GRequestedBackendOverride.IsSet())
	{
		return GRequestedBackendOverride.GetValue();
	}

	static const EMTFBackend RequestedBackend = []()
	{
		FString ModeStr;
		const bool bNewFlagPresent = FParse::Value(FCommandLine::Get(), TEXT("-MTF.Backend="), ModeStr);

		if (!bNewFlagPresent && FParse::Value(FCommandLine::Get(), TEXT("-Env.Mode="), ModeStr))
		{
			UE_LOGF(LogModularTest, Warning, "-Env.Mode= is deprecated; use -MTF.Backend=InProcess|MultiProcess.");
		}

		return ModeStr.Equals(TEXT("MultiProcess"), ESearchCase::IgnoreCase) ? EMTFBackend::MultiProcess : EMTFBackend::InProcess;
	}();

	return RequestedBackend;
}

const TCHAR* LexToString(EMTFBackend Backend)
{
	switch (Backend)
	{
	case EMTFBackend::MultiProcess: return TEXT("MultiProcess");
	case EMTFBackend::InProcess:    return TEXT("InProcess");
	default:                        return TEXT("Unknown");
	}
}

void UMTFEnv::InitBackend(FMTFEnvBuilder& Builder)
{
	ResolvedRoleConfigs.Reset();
	const TArray<FMTFRoleSpec>& Roles = Builder.GetRoles();
	ResolvedRoleConfigs.Reserve(Roles.Num());
	for (const FMTFRoleSpec& Spec : Roles)
	{
		ResolvedRoleConfigs.Add(UE::MTF::E2E::ResolveMTFRoleConfig(Spec));
	}

	Backend = GetRequestedBackend();
	UE_LOGF(LogModularTest, Display, "E2E backend: %ls", LexToString(Backend));

#if WITH_EDITOR
	if (Backend == EMTFBackend::InProcess)
	{
		BackendState = UE::MTF::InProcess::CreateBackendState(*this, Builder, Server, Clients);
		bBackendCreateFailed = !BackendState.IsValid();
		return;
	}

	BackendState = UE::MTF::MultiProcess::CreateBackendState(*this, Builder, Server, Clients);
	bBackendCreateFailed = !BackendState.IsValid();
#else
	UE_LOGF(LogModularTest, Error, "UMTFEnv::InitBackend: %ls backend not available in this build.", Backend == EMTFBackend::MultiProcess ? TEXT("MultiProcess") : TEXT("InProcess (editor-only)"));
	bBackendCreateFailed = true;
#endif
}

void UMTFEnv::ShutdownBackend()
{
	// Notify roles BEFORE the backend (and its WireSession) is torn down. Lets remote roles
	// drop raw wire pointers so an author retaining a strong role ref can still safely call
	// IsReady / IsConnected without dereferencing freed wire state.
	if (Server != nullptr)
	{
		Server->OnBackendShutdown();
	}
	for (const TObjectPtr<UMTFClientRole>& Client : Clients)
	{
		if (Client != nullptr)
		{
			Client->OnBackendShutdown();
		}
	}

	Clients.Reset();
	Server = nullptr;
	BackendState.Reset();
	Backend = EMTFBackend::Unknown;
	bBackendCreateFailed = false;
	BaselineClientCount = INDEX_NONE;
}

bool UMTFEnv::IsInitBackendComplete()
{
	if (bBackendCreateFailed)
	{
		return true;
	}
	// Pre-InitBackend: keep polling rather than treating as success.
	if (!BackendState.IsValid())
	{
		return false;
	}
	// Call TryFinalize first - it drives the Pending->Failed timeout that IsInitFailed reads.
	const bool bFinalized = BackendState->TryFinalize(Server, Clients);

	if (bFinalized && BaselineClientCount == INDEX_NONE)
	{
		BaselineClientCount = Clients.Num();
	}

	return bFinalized || BackendState->IsInitFailed() || BackendState->IsInitSkipped();
}

bool UMTFEnv::IsBackendInitFailed() const
{
	return bBackendCreateFailed || (BackendState.IsValid() && BackendState->IsInitFailed());
}

bool UMTFEnv::IsShutdownBackendComplete() const
{
	return !BackendState.IsValid() || BackendState->IsShutdownComplete();
}

FString UMTFEnv::GetBackendInitFailureReason() const
{
	if (bBackendCreateFailed)
	{
		return TEXT("Backend factory returned null (mode unavailable in this build).");
	}
	if (BackendState.IsValid() && BackendState->IsInitFailed())
	{
		return BackendState->GetInitFailureReason();
	}
	return FString();
}

bool UMTFEnv::IsBackendInitSkipped() const
{
	return BackendState.IsValid() && BackendState->IsInitSkipped();
}

FString UMTFEnv::GetBackendInitSkipReason() const
{
	return BackendState.IsValid() && BackendState->IsInitSkipped() ? BackendState->GetInitSkipReason() : FString();
}

FString UMTFEnv::GetLiveStatusText() const
{
	return BackendState.IsValid() ? BackendState->GetLiveStatusText() : FString();
}

bool UMTFEnv::AreWorkerCompanionsPending() const
{
	return BackendState.IsValid() && BackendState->AreWorkerCompanionsPending();
}

namespace
{
	FCriticalSection& ContentDefaultsLock()
	{
		static FCriticalSection Instance;
		return Instance;
	}

	FMTFContentDefaults& ContentDefaults()
	{
		static FMTFContentDefaults Instance;
		return Instance;
	}

	const FMTFCmdlineDefaults& BuildCmdlineDefaults()
	{
		static FMTFCmdlineDefaults Cache = []()
		{
			FMTFCmdlineDefaults Out;
			const TCHAR* Cmdline = FCommandLine::Get();

			FString MapValue;
			if (FParse::Value(Cmdline, TEXT("-MTF.DefaultMap="), MapValue))
			{
				Out.Map = MoveTemp(MapValue);
			}

			FString GameModeValue;
			if (FParse::Value(Cmdline, TEXT("-MTF.DefaultGameMode="), GameModeValue))
			{
				Out.GameModePath = MoveTemp(GameModeValue);
			}

			Out.bUseFrameworkDefaults = FParse::Param(Cmdline, TEXT("MTF.UseFrameworkDefaults"));
			return Out;
		}();
		return Cache;
	}
}

void UMTFEnv::SetActiveContentDefaults(TOptional<FSoftObjectPath> Map, TOptional<FSoftClassPath> GameMode)
{
	FScopeLock Lock(&ContentDefaultsLock());
	ContentDefaults().Map = MoveTemp(Map);
	ContentDefaults().GameMode = MoveTemp(GameMode);
}

void UMTFEnv::ClearActiveContentDefaults()
{
	FScopeLock Lock(&ContentDefaultsLock());
	ContentDefaults() = FMTFContentDefaults{};
}

FMTFContentDefaults UMTFEnv::GetActiveContentDefaults()
{
	FScopeLock Lock(&ContentDefaultsLock());
	return ContentDefaults();
}

const FMTFCmdlineDefaults& UMTFEnv::GetCmdlineDefaults()
{
	return BuildCmdlineDefaults();
}

namespace UE::MTF::E2E
{
	bool HostAllowsWorkerRendering()
	{
		bool bOverride = false;

		if (FParse::Bool(FCommandLine::Get(), TEXT("MTF.E2E.WorkerRendering="), bOverride))
		{
			return bOverride;
		}

		return FApp::CanEverRender();
	}

	const TCHAR* GetFrameworkDefaultMap()
	{
		return TEXT("/Engine/Maps/Entry");
	}

	TSubclassOf<AGameModeBase> GetFrameworkDefaultGameMode()
	{
		return AGameModeBase::StaticClass();
	}

	static void LogResolvedRoleConfig(const FMTFRoleSpec& Spec, const FMTFResolvedRoleConfig& Resolved, const TCHAR* MapSource, const TCHAR* GameModeSource)
	{
		UE_LOGF(LogModularTest, Log, "Resolved role '%ls': Map='%ls' (from %ls), GameMode='%ls' (from %ls)%ls", *Spec.GetRoleName().ToString(), *Resolved.Map, MapSource, *GetNameSafe(Resolved.GameMode), GameModeSource, Resolved.SessionAuthority == EMTFSessionAuthority::External ? TEXT(" [external session]") : TEXT(""));
	}

	FMTFResolvedRoleConfig ResolveMTFRoleConfigWithInputs(
		const FMTFRoleSpec& Spec,
		const FMTFCmdlineDefaults& Cmdline,
		const FMTFContentDefaults& Content,
		const UModularTestFrameworkProjectSettings* ProjectSettings)
	{
		FMTFResolvedRoleConfig Resolved;
		Resolved.SessionAuthority = Spec.GetSessionAuthority();
		Resolved.bOnlineServices = Spec.UsesOnlineServices();
		Resolved.bRendering = Spec.UsesRendering();
		Resolved.WorkerExecutable = Spec.GetWorkerExecutable();
		Resolved.WorkerBaseDir = Spec.GetWorkerBaseDir();

		const TCHAR* MapSource = TEXT("framework default");
		const TCHAR* GameModeSource = TEXT("framework default");

		if (!Spec.GetInitialMap().IsEmpty())
		{
			Resolved.Map = Spec.GetInitialMap();
			MapSource = TEXT("suite spec");
		}

		if (Spec.GetGameMode() != nullptr)
		{
			Resolved.GameMode = Spec.GetGameMode();
			GameModeSource = TEXT("suite spec");
		}

		if (Cmdline.bUseFrameworkDefaults)
		{
			if (Cmdline.Map.IsSet() || Cmdline.GameModePath.IsSet())
			{
				UE_LOGF(LogModularTest, Warning, "MTF.UseFrameworkDefaults set together with MTF.DefaultMap/DefaultGameMode; framework defaults win, value overrides ignored.");
			}

			if (Resolved.Map.IsEmpty())
			{
				Resolved.Map = GetFrameworkDefaultMap();
				MapSource = TEXT("MTF.UseFrameworkDefaults");
			}
			if (Resolved.GameMode == nullptr)
			{
				Resolved.GameMode = GetFrameworkDefaultGameMode();
				GameModeSource = TEXT("MTF.UseFrameworkDefaults");
			}
			Resolved.Map = FPackageName::ObjectPathToPackageName(Resolved.Map);
			LogResolvedRoleConfig(Spec, Resolved, MapSource, GameModeSource);
			return Resolved;
		}

		// Map is a string PIE consumes directly; resolver does not TryLoad here. GameMode below TryLoadClass-es because the resolved value is a UClass*.
		if (Resolved.Map.IsEmpty() && Cmdline.Map.IsSet())
		{
			Resolved.Map = Cmdline.Map.GetValue();
			MapSource = TEXT("cmdline MTF.DefaultMap");
		}

		if (Resolved.GameMode == nullptr && Cmdline.GameModePath.IsSet())
		{
			const FSoftClassPath Path(Cmdline.GameModePath.GetValue());
			if (UClass* Loaded = Path.TryLoadClass<AGameModeBase>())
			{
				Resolved.GameMode = Loaded;
				GameModeSource = TEXT("cmdline MTF.DefaultGameMode");
			}
			else
			{
				UE_LOGF(LogModularTest, Warning, "MTF cmdline DefaultGameMode failed to load: %ls", *Cmdline.GameModePath.GetValue());
			}
		}

		if (Resolved.Map.IsEmpty() && Content.Map.IsSet() && !Content.Map.GetValue().IsNull())
		{
			Resolved.Map = Content.Map.GetValue().ToString();
			MapSource = TEXT("content defaults");
		}

		if (Resolved.GameMode == nullptr && Content.GameMode.IsSet() && !Content.GameMode.GetValue().IsNull())
		{
			if (UClass* Loaded = Content.GameMode.GetValue().TryLoadClass<AGameModeBase>())
			{
				Resolved.GameMode = Loaded;
				GameModeSource = TEXT("content defaults");
			}
			else
			{
				UE_LOGF(LogModularTest, Warning, "MTF content DefaultGameMode failed to load: %ls", *Content.GameMode.GetValue().ToString());
			}
		}

		if (Resolved.Map.IsEmpty() && ProjectSettings != nullptr && !ProjectSettings->DefaultMap.IsNull())
		{
			Resolved.Map = ProjectSettings->DefaultMap.ToString();
			MapSource = TEXT("project settings");
		}

		if (Resolved.GameMode == nullptr && ProjectSettings != nullptr && !ProjectSettings->DefaultGameMode.IsNull())
		{
			if (UClass* Loaded = ProjectSettings->DefaultGameMode.TryLoadClass<AGameModeBase>())
			{
				Resolved.GameMode = Loaded;
				GameModeSource = TEXT("project settings");
			}
			else
			{
				UE_LOGF(LogModularTest, Warning, "MTF project DefaultGameMode failed to load: %ls", *ProjectSettings->DefaultGameMode.ToString());
			}
		}

		if (Resolved.Map.IsEmpty())
		{
			Resolved.Map = GetFrameworkDefaultMap();
		}

		if (Resolved.GameMode == nullptr)
		{
			Resolved.GameMode = GetFrameworkDefaultGameMode();
		}

		Resolved.Map = FPackageName::ObjectPathToPackageName(Resolved.Map);

		LogResolvedRoleConfig(Spec, Resolved, MapSource, GameModeSource);

		return Resolved;
	}

	FMTFResolvedRoleConfig ResolveMTFRoleConfig(const FMTFRoleSpec& Spec)
	{
		return ResolveMTFRoleConfigWithInputs(
			Spec,
			UMTFEnv::GetCmdlineDefaults(),
			UMTFEnv::GetActiveContentDefaults(),
			GetDefault<UModularTestFrameworkProjectSettings>());
	}

	FGuid ComputeSuiteClaimIdentity(const UModularTestSuite* Suite, const FMTFResolvedRoleConfig& ResolvedServer, const TArray<const FMTFResolvedRoleConfig*>& ResolvedClients)
	{
		// A retained worker froze the emitted timeout args at spawn; folding them makes a slot spawned under different args respawn instead of running stale timeouts.
		FGuid Identity = UE::MTF::FoldTimeoutStateIntoConfigGuid(Suite != nullptr ? Suite->GetWorkerConfigurationGuid() : FGuid());

		Identity = FoldRoleLaunchStateIntoConfigGuid(Identity, ResolvedServer, ResolvedClients);

		FString ExtraServerArgs;
		TArray<FString> ExtraClientArgs;
		if (Suite != nullptr)
		{
			ExtraServerArgs = Suite->GetExtraServerCmdlineArgs();

			ExtraClientArgs.SetNum(ResolvedClients.Num());
			for (int32 ClientIndex = 0; ClientIndex < ResolvedClients.Num(); ++ClientIndex)
			{
				ExtraClientArgs[ClientIndex] = Suite->GetExtraClientCmdlineArgs(ClientIndex);
			}
		}

		// Workers are launched with the requested resolution preference baked into their command line, so a worker spawned
		// under another preference must not be claimed for this suite.
		const TOptional<EModularTestResolutionPreference> ResolutionPreference = UE::MTF::GetRequestedResolutionPreference();
		if (ResolutionPreference.IsSet())
		{
			ExtraServerArgs += FString::Printf(TEXT(" -MTF.ResolutionPreference=%ls"), LexToString(ResolutionPreference.GetValue()));
		}

		return FoldExtraWorkerArgsIntoConfigGuid(Identity, ExtraServerArgs, ExtraClientArgs);
	}
}
