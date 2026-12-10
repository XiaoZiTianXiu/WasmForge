// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "../UnrealConsoleCompat.h"

#include "UCHostToolset.generated.h"

USTRUCT(BlueprintType)
struct FUCMountPluginResult
{
	GENERATED_BODY()

	/** Set to the return value of TryMountPluginByName */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	bool bMounted = false;

	/** Plugin name, echoed back. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString PluginName;

	/**
	 * Names of the plugins that were mounted — bare plugin names as returned by TryMountPluginByName
	 * (e.g. "Niagara"), NOT "/MountName/" mount paths. Empty when bMounted is false. The field name is
	 * retained for MCP-result schema stability.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	TArray<FString> MountedPaths;

	/** Error message when mounting failed; empty on success. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString Error;
};

USTRUCT(BlueprintType)
struct FUCCollectGarbageResult
{
	GENERATED_BODY()

	/** True when the collector is enabled in this session and the collection ran. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	bool bCollected = false;

	/** Live UObject count immediately before the collection. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	int32 NumObjectsBefore = 0;

	/** Live UObject count after the collection and full purge. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	int32 NumObjectsAfter = 0;

	/** Wall time of the reachability analysis plus purge, in milliseconds. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	float DurationMs = 0.0f;
};

USTRUCT(BlueprintType)
struct FUCEnableRenderingResult
{
	GENERATED_BODY()

	/** True when rendering is up in this session, brought up by this call or an earlier one. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	bool bOk = false;

	/** Name of the RHI that renders (e.g. "D3D12"); empty when bOk is false. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString RHIName;

	/** Shader platform the RHI renders with (e.g. "PCD3D_SM6"); empty when bOk is false. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString ShaderPlatform;

	/** Wall time of this call, in milliseconds. The call that brings rendering up takes longest. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	double DurationMs = 0.0;

	/** Why rendering is not available; empty on success. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString Error;
};

USTRUCT(BlueprintType)
struct FUCProcessInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	int32 Pid = 0;

	/** Resolved filesystem path of the running UnrealConsole executable. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString ExecutablePath;

	/** Engine version string (e.g. "5.7.0-0+UE5"). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString EngineVersion;

	/** ISO8601 timestamp the process reported here (right now). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString NowUtc;
};

USTRUCT(BlueprintType)
struct FUCRunCommandletResult
{
	GENERATED_BODY()

	/** True when the commandlet returned exit code 0. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	bool bOk = false;

	/** Commandlet exit code (0 = success). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	int32 ExitCode = 0;

	/** Wall-clock duration of the run, in milliseconds. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	double DurationMs = 0.0;

	/** Captured Warning/Error/Fatal log lines from the run (capped at 100). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	TArray<FString> Diagnostics;

	/** Non-empty when the request was malformed (e.g. empty input); the commandlet did not run. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString Error;
};

USTRUCT(BlueprintType)
struct FUCShutdownResult
{
	GENERATED_BODY()

	/** Always true — the exit request was accepted; the process tears down right after this reply is sent. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	bool bOk = true;

	/** Human-readable confirmation. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString Message;
};

USTRUCT(BlueprintType)
struct FUCExecConsoleCommandResult
{
	GENERATED_BODY()

	/** True when the request was well-formed and dispatched; see bHandled for whether a command actually matched. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	bool bOk = false;

	/** True when the console manager or a self-registered exec recognized and ran the command. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	bool bHandled = false;

	/** Command echoed back, trimmed. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString Command;

	/** Everything the command printed while it ran (CVar value reports, command output, etc.). */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString Output;

	/** Non-empty when the request was malformed (e.g. empty input); nothing was executed. */
	UPROPERTY(BlueprintReadOnly, Category = "UnrealConsoleHostToolset")
	FString Error;
};

/**
 * Host-side controls and metadata for the UnrealConsole process itself.
 * Wraps the -daemon built-ins (mount-plugin, listcommandlets) and its commandlet
 * dispatch (RunCommandlet, RunPython) so they're reachable through MCP as typed
 * tools alongside any future UnrealConsole-specific helpers.
 */
UCLASS(MinimalAPI)
class UUnrealConsoleHostToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Register the content mount point for a plugin that wasn't auto-mounted at
	 * startup. Useful when an asset-inspect / asset-modify operation hits a
	 * "/<PluginName>/..." path that isn't yet visible to the Asset Registry.
	 */
	UFUNCTION(meta = (AICallable))
	static FUCMountPluginResult MountPlugin(const FString& PluginName);

	/**
	 * Run a full garbage collection (reachability analysis + purge) and return the live-object
	 * counts around it. Only long-lived sessions (-daemon / -interactive / -mcp) have a working
	 * collector (see EnableGarbageCollectionForLongLivedSession); in a single-shot run the result
	 * reports bCollected=false and nothing happens — by design, that process is about to exit
	 * anyway. Do NOT use SystemLibrary.CollectGarbage from scripts here: it dereferences
	 * the null GEngine (crash), and even under an engine it only pokes a tick-driven timer no
	 * tick in this host would observe. BlueprintCallable — alone on this toolset — deliberately:
	 * it is what exposes the function to the python glue
	 * (unreal.UnrealConsoleHostToolset.collect_garbage()); the other tools stay MCP-only.
	 */
	UFUNCTION(BlueprintCallable, Category = "UnrealConsoleHostToolset", meta = (AICallable))
	static FUCCollectGarbageResult CollectGarbage();

	/**
	 * One-time garbage-collector bring-up for long-lived sessions; game thread, called by
	 * FUnrealConsole::Run before dispatching -daemon / -interactive / -mcp (no-op if already
	 * done). The curated boot deliberately never closes the disregard-for-GC pool —
	 * GIsInitialLoad stays true and CollectGarbage silently skips — so a single-shot run pays
	 * nothing. This closes the pool (assembling token streams and rooting the boot set) while
	 * leaving CDOs lazy, which the matching CoreUObject change makes safe in both the modular and
	 * monolithic hosts. Not a UFUNCTION: host plumbing, not a tool.
	 */
	static void EnableGarbageCollectionForLongLivedSession();

	/**
	 * Return the names of every UCommandlet subclass that's loaded and
	 * non-abstract. Output matches the daemon's `listcommandlets` built-in:
	 * names are stripped of the trailing "Commandlet" suffix.
	 */
	UFUNCTION(meta = (AICallable))
	static TArray<FString> ListCommandlets();

	/** Return basic process info (PID, exe path, engine version, current UTC time). */
	UFUNCTION(meta = (AICallable))
	static FUCProcessInfo GetProcessInfo();

	/**
	 * Run a commandlet by command line — the MCP equivalent of the -daemon's
	 * commandlet dispatch. Accepts either a bare "Foo [args]" (normalized to
	 * "-run=Foo [args]") or a full "-run=Foo [args]" line. Runs synchronously on
	 * the game thread, so a long commandlet blocks other MCP calls until it
	 * finishes (the async/threaded path is a deferred follow-up).
	 */
	UFUNCTION(meta = (AICallable))
	static FUCRunCommandletResult RunCommandlet(const FString& CommandLine);

	/**
	 * Run a Python script file through the PythonScript commandlet
	 * (-run=PythonScript -Script=<ScriptPath>). Backslashes in the path are
	 * normalized to forward slashes to dodge FParse's quoted-string escaping.
	 * Runs synchronously on the game thread.
	 */
	UFUNCTION(meta = (AICallable))
	static FUCRunCommandletResult RunPython(const FString& ScriptPath);

	/**
	 * Gracefully shut the UnrealConsole process down — the MCP equivalent of the
	 * -daemon's `quit`. Requests engine exit; the -mcp idle loop notices on its next
	 * tick and tears the process down, which auto-removes the sentinel marker. The
	 * reply is sent before the process exits.
	 */
	UFUNCTION(meta = (AICallable))
	static FUCShutdownResult Shutdown();

	/**
	 * Execute a console command (CVar set/query, or any registered console command) and return
	 * whatever it printed. Routed through the console manager and self-registered execs — the same
	 * path that backs console input in a headless process — not through GEngine, which has no live
	 * instance during the -mcp idle loop. Runs synchronously on the game thread.
	 */
	UFUNCTION(meta = (AICallable))
	static FUCExecConsoleCommandResult ExecConsoleCommand(const FString& Command);

	/**
	 * Bring rendering up in this session so scene captures render (the UnrealConsole.Rendering.Enable console command):
	 * creates the RHI, compiles the global shaders and gives loaded worlds a renderer scene; worlds loaded afterwards get
	 * theirs as they load. The first call takes seconds to minutes, later ones return at once. From then on the session's
	 * idle loop compiles shaders, streams textures and renders queued scene captures between requests, so a capture taken
	 * right after a level loads can show default materials until its shaders finish. Fails on a machine without a GPU the
	 * RHI can use; a failure is final for the process.
	 */
	UFUNCTION(meta = (AICallable))
	static FUCEnableRenderingResult EnableRendering();

#if UC_WITH_TOOLSETCORE // UE59_COMPAT: 5.8's UToolsetDefinition has no IsToolsetHidden / permission provider
	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface
#endif
};
