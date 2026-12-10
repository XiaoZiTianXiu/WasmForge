// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "EditorSubsystem.h"
#include "Templates/SharedPointer.h"
#include "MCPClientToolset/MCPToolsetSettings.h"

#include "MCPClientToolsetSubsystem.generated.h"

namespace UE::ToolsetRegistry
{
	class FMCPClientToolset;
	class FToolsetRegistry;
}

/** Editor subsystem that reads UMCPToolsetSettings on startup, creates FMCPClientToolset
 *  instances, and registers them with UToolsetRegistrySubsystem. */
UCLASS(MinimalAPI)
class UMCPClientToolsetSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Register an MCP server connection at runtime. Plugins use this to
	 *  register dynamically-discovered MCP servers
	 *
	 *  Names must be unique. If a connection with the same Name is already
	 *  registered (whether from settings or a prior call), this logs an
	 *  error and returns without doing anything. To replace an existing
	 *  connection, call UnregisterMCPServer first. */
	MCPCLIENTTOOLSETEDITOR_API void RegisterMCPServer(const FMCPServerConfig& Config);

	/** Drop a registered MCP server connection by Name. Cleanly unregisters
	 *  it from the toolset registry (which broadcasts the change so any
	 *  downstream consumers drop the tools) and removes it from this
	 *  subsystem's tracked list. No-op when no connection with that Name
	 *  is registered.
	 *
	 *  Returns false, leaving everything untouched, if a toolset is
	 *  registered under Name but the toolset registry is unreachable - it
	 *  is still registered there in that case, so a caller must not
	 *  register a replacement under the same Name, which would collide
	 *  with it and retry forever. */
	MCPCLIENTTOOLSETEDITOR_API bool UnregisterMCPServer(const FString& Name);

	/** React to a change in UMCPToolsetSettings::MCPServers: register new/changed servers and
	 *  unregister removed/disabled ones without an editor restart. Safe to call after any
	 *  programmatic edit to the settings array. */
	MCPCLIENTTOOLSETEDITOR_API void RefreshFromSettings();

	/** Force an immediate reconnect of a currently-tracked server, bypassing any backoff already
	 *  in progress. Reuses the same unregister/reregister pair RefreshFromSettings uses for config
	 *  changes. No-op if Name isn't currently tracked. This is what the synthetic "reconnect" tool
	 *  injected into every MCP-backed toolset's schema calls (see
	 *  FMCPClientToolset::FConfig::OnReconnectRequested). */
	MCPCLIENTTOOLSETEDITOR_API void ForceReconnect(const FString& Name);

private:
	/** Build an FMCPClientToolset::FConfig from ServerConfig and kick off Create().
	 *  On failure - a failed Create(), the toolset registry itself being unreachable (checked before
	 *  RegisterToolset is ever called, so the toolset is never registered in this case), or
	 *  RegisterToolset() rejecting the toolset (e.g. a stale duplicate name still held by the
	 *  registry) - schedules a retry via ScheduleRetry(). Non-OAuth failures retry indefinitely; an
	 *  OAuth-authed connection instead stops once its AutomaticOAuthAttempts allowance is exhausted
	 *  (see MaxAutomaticOAuthAttempts / ShouldScheduleRetryAfterFailure), waiting for a manual
	 *  reconnect. bIsManualAttempt marks this attempt as manually initiated (only ForceReconnect
	 *  passes true) so a failure here doesn't consume that allowance - see the field's comment for
	 *  why a manual reconnect needs it fresh, not reset to 0 and immediately spent by the very
	 *  attempt that reset it. */
	void TryConnectToolset(const FMCPServerConfig& ServerConfig, bool bIsManualAttempt = false);

	/** Re-runs the registry's unregister/register pair on Name's already-connected toolset object
	 *  (its CachedSchema has just been updated in place) so SetNameFilters recomputes
	 *  DisabledTools against the new tool list and the registry's rebuild broadcasts fire. Unlike
	 *  ForceReconnect, this does not tear down or recreate the connection - the toolset is already
	 *  live, only its advertised schema changed. No-op if Name isn't currently registered. */
	void ReapplyToolsetSchema(const FString& Name);
	void ReapplyToolsetSchemaWithRegistry(UE::ToolsetRegistry::FToolsetRegistry& Registry, const FString& Name);

	/** Treats a mid-session tools/list result as if TryConnectToolset's Create() had failed:
	 *  unregisters the toolset (tools disappear, matching an unreachable server) but keeps the
	 *  Connections entry - and its ConsecutiveFailures count - so the normal backoff/retry loop
	 *  picks it back up. Used when a toolset's tool count drops from nonzero to zero mid-session
	 *  (see FMCPClientToolset::FConfig::OnMidSessionSchemaRefreshed): a toolset with no tools isn't
	 *  useful to keep registered, and the drop itself is the strongest available signal that
	 *  something broke. No-op if Name isn't currently tracked. */
	void TreatAsConnectionFailure(const FString& Name);

	/** Schedule a one-shot ticker that calls TryConnectToolset() after a backoff delay derived from the
	 *  connection's consecutive-failure count. Cancelled if the subsystem is deinitialized first. */
	void ScheduleRetry(const FMCPServerConfig& ServerConfig);

	/** Lower bound on any retry delay (also the floor a zero/tiny configured interval is raised to). */
	static constexpr float MinRetryDelaySeconds = 0.5f;
	/** Ceiling the exponential backoff is clamped to, so a browser-based OAuth flow that keeps failing
	 *  settles to one reconnect attempt every few minutes instead of respawning a tab on a tight timer. */
	static constexpr float MaxRetryBackoffSeconds = 300.0f;

	/** How many automatic (non-manual) attempts an OAuth-authed connection gets before its failure
	 *  handler stops relaunching the browser tab and waits for a manual reconnect instead. Completing
	 *  OAuth requires a human, so - unlike a plain network blip - no amount of automatic retrying can
	 *  substitute for that; capped low so a declined or abandoned login doesn't keep popping up a
	 *  browser tab for the rest of the editor session. Does not apply to non-OAuth failures, which
	 *  keep retrying indefinitely. A manual reconnect (ForceReconnect) resets the count to 0. */
	static constexpr int32 MaxAutomaticOAuthAttempts = 1;

	/** Whether a connection failure should schedule another automatic retry. Non-OAuth failures
	 *  always do, regardless of RetryBackoffBaseSeconds - there is no configuration that disables
	 *  retrying for an enabled server. An OAuth-authed connection stops once AutomaticOAuthAttempts
	 *  (already incremented for this failure by the caller) reaches MaxAutomaticOAuthAttempts,
	 *  requiring a manual reconnect instead. Pure so this is unit-testable without a live connection. */
	static bool ShouldScheduleRetryAfterFailure(bool bIsOAuth, int32 AutomaticOAuthAttempts);

	/** Backoff delay for the Nth consecutive failed attempt: the first retry uses BaseInterval (raised to
	 *  MinRetryDelaySeconds), and each further consecutive failure doubles it, clamped to
	 *  MaxRetryBackoffSeconds. Pure so the schedule is unit-testable. */
	static float NextRetryDelay(float BaseInterval, int32 ConsecutiveFailures);

	/** The minimal set of unregister-then-register actions RefreshFromSettings should drive. */
	struct FRefreshActions
	{
		TArray<FString>          ToUnregister; // names to unregister (config changed, or disabled/absent)
		TArray<FMCPServerConfig> ToRegister;   // configs to register (new or changed)
	};

	/**
	 * Pure diff: compare desired settings against LiveConfigs (the configs the subsystem last
	 * attempted/registered, one entry per name) and return the minimal set of unregister-then-register
	 * actions needed to make the live set match DesiredSettings.
	 */
	static FRefreshActions ComputeRefreshActions(
		const TArray<FMCPServerConfig>& DesiredSettings,
		const TMap<FString, FMCPServerConfig>& LiveConfigs);

	struct FConnectionState
	{
		FTSTicker::FDelegateHandle RetryTicker;
		uint64 Generation = 0;
		/** Consecutive failed connection attempts; drives the retry backoff and resets to 0 on connect. */
		int32 ConsecutiveFailures = 0;
		/** Consecutive failed *automatic* attempts for an OAuth-authed connection - i.e. not counting
		 *  a manual reconnect, which resets this to 0 (see ForceReconnect). Gates whether a failure
		 *  is allowed to automatically relaunch the OAuth browser tab again; see
		 *  MaxAutomaticOAuthAttempts. Meaningless (stays 0) for a non-OAuth connection. */
		int32 AutomaticOAuthAttempts = 0;
		/** Config this entry was last attempted/registered with. The authoritative old side for
		 *  refresh diffs; never re-read from settings, so a URL change stays visible. */
		FMCPServerConfig Config;
	};

	TArray<TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>> Toolsets;
	/** Tracks both pending and live connections; entries survive past connection success so their
	 *  Config stays available as the refresh old side. */
	TMap<FString, FConnectionState> Connections;
	uint64 NextGeneration = 0;

	// The spec reaches ComputeRefreshActions directly to unit-test the pure diff.
	friend class FMCPClientToolsetSubsystemSpec;
};
