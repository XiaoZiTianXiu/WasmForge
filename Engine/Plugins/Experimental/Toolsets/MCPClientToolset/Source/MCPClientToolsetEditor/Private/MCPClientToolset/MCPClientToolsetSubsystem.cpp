// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MCPClientToolset/MCPClientToolsetSubsystem.h"

#include "MCPClientToolset/MCPClientToolset.h"
#include "MCPClientToolset/MCPToolsetSettings.h"
#include "MCPClientToolset/MCPClientToolsetLog.h"
#include "Subsystems/SubsystemCollection.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/ToolsetRegistrySubsystem.h"

bool UMCPClientToolsetSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// MCP-client connections for editor tooling; not used in commandlets.
	return !IsRunningCommandlet() && Super::ShouldCreateSubsystem(Outer);
}

void UMCPClientToolsetSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Ensure ToolsetRegistrySubsystem is initialized before we try to register into it.
	Collection.InitializeDependency<UToolsetRegistrySubsystem>();

	const UMCPToolsetSettings* Settings = GetDefault<UMCPToolsetSettings>();
	if (!Settings)
	{
		return;
	}

	// De-duplicate by Name (first one wins, matching ComputeRefreshActions' AlreadyRegistering guard
	// for not-yet-tracked names) - two enabled entries sharing a Name would otherwise race to
	// register under it, and the loser retries forever since RegisterToolset's name collision never
	// resolves on its own.
	TMap<FString, const FMCPServerConfig*> ByName;
	for (const FMCPServerConfig& ServerConfig : Settings->MCPServers)
	{
		if (!ServerConfig.bEnabled || ServerConfig.Name.IsEmpty() || !ServerConfig.HasEndpoint())
		{
			continue;
		}

		if (!ByName.Contains(ServerConfig.Name))
		{
			ByName.Add(ServerConfig.Name, &ServerConfig);
		}
	}

	for (const TPair<FString, const FMCPServerConfig*>& Pair : ByName)
	{
		TryConnectToolset(*Pair.Value);
	}
}

void UMCPClientToolsetSubsystem::TryConnectToolset(const FMCPServerConfig& ServerConfig, bool bIsManualAttempt)
{
	using FMCPConfig = UE::ToolsetRegistry::FMCPClientToolset::FConfig;
	FMCPConfig MCPConfig;
	MCPConfig.Name            = ServerConfig.Name;
	MCPConfig.Description     = ServerConfig.Description;
	MCPConfig.ServerUrl       = ServerConfig.ServerUrl;
	MCPConfig.ApiKey          = ServerConfig.ApiKey;
	MCPConfig.ExePath         = ServerConfig.ExePath;
	MCPConfig.Args            = ServerConfig.Args;
	switch (ServerConfig.Transport)
	{
	case EMCPTransport::Stdio:          MCPConfig.Transport = FMCPConfig::ETransport::Stdio;          break;
	case EMCPTransport::StreamableHTTP: MCPConfig.Transport = FMCPConfig::ETransport::StreamableHTTP; break;
	default:                            MCPConfig.Transport = FMCPConfig::ETransport::SSE;            break;
	}
	// OAuth is an auth choice orthogonal to transport, but only the HTTP transports run the OAuth flow.
	MCPConfig.bOAuth          = (ServerConfig.Transport != EMCPTransport::Stdio && ServerConfig.Auth == EMCPAuth::OAuth2);
	MCPConfig.OAuthClientId   = ServerConfig.OAuthClientId;
	MCPConfig.OAuthScope      = ServerConfig.OAuthScope;
	MCPConfig.OAuthCallbackPort = ServerConfig.OAuthCallbackPort;

	TWeakObjectPtr<UMCPClientToolsetSubsystem> WeakThis(this);
	MCPConfig.OnReconnectRequested = [WeakThis, Name = ServerConfig.Name]
	{
		UMCPClientToolsetSubsystem* StrongThis = WeakThis.Get();
		if (!StrongThis)
		{
			UE_LOGF(LogMCPClientToolset, Warning,
				"MCPClientToolset: '%ls' reconnect requested but the subsystem no longer exists - nothing happened",
				*Name);
			return;
		}
		StrongThis->ForceReconnect(Name);
	};
	MCPConfig.OnMidSessionSchemaRefreshed = [WeakThis, Name = ServerConfig.Name](bool bWentToZero)
	{
		if (UMCPClientToolsetSubsystem* StrongThis = WeakThis.Get())
		{
			if (bWentToZero)
			{
				StrongThis->TreatAsConnectionFailure(Name);
			}
			else
			{
				StrongThis->ReapplyToolsetSchema(Name);
			}
		}
	};

	const uint64 Generation = NextGeneration;
	FConnectionState& State = Connections.FindOrAdd(ServerConfig.Name);
	State.Generation = Generation;
	State.Config     = ServerConfig; // refresh old side; see FConnectionState::Config

	UE::ToolsetRegistry::FMCPClientToolset::Create(MCPConfig)
		.Next([WeakThis, ServerConfig, Generation, bIsManualAttempt](TValueOrError<TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>, FString> Result)
		{
			UMCPClientToolsetSubsystem* StrongThis = WeakThis.Get();
			if (!StrongThis)
			{
				return;
			}

			FConnectionState* ConnState = StrongThis->Connections.Find(ServerConfig.Name);
			if (!ConnState || ConnState->Generation != Generation)
			{
				return;
			}

			if (Result.HasError())
			{
				// Count this failure before scheduling so the backoff grows across attempts;
				// ScheduleRetry derives and logs the actual delay from the updated count. Every
				// connection failure schedules a retry, since a one-off OAuth hiccup (closed
				// browser tab, slow login, transient network blip) shouldn't permanently drop
				// the connection.
				++ConnState->ConsecutiveFailures;

				// Warning on the first failure and again the moment backoff saturates, so a
				// persistently broken config (bad URL, bad ExePath) is visible at default
				// verbosity instead of retrying forever in total silence; Verbose for the
				// repeats in between so a long-lived retry loop doesn't spam the log every cycle.
				const bool bJustSaturated =
					NextRetryDelay(ServerConfig.RetryBackoffBaseSeconds, ConnState->ConsecutiveFailures) >= MaxRetryBackoffSeconds &&
					NextRetryDelay(ServerConfig.RetryBackoffBaseSeconds, ConnState->ConsecutiveFailures - 1) < MaxRetryBackoffSeconds;
				if (ConnState->ConsecutiveFailures == 1 || bJustSaturated)
				{
					UE_LOGF(LogMCPClientToolset, Warning,
						"MCPClientToolset: '%ls' failed to connect (%ls) - retry #%d",
						*ServerConfig.Name, *Result.GetError(), ConnState->ConsecutiveFailures);
				}
				else
				{
					UE_LOGF(LogMCPClientToolset, Verbose,
						"MCPClientToolset: '%ls' not ready (%ls)",
						*ServerConfig.Name, *Result.GetError());
				}

				// OAuth completion needs a human; no amount of automatic retrying substitutes for
				// that, so cap how many times a failure is allowed to relaunch the browser tab
				// automatically before parking the connection for a manual reconnect instead (which
				// resets this count - see ForceReconnect). Non-OAuth failures are unaffected and
				// keep retrying indefinitely.
				//
				// Only counts a failure of an *automatic* attempt: a manually-initiated one
				// (bIsManualAttempt, set by ForceReconnect) doesn't consume this allowance itself,
				// so its failure can still schedule one automatic follow-up retry below instead of
				// the reset-to-0 count being immediately re-spent by the very attempt that reset it.
				const bool bIsOAuth = (ServerConfig.Transport != EMCPTransport::Stdio
					&& ServerConfig.Auth == EMCPAuth::OAuth2);
				if (bIsOAuth && !bIsManualAttempt)
				{
					++ConnState->AutomaticOAuthAttempts;
				}
				if (!ShouldScheduleRetryAfterFailure(bIsOAuth, ConnState->AutomaticOAuthAttempts))
				{
					UE_LOGF(LogMCPClientToolset, Warning,
						"MCPClientToolset: '%ls' automatic OAuth attempts exhausted (%d) - waiting "
						"for a manual reconnect instead of relaunching the browser again",
						*ServerConfig.Name, ConnState->AutomaticOAuthAttempts);
					return;
				}
				StrongThis->ScheduleRetry(ServerConfig);
				return;
			}

			TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset> Toolset = Result.GetValue();

			auto RegistryResult = UToolsetRegistrySubsystem::Get();
			if (RegistryResult.HasError())
			{
				// Same "always retry" policy as a Create() failure - this can plausibly be
				// transient (module load ordering, GEditor state at the instant Create() resolves),
				// not a reason to give up on this server permanently either.
				++ConnState->ConsecutiveFailures;
				UE_LOGF(LogMCPClientToolset, Warning,
					"MCPClientToolset: '%ls' could not register (toolset registry unavailable: %ls) - retry #%d",
					*Toolset->GetToolsetName(), *RegistryResult.GetError(), ConnState->ConsecutiveFailures);
				StrongThis->ScheduleRetry(ServerConfig);
				return;
			}

			if (!RegistryResult.GetValue()->ToolsetRegistry.RegisterToolset(Toolset))
			{
				// RegisterToolset already logged why (most likely a stale entry under this name is
				// still registered - e.g. left behind by a teardown that couldn't reach the registry;
				// see TreatAsConnectionFailure / UnregisterMCPServer). Don't adopt this Toolset or
				// report success while the registry keeps serving whatever it already has under this
				// name - treat it like any other connection failure and keep retrying instead.
				++ConnState->ConsecutiveFailures;
				UE_LOGF(LogMCPClientToolset, Warning,
					"MCPClientToolset: '%ls' connected but the registry rejected it - retry #%d",
					*Toolset->GetToolsetName(), ConnState->ConsecutiveFailures);
				StrongThis->ScheduleRetry(ServerConfig);
				return;
			}
			StrongThis->Toolsets.Add(Toolset);

			// Connected, so stop the reconnect ticker a prior failed attempt may have scheduled and
			// clear the backoff. The entry stays in the map (its Config is the refresh old side), so
			// only the ticker and failure count are torn down here.
			if (ConnState->RetryTicker.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(ConnState->RetryTicker);
				ConnState->RetryTicker.Reset();
			}
			ConnState->ConsecutiveFailures = 0;

			UE_LOGF(LogMCPClientToolset, Log,
				"MCPClientToolset: registered '%ls'", *Toolset->GetToolsetName());
		});
}

bool UMCPClientToolsetSubsystem::ShouldScheduleRetryAfterFailure(bool bIsOAuth, int32 AutomaticOAuthAttempts)
{
	return !bIsOAuth || AutomaticOAuthAttempts < MaxAutomaticOAuthAttempts;
}

float UMCPClientToolsetSubsystem::NextRetryDelay(float BaseInterval, int32 ConsecutiveFailures)
{
	const float Base = FMath::Max(MinRetryDelaySeconds, BaseInterval);
	// First retry (1 failure) uses the configured interval; each further consecutive failure doubles it.
	// Clamp the shift so 2^N can't overflow - 20 doublings already dwarf the backoff ceiling.
	const int32 Shift  = FMath::Clamp(ConsecutiveFailures - 1, 0, 20);
	const float Scaled = Base * static_cast<float>(1u << Shift);
	return FMath::Clamp(Scaled, Base, MaxRetryBackoffSeconds);
}

void UMCPClientToolsetSubsystem::ScheduleRetry(const FMCPServerConfig& ServerConfig)
{
	FConnectionState& State = Connections.FindOrAdd(ServerConfig.Name);
	if (State.RetryTicker.IsValid())
	{
		return;
	}

	// Re-read the live setting rather than trusting ServerConfig's possibly-long-stale captured
	// value, so editing RetryBackoffBaseSeconds while this connection is mid-retry-loop takes
	// effect on the very next scheduled retry instead of being silently inert. Unlike the
	// connection-identity fields (URL, auth, ...), a pure timing change doesn't warrant tearing
	// down and reconnecting a server that may currently be healthy, so this isn't part of
	// ComputeRefreshActions' bConnectionChanged diff.
	float BackoffBase = ServerConfig.RetryBackoffBaseSeconds;
	if (const UMCPToolsetSettings* Settings = GetDefault<UMCPToolsetSettings>())
	{
		if (const FMCPServerConfig* LiveConfig = Settings->MCPServers.FindByPredicate(
			[&ServerConfig](const FMCPServerConfig& Candidate) { return Candidate.Name == ServerConfig.Name; }))
		{
			BackoffBase = LiveConfig->RetryBackoffBaseSeconds;
		}
	}

	const float Delay = NextRetryDelay(BackoffBase, State.ConsecutiveFailures);
	UE_LOGF(LogMCPClientToolset, Verbose,
		"MCPClientToolset: '%ls' retry #%d in %.1fs",
		*ServerConfig.Name, State.ConsecutiveFailures, Delay);

	TWeakObjectPtr<UMCPClientToolsetSubsystem> WeakThis(this);

	State.RetryTicker = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([WeakThis, ServerConfig](float) -> bool
		{
			if (UMCPClientToolsetSubsystem* StrongThis = WeakThis.Get())
			{
				// One-shot: clear our own handle first so the next failure can re-arm with a longer
				// backoff (a still-valid handle would make ScheduleRetry early-out). TryConnectToolset
				// resolves asynchronously and re-schedules on its own failure.
				if (FConnectionState* S = StrongThis->Connections.Find(ServerConfig.Name))
				{
					S->RetryTicker.Reset();
				}
				StrongThis->TryConnectToolset(ServerConfig);
			}
			return false; // do not recur; the backoff re-arms explicitly on the next failure
		}), Delay);
}

void UMCPClientToolsetSubsystem::RegisterMCPServer(const FMCPServerConfig& Config)
{
	if (Config.Name.IsEmpty() || !Config.HasEndpoint())
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset: RegisterMCPServer ignored - Name empty, or no endpoint (ServerUrl for HTTP / ExePath for stdio)");
		return;
	}

	// Connections, not Toolsets: a name only reaches Toolsets once its connection succeeds, so a
	// still-connecting or still-retrying entry (which now lives indefinitely - see TryConnectToolset)
	// would otherwise pass this guard and race a second Create() under the same name.
	if (Connections.Contains(Config.Name))
	{
		UE_LOGF(LogMCPClientToolset, Error,
			"MCPClientToolset: RegisterMCPServer('%ls') refused a connection with that name is already registered",
			*Config.Name);
		return;
	}

	if (Config.bEnabled)
	{
		TryConnectToolset(Config);
	}
}

bool UMCPClientToolsetSubsystem::UnregisterMCPServer(const FString& Name)
{
	auto RegistryResult = UToolsetRegistrySubsystem::Get();

	// Set when a toolset is found under Name but the registry is unreachable to unregister it -
	// it's still registered there, so this Toolsets entry must stay tracked rather than be dropped.
	bool bStillRegistered = false;
	Toolsets.RemoveAll([&](const TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>& Toolset)
	{
		if (!Toolset.IsValid() || Toolset->GetToolsetName() != Name)
		{
			return false;
		}
		if (!RegistryResult.HasValue())
		{
			bStillRegistered = true;
			return false;
		}
		RegistryResult.GetValue()->ToolsetRegistry.UnregisterToolset(Toolset);
		return true;
	});

	if (bStillRegistered)
	{
		UE_LOGF(LogMCPClientToolset, Error,
			"MCPClientToolset: '%ls' could not be unregistered (toolset registry unavailable) - still registered under that name",
			*Name);
		return false;
	}

	if (FConnectionState* State = Connections.Find(Name))
	{
		++NextGeneration;
		if (State->RetryTicker.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(State->RetryTicker);
		}
		Connections.Remove(Name);
	}
	return true;
}

void UMCPClientToolsetSubsystem::ForceReconnect(const FString& Name)
{
	const FConnectionState* State = Connections.Find(Name);
	if (!State)
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset: '%ls' reconnect requested but it isn't currently tracked - nothing happened",
			*Name);
		return;
	}

	// Copy out first: UnregisterMCPServer erases the Connections entry State points into.
	const FMCPServerConfig Config = State->Config;
	const int32 PriorConsecutiveFailures = State->ConsecutiveFailures;

	if (!UnregisterMCPServer(Name))
	{
		// The old toolset is still registered (the registry was unreachable) - registering a
		// replacement now would just collide with it and retry forever, since nothing else retries
		// the unregister step on its own. Retry the whole sequence shortly instead; Connections is
		// untouched on this path, so Name is still there for the retry to find.
		TWeakObjectPtr<UMCPClientToolsetSubsystem> WeakThis(this);
		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([WeakThis, Name](float) -> bool
			{
				if (UMCPClientToolsetSubsystem* StrongThis = WeakThis.Get())
				{
					StrongThis->ForceReconnect(Name);
				}
				return false; // one-shot
			}), MinRetryDelaySeconds);
		return;
	}

	// bIsManualAttempt=true: this is the one call site where a failure must not itself increment
	// AutomaticOAuthAttempts, or the fresh-0 allowance below would be spent before any automatic
	// retry ever gets a turn - see TryConnectToolset's doc comment.
	TryConnectToolset(Config, /*bIsManualAttempt=*/true);

	// Carry the failure count across the reconnect so a model-driven reconnect loop can't pin the
	// backoff at the floor by resetting it every time (item 6) - but AutomaticOAuthAttempts is left
	// at the fresh 0 TryConnectToolset's new FConnectionState already has: a manual reconnect is
	// exactly the renewed-consent signal that should get a fresh automatic-retry allowance, even
	// though backoff timing itself should still respect the prior failure history.
	if (FConnectionState* NewState = Connections.Find(Name))
	{
		NewState->ConsecutiveFailures = PriorConsecutiveFailures;
	}
}

void UMCPClientToolsetSubsystem::ReapplyToolsetSchema(const FString& Name)
{
	auto RegistryResult = UToolsetRegistrySubsystem::Get();
	if (RegistryResult.HasError())
	{
		return;
	}
	ReapplyToolsetSchemaWithRegistry(RegistryResult.GetValue()->ToolsetRegistry, Name);
}

void UMCPClientToolsetSubsystem::ReapplyToolsetSchemaWithRegistry(UE::ToolsetRegistry::FToolsetRegistry& Registry, const FString& Name)
{
	TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>* ExistingPtr = Toolsets.FindByPredicate(
		[&Name](const TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>& Toolset)
		{
			return Toolset.IsValid() && Toolset->GetToolsetName() == Name;
		});
	if (!ExistingPtr)
	{
		return;
	}
	// Same object, same connection - only the schema changed. Unregister/register it through the
	// registry (rather than leaving the earlier direct CachedSchema write to stand alone) so
	// SetNameFilters recomputes DisabledTools against the new tool list and the registry's
	// broadcasts fire, refreshing any downstream adapter (e.g. the MCP bridge).
	Registry.UnregisterToolset(*ExistingPtr);
	if (!Registry.RegisterToolset(*ExistingPtr))
	{
		const TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset> FailedToolset = *ExistingPtr;
		Toolsets.Remove(FailedToolset);
		if (FConnectionState* State = Connections.Find(Name))
		{
			++State->ConsecutiveFailures;
			UE_LOGF(LogMCPClientToolset, Warning, "MCPClientToolset: '%ls' schema refresh registration failed - retry #%d", *Name, State->ConsecutiveFailures);
			ScheduleRetry(State->Config);
		}
	}
}

void UMCPClientToolsetSubsystem::TreatAsConnectionFailure(const FString& Name)
{
	FConnectionState* State = Connections.Find(Name);
	if (!State)
	{
		return;
	}

	// Unregister from the registry directly (not via UnregisterMCPServer, which would also erase
	// the Connections entry and lose ConsecutiveFailures) - the toolset object itself is being
	// dropped, matching an unreachable server, but this connection stays tracked so the normal
	// backoff loop picks it back up.
	auto RegistryResult = UToolsetRegistrySubsystem::Get();
	if (RegistryResult.HasError())
	{
		// Can't unregister what we can't reach. Bail without touching Toolsets, or this would drop
		// the subsystem's only reference while the registry keeps serving the stale entry forever -
		// a later reconnect's RegisterToolset call would then be silently rejected as a duplicate
		// name (see TryConnectToolset, which now checks that return value instead of assuming
		// success). Leaving everything as-is means the next mid-session refresh or reconnect gets
		// another chance once the registry is back.
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset: '%ls' tools/list dropped to zero, but the toolset registry is "
			"unavailable (%ls) - leaving the stale connection in place until the next refresh",
			*Name, *RegistryResult.GetError());
		return;
	}
	Toolsets.RemoveAll([&RegistryResult, &Name](const TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>& Toolset)
	{
		if (Toolset.IsValid() && Toolset->GetToolsetName() == Name)
		{
			RegistryResult.GetValue()->ToolsetRegistry.UnregisterToolset(Toolset);
			return true;
		}
		return false;
	});

	++State->ConsecutiveFailures;
	UE_LOGF(LogMCPClientToolset, Warning,
		"MCPClientToolset: '%ls' tools/list dropped to zero after previously listing tools - "
		"treating as a connection failure and retrying",
		*Name);
	ScheduleRetry(State->Config);
}

void UMCPClientToolsetSubsystem::RefreshFromSettings()
{
	const UMCPToolsetSettings* Settings = GetDefault<UMCPToolsetSettings>();
	if (!Settings)
	{
		return;
	}

	// Project the tracked configs into the map shape ComputeRefreshActions expects.
	TMap<FString, FMCPServerConfig> OldConfigs;
	for (const TPair<FString, FConnectionState>& Pair : Connections)
	{
		OldConfigs.Add(Pair.Key, Pair.Value.Config);
	}

	FRefreshActions Actions = ComputeRefreshActions(Settings->MCPServers, OldConfigs);

	// Names whose unregister didn't actually happen (registry unreachable) - a matching ToRegister
	// entry (a changed connection reconnecting under the same Name, see ComputeRefreshActions'
	// bConnectionChanged) must be skipped, or it would collide with the still-registered original
	// and retry forever.
	TSet<FString> StillRegistered;
	for (const FString& Name : Actions.ToUnregister)
	{
		if (!UnregisterMCPServer(Name))
		{
			StillRegistered.Add(Name);
		}
	}

	for (const FMCPServerConfig& Cfg : Actions.ToRegister)
	{
		if (!StillRegistered.Contains(Cfg.Name))
		{
			TryConnectToolset(Cfg);
		}
	}
}

UMCPClientToolsetSubsystem::FRefreshActions UMCPClientToolsetSubsystem::ComputeRefreshActions(
	const TArray<FMCPServerConfig>& DesiredSettings,
	const TMap<FString, FMCPServerConfig>& LiveConfigs)
{
	FRefreshActions Actions;

	// Names in DesiredSettings keyed for O(1) lookup.
	TMap<FString, const FMCPServerConfig*> DesiredByName;
	for (const FMCPServerConfig& Cfg : DesiredSettings)
	{
		if (!Cfg.Name.IsEmpty())
		{
			DesiredByName.Add(Cfg.Name, &Cfg);
		}
	}

	// Live/pending names: unregister if absent or disabled in new settings, or if any
	// connection-relevant field changed (the subsystem then re-registers with new values).
	for (const TPair<FString, FMCPServerConfig>& Pair : LiveConfigs)
	{
		const FString& Name = Pair.Key;
		const FMCPServerConfig& OldCfg = Pair.Value;

		const FMCPServerConfig* const* DesiredPtr = DesiredByName.Find(Name);
		if (!DesiredPtr || !(*DesiredPtr)->bEnabled)
		{
			Actions.ToUnregister.Add(Name);
			continue;
		}

		const FMCPServerConfig& NewCfg = **DesiredPtr;

		// Description is baked into the registered toolset (the registry adapter caches it), so a
		// description-only edit needs a re-register to reach the AI. We have no live-update path,
		// so treat it as a connection change and reconnect; description edits are rare.
		const bool bConnectionChanged =
			NewCfg.ServerUrl         != OldCfg.ServerUrl         ||
			NewCfg.Transport         != OldCfg.Transport         ||
			NewCfg.Auth              != OldCfg.Auth              ||
			NewCfg.OAuthClientId     != OldCfg.OAuthClientId     ||
			NewCfg.OAuthScope        != OldCfg.OAuthScope        ||
			NewCfg.OAuthCallbackPort != OldCfg.OAuthCallbackPort ||
			NewCfg.ApiKey            != OldCfg.ApiKey            ||
			NewCfg.ExePath           != OldCfg.ExePath           ||
			NewCfg.Args              != OldCfg.Args              ||
			NewCfg.Description       != OldCfg.Description;

		if (bConnectionChanged)
		{
			Actions.ToUnregister.Add(Name);
			Actions.ToRegister.Add(NewCfg);
		}
	}

	// Desired entries not yet tracked: register if enabled and able to connect. Connections are
	// name-keyed, so collapse duplicate names to a single Register (first occurrence wins); emitting
	// one per entry would clobber the first in-flight State in TryConnectToolset.
	TSet<FString> AlreadyRegistering;
	for (const FMCPServerConfig& Cfg : DesiredSettings)
	{
		if (Cfg.Name.IsEmpty() || !Cfg.HasEndpoint() || !Cfg.bEnabled)
		{
			continue;
		}

		if (!LiveConfigs.Contains(Cfg.Name) && !AlreadyRegistering.Contains(Cfg.Name))
		{
			Actions.ToRegister.Add(Cfg);
			AlreadyRegistering.Add(Cfg.Name);
		}
	}

	return Actions;
}

void UMCPClientToolsetSubsystem::Deinitialize()
{
	for (TPair<FString, FConnectionState>& Pair : Connections)
	{
		if (Pair.Value.RetryTicker.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Pair.Value.RetryTicker);
		}
	}
	Connections.Empty();

	auto RegistryResult = UToolsetRegistrySubsystem::Get();
	if (RegistryResult.HasValue())
	{
		for (TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>& Toolset : Toolsets)
		{
			if (Toolset.IsValid())
			{
				RegistryResult.GetValue()->ToolsetRegistry.UnregisterToolset(Toolset);
			}
		}
	}
	Toolsets.Empty();

	Super::Deinitialize();
}
