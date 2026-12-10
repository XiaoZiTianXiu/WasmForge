// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Misc/Optional.h"
#include "Templates/SubclassOf.h"
#include "UObject/GCObject.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPath.h"

#include "E2E/MTFActorHandle.h"
#include "E2E/MTFInvokeArgs.h"
#include "E2E/MTFObjectHandle.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFOpMarshal.h"
#include "E2E/MTFRoles.h"
#include "ModularTestLog.h"
#include "MTFTimeoutTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Tuple.h"

#include <type_traits>

#include "MTFEnv.generated.h"

class AGameModeBase;
class IAutomationLatentCommand;

DECLARE_DELEGATE(FMTFDone);

namespace UE::MTF
{
	// Primes StartTime so latent commands that read it (FWaitLatentCommand, etc.) work.
	template <typename TCmd>
	class TStartTimePrimer : public TCmd
	{
	public:
		using TCmd::TCmd;

		virtual bool Update() override
		{
			if (this->StartTime == 0.0)
			{
				this->StartTime = FPlatformTime::Seconds();
			}
			return TCmd::Update();
		}
	};

	// TCmd must have a public constructor (MakeShared instantiates from outside the class) and not be final.
	template <typename TCmd, typename... TArgs>
	TSharedRef<TStartTimePrimer<TCmd>> MakeLatentCommand(TArgs&&... Args)
	{
		return MakeShared<TStartTimePrimer<TCmd>>(Forward<TArgs>(Args)...);
	}
}

UENUM()
enum class EMTFBackend : uint8
{
	Unknown,
	InProcess,
	MultiProcess
};

MODULARTESTFRAMEWORK_API const TCHAR* LexToString(EMTFBackend Backend);

// Framework: MTF drives travel and can recycle the worker by Reset. External: an outside owner (matchmaking, an edit session) drives the session, so the framework's only lever is killing the worker.
UENUM()
enum class EMTFSessionAuthority : uint8
{
	Framework,
	External
};

USTRUCT()
struct FMTFResolvedRoleConfig
{
	GENERATED_BODY()

	UPROPERTY()
	FString Map;

	UPROPERTY()
	TSubclassOf<AGameModeBase> GameMode;

	UPROPERTY()
	EMTFSessionAuthority SessionAuthority = EMTFSessionAuthority::Framework;

	UPROPERTY()
	bool bOnlineServices = false;

	UPROPERTY()
	bool bRendering = false;

	UPROPERTY()
	FString WorkerExecutable;

	UPROPERTY()
	FString WorkerBaseDir;
};

struct FMTFCmdlineDefaults
{
	TOptional<FString> Map;
	TOptional<FString> GameModePath;
	// Global kill: forces fall-through to framework defaults; bypasses cmdline value overrides + content + project layers. Layer-1 spec override still wins on top.
	bool bUseFrameworkDefaults = false;
};

struct FMTFContentDefaults
{
	TOptional<FSoftObjectPath> Map;
	TOptional<FSoftClassPath> GameMode;
};

class FMTFEnvBuilder;
class FMTFRoleSpec;
class UModularTestFrameworkProjectSettings;
class UModularTestSuite;

namespace UE::MTF::E2E
{
	MODULARTESTFRAMEWORK_API const TCHAR* GetFrameworkDefaultMap();
	MODULARTESTFRAMEWORK_API TSubclassOf<AGameModeBase> GetFrameworkDefaultGameMode();

	MODULARTESTFRAMEWORK_API FMTFResolvedRoleConfig ResolveMTFRoleConfigWithInputs(
		const FMTFRoleSpec& Spec,
		const FMTFCmdlineDefaults& Cmdline,
		const FMTFContentDefaults& Content,
		const UModularTestFrameworkProjectSettings* ProjectSettings);

	MODULARTESTFRAMEWORK_API FMTFResolvedRoleConfig ResolveMTFRoleConfig(const FMTFRoleSpec& Spec);

	// Extra worker cmdline args freeze at spawn like launch state does; folding them keeps two suites that differ only in extra args from warm re-attaching each other's workers. All-empty args return the guid untouched so the default pre-spawn family is preserved.
	MODULARTESTFRAMEWORK_API FGuid FoldExtraWorkerArgsIntoConfigGuid(const FGuid& ConfigGuid, const FString& ExtraServerArgs, const TArray<FString>& ExtraClientArgs);

	// The claim identity a suite's MultiProcess backend uses: worker-config guid folded with timeout state, role launch state, and extra worker args. Every prewarm stamp must come from this same computation or the prewarmed worker dies at first claim.
	MODULARTESTFRAMEWORK_API FGuid ComputeSuiteClaimIdentity(const UModularTestSuite* Suite, const FMTFResolvedRoleConfig& ResolvedServer, const TArray<const FMTFResolvedRoleConfig*>& ResolvedClients);

	// Spec-declared role launch state freezes at spawn; folding it into the claim identity makes a suite with different launch modes respawn instead of re-attaching a mismatched warm worker. Identity is unchanged when every role is in the default state.
	MODULARTESTFRAMEWORK_API FGuid FoldRoleLaunchStateIntoConfigGuid(const FGuid& ConfigGuid, const FMTFResolvedRoleConfig& ResolvedServer, const TArray<const FMTFResolvedRoleConfig*>& ResolvedClients);

	// The spawn arg and the rendering skip must share one answer: a worker given a real RHI dies selecting an adapter on a GPU-less host.
	MODULARTESTFRAMEWORK_API bool HostAllowsWorkerRendering();

	MODULARTESTFRAMEWORK_API bool DoesSuiteRequireRendering(const UModularTestSuite* Suite);

	// For a caller that already built the suite's effective topology; rebuilding it would run the suite's declarations a second time.
	MODULARTESTFRAMEWORK_API bool DoesTopologyRequireRendering(const FMTFEnvBuilder& Builder);
}

struct FMTFRoleSetupOp
{
	int64 OpHash = 0;
	bool bServerSide = false;
	TArray<uint8> MarshalledArgs;

	bool IsSet() const { return OpHash != 0; }
};

namespace UE::MTF::Private
{
	// Force-links the trampoline in both server + client registries; bServerSide is runtime.
	template <uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
	FMTFRoleSetupOp MakeRoleSetupOp(bool bServerSide, TCallArgs&&... Args)
	{
		using TLambdaDecay = std::decay_t<TLambda>;

		static_assert(std::is_empty_v<TLambdaDecay>,
			"MTF role setup-op lambda must be captureless");
		static_assert(std::is_invocable_r_v<bool, TLambdaDecay, UWorld*, std::decay_t<TCallArgs>...>,
			"MTF role setup-op lambda signature must be bool(UWorld*, args...)");
		static_assert((UE::MTF::TIsMTFWireSafeDecayed<TCallArgs>::Value && ...),
			"MTF role setup-op arg is not wire-safe; see MTFWireSafety.h");

		using TServerReg = ::TAutoRegisteredServerOp<OpHash, TLambdaDecay, DebugSource>;
		using TClientReg = ::TAutoRegisteredClientOp<OpHash, TLambdaDecay, DebugSource>;
		(void)&TServerReg::bRegistered;
		(void)&TClientReg::bRegistered;

		FMTFRoleSetupOp Op;
		Op.OpHash = static_cast<int64>(OpHash);
		Op.bServerSide = bServerSide;
		UE::MTF::Private::MarshalArgs(Op.MarshalledArgs, Forward<TCallArgs>(Args)...);

		return Op;
	}
}

// Backend owns lifecycle only - roles hold their own state and implement their own ops.
// FGCObject base lets backends hold staged TObjectPtr<UMTFServerRole/Client> across the
// async-init window before TryFinalize hands them off to the Env's UPROPERTY.
class IMTFBackendState : public FGCObject
{
public:
	virtual ~IMTFBackendState() = default;

	virtual bool TickUntilLambda(FStringView WaitLabel, TFunctionRef<bool()> Predicate, double TimeoutSeconds) = 0;

	// One-line detail on whatever this backend is currently blocked on; empty means nothing to report.
	virtual FString GetLiveStatusText() const { return FString(); }

	virtual bool AreWorkerCompanionsPending() const { return false; }

	// 1.0 for in-process; backends with IPC override.
	virtual double GetCostMultiplier() const = 0;

	// Returns true only when setup completed successfully; on success populates the outs.
	// Drives the Pending -> Failed timeout transition when called, so call before IsInitFailed.
	virtual bool TryFinalize(TObjectPtr<UMTFServerRole>& OutServer, TArray<TObjectPtr<UMTFClientRole>>& OutClients) = 0;

	virtual bool IsInitFailed() const = 0;

	// Empty unless IsInitFailed() is true.
	virtual FString GetInitFailureReason() const { return FString(); }

	// True when the backend cannot honor the suite's required content (e.g. a cooked worker lacking the map); the suite skips rather than fails.
	virtual bool IsInitSkipped() const { return false; }

	// Empty unless IsInitSkipped() is true.
	virtual FString GetInitSkipReason() const { return FString(); }

	// Returns true if the backend accepts the env-reserved slot at ReservedIdx. False = backend cannot honor the request. Default = unsupported.
	virtual bool RequestAdditionalClient(int32 ReservedIdx) { return false; }

	// Pre-connect setup op (and symmetric cleanup) shipped to the worker. Default = unsupported.
	virtual bool RequestAdditionalClient(int32 ReservedIdx, const FMTFRoleSetupOp& InInitOp, const FMTFRoleSetupOp& InCleanupOp)
	{
		if (InInitOp.IsSet() || InCleanupOp.IsSet())
		{
			UE_LOGF(LogModularTest, Error, "IMTFBackendState::RequestAdditionalClient: setup ops supplied but this backend does not implement the InitOp/CleanupOp overload");
			return false;
		}

		return RequestAdditionalClient(ReservedIdx);
	}

	// Returns true and writes the new role into OutClient when the late-join client is fully connected; false until then. Default = unsupported.
	virtual bool TryFinalizeAdditionalClient(int32 Index, TObjectPtr<UMTFClientRole>& OutClient) { return false; }

	// Backend-side counterpart to Env::AbandonAdditionalClientSlot.
	virtual void AbandonAdditionalClient(int32 ReservedIdx) {}

	// True once the pending late-join at Index has terminally failed (connection rejected/closed or setup timeout). Writes a human-readable reason. Survives the backend's internal abandon so the waiter can report it.
	virtual bool IsAdditionalClientFailed(int32 Index, FString& OutReason) const { return false; }

	// Per-It state hook. Backends override to clear transient state from the previous It (e.g. a pending late-join request whose poll loop didn't run to completion).
	virtual void ResetPerTestState() {}

	// Test-start hook. Backends override to retire setup-scoped state so it cannot fire inside a test body (e.g. a connect-failure watch armed during suite setup).
	virtual void NotifyTestStarting() {}

	// Returns true once the backend's async shutdown work has finished. Default = instant complete for backends with no async shutdown.
	virtual bool IsShutdownComplete() const { return true; }

	// Running count of suite boundaries this backend's pool elided under -MTF.SharedEnvBoundaries; self-test observable. Backends without boundary elision report 0.
	virtual int32 GetSharedEnvElisionCount() const { return 0; }
};

class FMTFEnvBuilder;
class UE2EModularTestSuite;

class FMTFRoleSpec
{
	friend class FMTFEnvBuilder;

public:
	MODULARTESTFRAMEWORK_API FMTFRoleSpec& WithMap(const FString& InMap);

	// Server-only. Null falls back to AGameModeBase.
	MODULARTESTFRAMEWORK_API FMTFRoleSpec& WithGameMode(TSubclassOf<AGameModeBase> InGameModeClass);

	MODULARTESTFRAMEWORK_API FMTFRoleSpec& WithCVar(const FString& Name, const FString& Value);

	// An external system (not MTF) owns this worker's session. A server role's session must still host a listening net driver, or init never reaches Ready.
	MODULARTESTFRAMEWORK_API FMTFRoleSpec& WithExternalSession();

	// Keep the platform online stack up in the worker; suppresses the default -nomcp.
	MODULARTESTFRAMEWORK_API FMTFRoleSpec& WithOnlineServices();

	// Spawn this role's worker with a real RHI drawing off-screen, but only where the controller has one itself. Required for anything that reads the viewport.
	MODULARTESTFRAMEWORK_API FMTFRoleSpec& WithRendering();

	// Spawn this role from a standalone binary instead of the controller's own executable. BaseDir is optional staged content for it to mount.
	MODULARTESTFRAMEWORK_API FMTFRoleSpec& WithWorkerExecutable(const FString& ExePath, const FString& BaseDir = FString());

	// InitOp must be idempotent against partial prior cleanup (next-It re-Configure on a dirty slot dispatches Init even if the prior CleanupOp failed).
	template <uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
	FMTFRoleSpec& WithSetup(TMTFOpSite<OpHash, DebugSource>, TLambda&& Lambda, TCallArgs&&... Args);

	template <
		uint64 InitHash, auto InitDebugSource, typename TInitLambda,
		uint64 CleanupHash, auto CleanupDebugSource, typename TCleanupLambda,
		typename... TInitArgs>
	FMTFRoleSpec& WithSetupAndTeardown(
		TMTFOpSite<InitHash, InitDebugSource>, TInitLambda&& InitLambda,
		TMTFOpSite<CleanupHash, CleanupDebugSource>, TCleanupLambda&& CleanupLambda,
		TInitArgs&&... InitArgs);

	bool IsServer() const { return bIsServer; }
	FName GetRoleName() const { return RoleName; }
	const FString& GetInitialMap() const { return InitialMap; }
	TSubclassOf<AGameModeBase> GetGameMode() const { return GameModeClass; }
	const TMap<FString, FString>& GetCVarOverrides() const { return CVarOverrides; }
	const FMTFRoleSetupOp& GetInitOp() const { return InitOp; }
	const FMTFRoleSetupOp& GetCleanupOp() const { return CleanupOp; }
	EMTFSessionAuthority GetSessionAuthority() const { return SessionAuthority; }
	bool UsesOnlineServices() const { return bOnlineServices; }
	bool UsesRendering() const { return bRendering; }
	const FString& GetWorkerExecutable() const { return WorkerExecutable; }
	const FString& GetWorkerBaseDir() const { return WorkerBaseDir; }

private:
	FString InitialMap;
	FName RoleName;
	bool bIsServer = false;
	EMTFSessionAuthority SessionAuthority = EMTFSessionAuthority::Framework;
	bool bOnlineServices = false;
	bool bRendering = false;
	FString WorkerExecutable;
	FString WorkerBaseDir;
	TSubclassOf<AGameModeBase> GameModeClass;
	TMap<FString, FString> CVarOverrides;
	FMTFRoleSetupOp InitOp;
	FMTFRoleSetupOp CleanupOp;
};

class FMTFEnvBuilder
{
public:
	MODULARTESTFRAMEWORK_API FMTFRoleSpec& RequireServer();
	// Adds one client. Returns the spec for WithMap-style chaining.
	MODULARTESTFRAMEWORK_API FMTFRoleSpec& RequireClient();
	// Adds N clients with default config. Returns void: each client gets the same default
	// because chaining .WithMap on a returned ref would only configure the last of N.
	MODULARTESTFRAMEWORK_API void RequireClients(int32 Count);

	// Tops the client count up to Count; never removes a client the suite already declared.
	MODULARTESTFRAMEWORK_API void RequireClientsAtLeast(int32 Count);

	// Marks one client rendering by client index, not role index. An index with no client is ignored.
	MODULARTESTFRAMEWORK_API void RequireClientRendering(int32 ClientIndex);

	// Fills the server's initial map when it has none. Server-only because only the server's map travels the pool; a client map just costs a wasted boot load.
	MODULARTESTFRAMEWORK_API void RequireServerMapWhereUnset(const FString& Map);

	// Fills the server's game mode when it has none. Ignores an abstract class rather than asserting, because this carries script input.
	MODULARTESTFRAMEWORK_API void RequireServerGameModeWhereUnset(TSubclassOf<AGameModeBase> GameModeClass);

	// Suite setup fails fast when the runner-resolved backend differs.
	MODULARTESTFRAMEWORK_API FMTFEnvBuilder& RequireBackend(EMTFBackend Backend);

	// Test-only injection point so fake roles can intercept the wire path.
	MODULARTESTFRAMEWORK_API FMTFEnvBuilder& WithServerRoleClass(TSubclassOf<UMTFServerRole> InClass);
	MODULARTESTFRAMEWORK_API FMTFEnvBuilder& WithClientRoleClass(TSubclassOf<UMTFClientRole> InClass);

	MODULARTESTFRAMEWORK_API const TArray<FMTFRoleSpec>& GetRoles() const;
	TOptional<EMTFBackend> GetRequiredBackend() const { return RequiredBackend; }
	TSubclassOf<UMTFServerRole> GetServerRoleClass() const { return ServerRoleClass; }
	TSubclassOf<UMTFClientRole> GetClientRoleClass() const { return ClientRoleClass; }

private:
	TArray<FMTFRoleSpec> Roles;
	int32 ClientCount = 0;
	TOptional<EMTFBackend> RequiredBackend;
	TSubclassOf<UMTFServerRole> ServerRoleClass;
	TSubclassOf<UMTFClientRole> ClientRoleClass;
};

DECLARE_MULTICAST_DELEGATE(FMTFOnPostWorldsTicked);

UCLASS(MinimalAPI)
class UMTFEnv : public UObject
{
	GENERATED_BODY()

	friend class UE2EModularTestSuite;
	friend struct FMTFDeadlineScope;

public:
	// Fires after each TickAllStagedWorlds in the InProcess backend. UE2EModularTestSuite::SetupTestSuite binds the suite's OnPostWorldsTicked virtual; subclasses override to drive per-tick side effects.
	FMTFOnPostWorldsTicked OnPostWorldsTicked;

public:
	// Resolves -MTF.Backend= (deprecated alias: -Env.Mode=); defaults to InProcess when absent. Discovery-time callers (e.g. ShouldRunByDefault)
	// use this before any UMTFEnv instance exists. Single source of truth for the cmdline parse.
	static MODULARTESTFRAMEWORK_API EMTFBackend GetRequestedBackend();

	// Game-thread-only runtime override for the requested backend; unset = use the cmdline value.
	static MODULARTESTFRAMEWORK_API void SetRequestedBackendOverride(TOptional<EMTFBackend> Override);

	static MODULARTESTFRAMEWORK_API void SetActiveContentDefaults(
		TOptional<FSoftObjectPath> Map,
		TOptional<FSoftClassPath> GameMode);

	static MODULARTESTFRAMEWORK_API void ClearActiveContentDefaults();

	static MODULARTESTFRAMEWORK_API FMTFContentDefaults GetActiveContentDefaults();

	static MODULARTESTFRAMEWORK_API const FMTFCmdlineDefaults& GetCmdlineDefaults();

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API EMTFBackend GetBackend() const;

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API UMTFServerRole* GetServer() const;

	MODULARTESTFRAMEWORK_API const FMTFResolvedRoleConfig& GetResolvedRoleConfig(int32 RoleIndex) const;

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API UMTFServerRole* GetServerAt(int32 Idx) const;

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API int32 GetServerCount() const;

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API UMTFClientRole* GetClient(int32 Idx) const;

	// Includes slots reserved by RequestAdditionalClient that have not yet finalized; GetClient returns nullptr at those slots until IsAdditionalClientReady flips true.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API int32 GetClientCount() const;

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E", meta = (DeterminesOutputType = "HandlerClass"))
	MODULARTESTFRAMEWORK_API UMTFEditorOpHandler* GetEditorOpsByClass(TSubclassOf<UMTFEditorOpHandler> HandlerClass);

	template <typename THandler>
	THandler* GetEditorOps()
	{
		return Cast<THandler>(GetEditorOpsByClass(THandler::StaticClass()));
	}

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API void ClearEditorHandlers();

	// Triggers a mid-test client connect. Returns reserved index, or INDEX_NONE on failure or when called before backend finalize stamps the baseline roster. GetClient returns nullptr at the slot until IsAdditionalClientReady flips true.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API int32 RequestAdditionalClient();

	// Set by the suite from its GetAdditionalClientPrewarmCount so RequestAdditionalClient can warn when a test out-claims it.
	MODULARTESTFRAMEWORK_API void SetDeclaredAdditionalClientPrewarm(int32 Count);

	// Op-taking overloads share the contract above, including the INDEX_NONE return before backend finalize stamps the baseline roster.
	template <
		uint64 InitHash, auto InitDebugSource, typename TInitLambda,
		uint64 CleanupHash, auto CleanupDebugSource, typename TCleanupLambda,
		typename... TInitArgs>
	int32 RequestAdditionalClient(
		TMTFOpSite<InitHash, InitDebugSource>, TInitLambda&& InitLambda,
		TMTFOpSite<CleanupHash, CleanupDebugSource>, TCleanupLambda&& CleanupLambda,
		TInitArgs&&... InitArgs);

	template <uint64 InitHash, auto InitDebugSource, typename TInitLambda, typename... TInitArgs>
	int32 RequestAdditionalClient(TMTFOpSite<InitHash, InitDebugSource>, TInitLambda&& InitLambda, TInitArgs&&... InitArgs);

	// True once the late-join client at Idx has fully connected; polling this is what drives the finalize hand-off. Stable after first true until the slot is abandoned.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API bool IsAdditionalClientReady(int32 Idx);

	// Blocks until the late-join client at Idx is fully connected. Default budget covers MP cold-spawn (OverallCeilingSeconds, scaled by the backend cost); the wait is provisioning, so it is neither clamped by nor charged against the per-test deadline. A false return means the late-join did not complete; a reservation this wait still owned has been released.
	MODULARTESTFRAMEWORK_API bool WaitForAdditionalClientReady(int32 Idx, FMTFWaitOptions Opts = {});

	// Releases the reservation at Idx; the slot is reusable by RequestAdditionalClient.
	MODULARTESTFRAMEWORK_API void AbandonAdditionalClientSlot(int32 Idx);

	MODULARTESTFRAMEWORK_API bool TickUntil(FStringView WaitLabel, TFunctionRef<bool()> Predicate, FMTFWaitOptions Opts = {});

	MODULARTESTFRAMEWORK_API bool WaitForReplication(UMTFClientRole* Client, FMTFObjectHandle Handle, FMTFWaitOptions Opts = {});

	MODULARTESTFRAMEWORK_API bool WaitForUnreplication(UMTFClientRole* Client, FMTFObjectHandle Handle, FMTFWaitOptions Opts = {});

	// Side-effect: Handle is overwritten each tick with a fresh server-side refresh; on any negative result (timeout, shutdown bail, backend-init failure) the caller's handle is restored to the value passed in.
	MODULARTESTFRAMEWORK_API bool WaitForReplicationBindAware(UMTFServerRole* InServer, UMTFClientRole* Client, FMTFObjectHandle& Handle, FMTFWaitOptions Opts = {});

	// Lambda may run many times on the worker; keep it idempotent. On timeout the in-flight dispatch is abandoned and fulfills harmlessly (bounded by WireSession::Stop's drain). BP/Verse/Python parity tracked: see TickUntilByName follow-up.
	template <typename TRole, uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
	bool TickUntilInline(TRole* Role, TMTFOpSite<OpHash, DebugSource> Site, TLambda&& Lambda, TCallArgs&&... Args)
	{
		return TickUntilInline(FMTFWaitOptions{}, Role, Site, Forward<TLambda>(Lambda), Forward<TCallArgs>(Args)...);
	}

	template <typename TRole, uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
	bool TickUntilInline(FMTFWaitOptions Opts, TRole* Role, TMTFOpSite<OpHash, DebugSource> /*Site*/, TLambda&& Lambda, TCallArgs&&... Args)
	{
		using TLambdaDecay = std::decay_t<TLambda>;
		using TResult = std::invoke_result_t<TLambdaDecay, UWorld*, std::decay_t<TCallArgs>...>;

		static_assert(std::is_base_of_v<UMTFServerRole, TRole> || std::is_base_of_v<UMTFClientRole, TRole>,
			"TickUntilInline Role must derive from UMTFServerRole or UMTFClientRole");
		static_assert(std::is_same_v<TResult, bool>,
			"TickUntilInline lambda must return bool");
		static_assert(std::is_empty_v<TLambdaDecay>,
			"TickUntilInline lambda must be captureless");

		if (Role == nullptr)
		{
			return false;
		}

		// The op name carried by the MTF_OP site doubles as the human wait label.
		const FString OpCallSite(ANSI_TO_TCHAR(DebugSource.Data));

		TTuple<std::decay_t<TCallArgs>...> ArgsTuple{Forward<TCallArgs>(Args)...};
		TLambdaDecay LambdaCopy{Forward<TLambda>(Lambda)};

		auto Dispatch = [Role, &ArgsTuple, &LambdaCopy]() -> TFuture<FMTFOpReplyResult>
		{
			return ArgsTuple.ApplyAfter([Role, &LambdaCopy](const auto&... Inner) -> TFuture<FMTFOpReplyResult>
			{
				return Role->template RunInlineAsync<OpHash, DebugSource>(TMTFOpSite<OpHash, DebugSource>{}, LambdaCopy, Inner...);
			});
		};

		TFuture<FMTFOpReplyResult> Inflight = Dispatch();
		FString UnmarshalFailure;
		FString WorkerDeathReason;
		TArray<FMTFRemoteFailure> LastTickFailures;

		const bool bSatisfied = TickUntil(OpCallSite, [&Inflight, &Dispatch, &UnmarshalFailure, &WorkerDeathReason, &LastTickFailures]() -> bool
		{
			if (!Inflight.IsReady())
			{
				return false;
			}

			FMTFOpReplyResult Reply = Inflight.Get();
			LastTickFailures = MoveTemp(Reply.Failures);

			// Retry-on-error keeps the poll alive across early-startup wire races; outer TickUntil bounds the loop, but a torn-down WireSession will spam Warning at tick rate until the outer deadline.
			if (!Reply.bSucceeded)
			{
				if (Reply.bWorkerConfirmedDead)
				{
					// A confirmed-dead worker can never answer; retrying would just spin against a rejected address.
					WorkerDeathReason = Reply.ErrorText;
					UE_LOGF(LogModularTest, Error, "TickUntilInline: worker confirmed dead (fail-fast, no retry): %ls", *Reply.ErrorText);
					return true;
				}

				UE_LOGF(LogModularTest, Warning, "TickUntilInline: dispatch reported failure: %ls", *Reply.ErrorText);
				Inflight = Dispatch();
				return false;
			}

			bool bValue = false;
			FString UnmarshalError;
			if (!UE::MTF::Private::UnmarshalValue(Reply.MarshalledReturn, bValue, UnmarshalError))
			{
				// Op shape is deterministic across re-dispatches; retrying would burn the outer deadline producing identical spam. Sticky-store the error and force TickUntil exit; the caller checks UnmarshalFailure and returns false.
				UnmarshalFailure = UnmarshalError;
				UE_LOGF(LogModularTest, Error, "TickUntilInline: unmarshal failed (fail-fast, no retry): %ls", *UnmarshalError);
				return true;
			}

			if (bValue)
			{
				return true;
			}

			// Reassignment is structurally safe (shared state is refcounted); the IsReady+Get above ensure we don't drop the prior dispatch's result on the floor.
			Inflight = Dispatch();
			return false;
		}, Opts);

		ReportRemoteFailures(LastTickFailures, OpCallSite);

		return bSatisfied && UnmarshalFailure.IsEmpty() && WorkerDeathReason.IsEmpty();
	}

	// BP/Verse/Python companion to TickUntilInline: polls a named server/client op (returning FMTFBoolResult) until bValue=true or TickUntil times out. Role is UObject* because UMTFServerRole / UMTFClientRole share no UClass base; the cpp casts to the right side.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API bool TickUntilByName(const FString& WaitLabel, UObject* Role, FName OpName, const TArray<FInstancedStruct>& Args);

	MODULARTESTFRAMEWORK_API bool TickUntilByName(const FString& WaitLabel, UObject* Role, FName OpName, const TArray<FInstancedStruct>& Args, FMTFWaitOptions Opts);

	MODULARTESTFRAMEWORK_API void ReportRemoteFailures(const TArray<FMTFRemoteFailure>& Failures, const FString& OpCallSite);

	// Forces N ticks even when a predicate would exit earlier; for async work with no clean predicate signal. Returns false on outer-timeout.
	MODULARTESTFRAMEWORK_API bool TickAll(int32 NumTicks, FMTFWaitOptions Opts = {});

	// Convenience: wait until Server->IsReady() and every Client->IsConnected().
	MODULARTESTFRAMEWORK_API bool TickUntilRolesReady(FMTFWaitOptions Opts = {});

	// Done.Execute() is thread-safe and a silent no-op after RunUntilDone returns (weak-pin).
	MODULARTESTFRAMEWORK_API bool RunUntilDone(FStringView WaitLabel, TFunctionRef<void(const FMTFDone&)> InKick, FMTFWaitOptions Opts = {});

	// MakeLatentCommand wraps with TStartTimePrimer; plain MakeShared<TCmd> is a deliberate compile error. Update() must complete synchronously.
	template <typename TCmd>
	bool RunLatentCommand(FStringView WaitLabel, TSharedRef<UE::MTF::TStartTimePrimer<TCmd>> Cmd, FMTFWaitOptions Opts = {})
	{
		return TickUntil(WaitLabel, [Cmd]() -> bool { return Cmd->Update(); }, Opts);
	}

	// Author-queryable: did the backend fail to come up? Server/Clients are only valid when false.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API bool IsBackendInitFailed() const;

	// Backend-supplied reason string when IsBackendInitFailed() is true; empty otherwise.
	// Useful for surfacing actionable failures (handshake reject, worker crash) to test logs.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API FString GetBackendInitFailureReason() const;

	// Author-queryable: did the backend skip the suite because required content is unavailable (e.g. a cooked worker lacking the map)?
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API bool IsBackendInitSkipped() const;

	// Backend-supplied reason string when IsBackendInitSkipped() is true; empty otherwise.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API FString GetBackendInitSkipReason() const;

	// Forwards to the active backend; empty when no backend is bound or the backend has nothing to report.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API FString GetLiveStatusText() const;

	MODULARTESTFRAMEWORK_API bool AreWorkerCompanionsPending() const;

	// Called by ModularTestRunner before/after each test body. Non-positive or non-finite TotalSeconds = unstamped (no per-test deadline).
	MODULARTESTFRAMEWORK_API void StartTest(double TotalSeconds);
	MODULARTESTFRAMEWORK_API void EndTest();

	MODULARTESTFRAMEWORK_API const FMTFDeadline& Deadline() const;
	MODULARTESTFRAMEWORK_API const FMTFTimeoutFailure& LastTimeoutFailure() const;

	// Forwards to the active backend; 1.0 when no backend is bound (op dispatch shouldn't run that early, but the guard is cheap).
	MODULARTESTFRAMEWORK_API double GetBackendCostMultiplier() const;

	// Forwards to the active backend; 0 when no backend is bound or the backend has no boundary elision.
	MODULARTESTFRAMEWORK_API int32 GetSharedEnvBoundaryElisionCount() const;

	// Records a failure on this env, copies the FStringView to FString, auto-emits UE_LOGF Error.
	MODULARTESTFRAMEWORK_API void PopulateAndLogTimeout(FName Stage, FStringView WaitLabel, double ElapsedSeconds, double EffectiveBudget, FStringView InFlightContext, FName StageThatExhaustedBudget);

protected:
	// Suite-owned lifecycle.
	MODULARTESTFRAMEWORK_API void InitBackend(FMTFEnvBuilder& Builder);
	MODULARTESTFRAMEWORK_API void ShutdownBackend();
	MODULARTESTFRAMEWORK_API bool IsInitBackendComplete();
	MODULARTESTFRAMEWORK_API bool IsShutdownBackendComplete() const;

private:
	UPROPERTY()
	EMTFBackend Backend = EMTFBackend::Unknown;

	TUniquePtr<IMTFBackendState> BackendState;

	// True when the backend factory returned nullptr (separate from a backend reporting
	// runtime failure via IsInitFailed after it was created).
	bool bBackendCreateFailed = false;

	UPROPERTY()
	TObjectPtr<UMTFServerRole> Server;

	UPROPERTY()
	TArray<TObjectPtr<UMTFClientRole>> Clients;

	// INDEX_NONE before the first successful TryFinalize; otherwise the suite's declared baseline width.
	int32 BaselineClientCount = INDEX_NONE;

	// The suite's declared GetAdditionalClientPrewarmCount; a claim beyond it warns that the declaration under-counts.
	int32 DeclaredAdditionalClientPrewarm = 0;

	MODULARTESTFRAMEWORK_API int32 ClaimAdditionalClientSlot(bool& bOutGrew);
	MODULARTESTFRAMEWORK_API void FinalizeAdditionalClientSlot(int32 NewIdx, bool bGrew);
	void WarnIfAdditionalClientDrift(int32 NewIdx) const;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UClass>, TObjectPtr<UMTFEditorOpHandler>> EditorHandlerInstances;

	UPROPERTY()
	TArray<FMTFResolvedRoleConfig> ResolvedRoleConfigs;

	TSet<int32> PendingAdditionalClientIndices;

	FMTFDeadline TestDeadline;
	FMTFTimeoutFailure LastTimeout;
};

template <uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
FMTFRoleSpec& FMTFRoleSpec::WithSetup(TMTFOpSite<OpHash, DebugSource>, TLambda&& /*Lambda*/, TCallArgs&&... Args)
{
	InitOp = UE::MTF::Private::MakeRoleSetupOp<OpHash, DebugSource, TLambda, TCallArgs...>(bIsServer, Forward<TCallArgs>(Args)...);
	return *this;
}

template <
	uint64 InitHash, auto InitDebugSource, typename TInitLambda,
	uint64 CleanupHash, auto CleanupDebugSource, typename TCleanupLambda,
	typename... TInitArgs>
FMTFRoleSpec& FMTFRoleSpec::WithSetupAndTeardown(
	TMTFOpSite<InitHash, InitDebugSource> InitSite, TInitLambda&& InitLambda,
	TMTFOpSite<CleanupHash, CleanupDebugSource>, TCleanupLambda&& /*CleanupLambda*/,
	TInitArgs&&... InitArgs)
{
	WithSetup(InitSite, Forward<TInitLambda>(InitLambda), Forward<TInitArgs>(InitArgs)...);

	CleanupOp = UE::MTF::Private::MakeRoleSetupOp<CleanupHash, CleanupDebugSource, TCleanupLambda>(bIsServer);
	return *this;
}

template <
	uint64 InitHash, auto InitDebugSource, typename TInitLambda,
	uint64 CleanupHash, auto CleanupDebugSource, typename TCleanupLambda,
	typename... TInitArgs>
int32 UMTFEnv::RequestAdditionalClient(
	TMTFOpSite<InitHash, InitDebugSource>, TInitLambda&& /*InitLambda*/,
	TMTFOpSite<CleanupHash, CleanupDebugSource>, TCleanupLambda&& /*CleanupLambda*/,
	TInitArgs&&... InitArgs)
{
	if (!BackendState.IsValid())
	{
		return INDEX_NONE;
	}

	const FMTFRoleSetupOp Init = UE::MTF::Private::MakeRoleSetupOp<InitHash, InitDebugSource, TInitLambda, TInitArgs...>(false, Forward<TInitArgs>(InitArgs)...);
	const FMTFRoleSetupOp Cleanup = UE::MTF::Private::MakeRoleSetupOp<CleanupHash, CleanupDebugSource, TCleanupLambda>(false);

	bool bGrew = false;
	const int32 NewIdx = ClaimAdditionalClientSlot(bGrew);
	if (NewIdx == INDEX_NONE)
	{
		return INDEX_NONE;
	}

	if (!BackendState->RequestAdditionalClient(NewIdx, Init, Cleanup))
	{
		return INDEX_NONE;
	}

	FinalizeAdditionalClientSlot(NewIdx, bGrew);
	return NewIdx;
}

template <uint64 InitHash, auto InitDebugSource, typename TInitLambda, typename... TInitArgs>
int32 UMTFEnv::RequestAdditionalClient(TMTFOpSite<InitHash, InitDebugSource>, TInitLambda&& /*InitLambda*/, TInitArgs&&... InitArgs)
{
	using TInitDecay = std::decay_t<TInitLambda>;

	static_assert(std::is_empty_v<TInitDecay>,
		"UMTFEnv::RequestAdditionalClient init lambda must be captureless");
	static_assert((UE::MTF::TIsMTFWireSafeDecayed<TInitArgs>::Value && ...),
		"UMTFEnv::RequestAdditionalClient init arg is not wire-safe; see MTFWireSafety.h");

	using TInitClientReg = ::TAutoRegisteredClientOp<InitHash, TInitDecay, InitDebugSource>;
	(void)&TInitClientReg::bRegistered;

	if (!BackendState.IsValid())
	{
		return INDEX_NONE;
	}

	FMTFRoleSetupOp Init;
	Init.OpHash = static_cast<int64>(InitHash);
	Init.bServerSide = false;
	UE::MTF::Private::MarshalArgs(Init.MarshalledArgs, Forward<TInitArgs>(InitArgs)...);

	const FMTFRoleSetupOp EmptyCleanup;

	bool bGrew = false;
	const int32 NewIdx = ClaimAdditionalClientSlot(bGrew);
	if (NewIdx == INDEX_NONE)
	{
		return INDEX_NONE;
	}

	if (!BackendState->RequestAdditionalClient(NewIdx, Init, EmptyCleanup))
	{
		return INDEX_NONE;
	}

	FinalizeAdditionalClientSlot(NewIdx, bGrew);
	return NewIdx;
}
