// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FInsightsTraceSession;
class FJsonObject;

/**
 * Access classification for a tool, surfaced as the `accessMode` annotation under the
 * 2025-06-18 protocol. `trace_open` and `trace_close` are Write (state-changing); every
 * query tool is Read; `trace_export_stream` is Execute (spawns a child process and writes
 * a file, but mutates no session state, so it stays behind toolset discovery).
 */
enum class EMcpToolAccessMode : uint8
{
	Read,
	Write,
	Execute
};

/** Tool annotation block; a wire-compatible subset of the Epic framework's annotations. */
struct FMcpToolAnnotations
{
	EMcpToolAccessMode AccessMode = EMcpToolAccessMode::Read;
};

/**
 * Outcome of running a tool. It carries two distinct channels because the stdio surface
 * has two distinct failure shapes:
 *   - a JSON-RPC top-level error (SendError with a code such as -32602), used by the
 *     per-tool required-param checks (missing file_path / timer_name / range / counter_name);
 *   - a normal tool result whose `isError` flag is true, used for runtime failures.
 * A bare `FString` handler could only express the second, silently downgrading the
 * required-param violations from protocol errors to tool results.
 */
struct FMcpToolResult
{
	/** When true the dispatcher emits SendError(ErrorCode, Text) instead of a tool result. */
	bool bProtocolError = false;

	/** JSON-RPC error code, meaningful only when bProtocolError (e.g. -32602). */
	int32 ErrorCode = 0;

	/** Tool result text on success, or the message text when a failure flag is set. */
	FString Text;

	/** When true the tool result is emitted with `isError:true`; ignored if bProtocolError. */
	bool bToolError = false;

	/** Build a normal tool result (bInIsError selects the `isError:true` transport shape). */
	[[nodiscard]] static FMcpToolResult MakeResult(const FString& InText, bool bInIsError)
	{
		FMcpToolResult Out;
		Out.Text = InText;
		Out.bToolError = bInIsError;
		return Out;
	}

	/** Build a JSON-RPC top-level protocol error (SendError path). */
	[[nodiscard]] static FMcpToolResult MakeProtocolError(int32 InCode, const FString& InMessage)
	{
		FMcpToolResult Out;
		Out.bProtocolError = true;
		Out.ErrorCode = InCode;
		Out.Text = InMessage;
		return Out;
	}
};

/** How the server process serves its clients; server_info reports it. */
enum class EMcpServerMode : uint8
{
	/** No arguments: one client, on this process's stdin and stdout. */
	SingleProcess,
	/** -mcp-daemon: the stdio proxies of every chat of the user, over loopback connections. */
	Daemon
};

/** A loaded trace, as trace_sessions lists it. */
struct FMcpSessionListing
{
	FString Id;
	const FInsightsTraceSession* Session = nullptr;
	/** The workspace of the conversation that opened it. */
	FString WorkspaceKey;
	/** The calling conversation's current trace. */
	bool bCurrent = false;
	/** Seconds since trace_open. */
	double AgeSeconds = 0.0;
};

/** A trace the session caps freed to make room for a new one. */
struct FMcpEvictedSession
{
	FString Id;
	FString File;
};

/**
 * Per-call runtime context handed to a tool handler. The registry itself is immutable and
 * shared, so all mutable state a handler needs lives here. Session is the trace the call works
 * on: the one its session_id names, else the calling conversation's current trace, else the
 * only trace loaded for the caller's workspace; null when none applies. The closures reach the
 * server's session registry without the registry depending on FMcpServer.
 */
struct FMcpToolContext
{
	/** The trace this call works on, or null. */
	FInsightsTraceSession* Session = nullptr;

	/** Id of Session; empty when Session is null. */
	FString SessionId;

	/**
	 * Ids of the other loaded traces the call works on, besides Session (trace_compare_frames adds the trace
	 * range B comes from). They count as used by the call, like Session, so their grace starts over.
	 */
	TArray<FString> OtherSessionIds;

	/**
	 * Set by the registry once a tool that reads or frees trace data has run on Session (after any swap for the call's
	 * session_id), and by OpenSession, since loading a trace uses it. The call then counts as use of Session and
	 * OtherSessionIds, whose grace starts over, and a Session that was the workspace's only trace, serving for want of a
	 * current one, becomes the conversation's current trace. Stays false when the call only reported (trace_sessions,
	 * server_info, the meta tools), reached no tool or was rejected as invalid params.
	 */
	bool bUsedSession = false;

	/**
	 * Set when Session is null because the conversation has no current trace while its workspace has
	 * several loaded: names them, so the answer is not a misleading "no trace loaded". Empty otherwise.
	 */
	FString NoSessionHint;

	/**
	 * Adds a new, empty session, makes it the conversation's current trace and returns it with its id,
	 * after freeing the traces over the session caps (never a live conversation's current trace), which
	 * OutEvicted reports. The call then counts as using the new trace (bUsedSession). Used only by trace_open.
	 */
	TFunction<FInsightsTraceSession& (FString& OutId, TArray<FMcpEvictedSession>& OutEvicted)> OpenSession;

	/**
	 * Frees the traces over the session caps (never a live conversation's current trace) and appends them to
	 * OutEvicted. trace_open runs it once its trace is loaded, since only then does that trace's memory count.
	 */
	TFunction<void (TArray<FMcpEvictedSession>& OutEvicted)> ApplySessionCaps;

	/** The loaded session with that id, of any workspace; null when there is none. */
	TFunction<FInsightsTraceSession* (const FString& Id)> FindSession;

	/**
	 * Frees the session with that id; every conversation that had it as its current trace loses it. False
	 * when there is none.
	 */
	TFunction<bool (const FString& Id)> CloseSession;

	/** The loaded traces of the caller's workspace, or of every workspace. */
	TFunction<TArray<FMcpSessionListing> (bool bAllWorkspaces)> ListSessions;

	EMcpServerMode ServerMode = EMcpServerMode::SingleProcess;

	/** Trace sessions loaded in this process, of every workspace (several only in the daemon). */
	int32 NumLoadedSessions = 0;

	/** The caller's keys; empty when its client sent none. */
	FString WorkspaceKey;
	FString ConversationKey;
};

/** Signature every tool handler conforms to: (per-call context, parsed arguments) -> result. */
using FMcpToolHandler = TFunction<FMcpToolResult(FMcpToolContext&, const TSharedRef<FJsonObject>&)>;

/**
 * `IModelContextProtocolTool`-shaped interface (synchronous subset). Tool definitions are
 * expressed against this interface so a future adoption of Epic's real framework is an
 * adapter over the same surface rather than a rewrite. The excluded async/media surface
 * (RunAsync, CancelAsync, output-schema-driven media) is deliberately absent.
 */
class IMcpTool
{
public:
	virtual ~IMcpTool() = default;

	[[nodiscard]] virtual FName GetName() const = 0;
	[[nodiscard]] virtual const FString& GetDescription() const = 0;
	[[nodiscard]] virtual TSharedRef<FJsonObject> GetInputJsonSchema() const = 0;

	/** Optional structured-output schema; null in the sync subset (no tool declares one yet). */
	[[nodiscard]] virtual TSharedPtr<FJsonObject> GetOutputJsonSchema() const = 0;

	[[nodiscard]] virtual const FMcpToolAnnotations& GetAnnotations() const = 0;

	/** Owning toolset; NAME_None means the tool is top-level (native, not behind discovery). */
	[[nodiscard]] virtual FName GetToolset() const = 0;

	[[nodiscard]] virtual FMcpToolResult Run(FMcpToolContext& Context, const TSharedRef<FJsonObject>& Arguments) const = 0;
};

/**
 * Data-driven IMcpTool: a plain definition (name/description/schema/annotations/toolset)
 * bound to a TFunction handler. Using one concrete type driven by data avoids writing a
 * separate subclass per tool while keeping the IMcpTool surface intact for adapters.
 */
class FMcpToolDefinition final : public IMcpTool
{
public:
	FMcpToolDefinition(
		FName InName,
		FString InDescription,
		TSharedRef<FJsonObject> InInputSchema,
		FMcpToolAnnotations InAnnotations,
		FName InToolset,
		FMcpToolHandler InHandler)
		: Name(InName)
		, Description(MoveTemp(InDescription))
		, InputSchema(MoveTemp(InInputSchema))
		, Annotations(InAnnotations)
		, Toolset(InToolset)
		, Handler(MoveTemp(InHandler))
	{
	}

	[[nodiscard]] virtual FName GetName() const override
	{
		return Name;
	}
	[[nodiscard]] virtual const FString& GetDescription() const override
	{
		return Description;
	}
	[[nodiscard]] virtual TSharedRef<FJsonObject> GetInputJsonSchema() const override
	{
		return InputSchema;
	}
	[[nodiscard]] virtual TSharedPtr<FJsonObject> GetOutputJsonSchema() const override
	{
		return nullptr;
	}
	[[nodiscard]] virtual const FMcpToolAnnotations& GetAnnotations() const override
	{
		return Annotations;
	}
	[[nodiscard]] virtual FName GetToolset() const override
	{
		return Toolset;
	}

	[[nodiscard]] virtual FMcpToolResult Run(FMcpToolContext& Context, const TSharedRef<FJsonObject>& Arguments) const override
	{
		return Handler(Context, Arguments);
	}

private:
	FName Name;
	FString Description;
	TSharedRef<FJsonObject> InputSchema;
	FMcpToolAnnotations Annotations;
	FName Toolset;
	FMcpToolHandler Handler;
};

/**
 * The single authoritative tool table. Populated once at construction with every tool; drives
 * eager `tools/list`, the meta-tools, and `tools/call` dispatch so adding a tool touches exactly
 * one place.
 *
 * Name lookup is case-insensitive: it matches the stdio dispatch's historical FString comparison
 * (UE `FString::operator==` is case-insensitive). FName keys provide that comparison directly.
 */
class FMcpToolRegistry
{
public:
	FMcpToolRegistry();

	/** All registered tools, in registration order. */
	[[nodiscard]] const TArray<TSharedRef<FMcpToolDefinition>>& GetTools() const
	{
		return Tools;
	}

	/** Case-insensitive lookup by tool name; null when nothing matches. */
	[[nodiscard]] const IMcpTool* FindByName(FName ToolName) const;

	/** Distinct toolset names in first-seen order (top-level tools excluded). */
	[[nodiscard]] TArray<FName> GetToolsets() const;

	/** Tools assigned to the given toolset (pass NAME_None for the top-level tools). */
	[[nodiscard]] TArray<const IMcpTool*> GetToolsInToolset(FName Toolset) const;

	/** Tools with no toolset (top-level, native); today only trace_open. */
	[[nodiscard]] TArray<const IMcpTool*> GetTopLevelTools() const;

private:
	void Register(
		FName Name,
		const FString& Description,
		TSharedRef<FJsonObject> InputSchema,
		EMcpToolAccessMode AccessMode,
		FName Toolset,
		FMcpToolHandler Handler);

	/** Build every tool definition; asserts the expected shape (counts) in checked builds. */
	void PopulateTools();

	TArray<TSharedRef<FMcpToolDefinition>> Tools;
	TMap<FName, int32> NameToIndex;
};
