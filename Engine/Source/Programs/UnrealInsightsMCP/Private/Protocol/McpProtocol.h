// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "HAL/Event.h"
#include "Misc/Crc.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "McpToolRegistry.h"

#include <atomic>

class FInsightsTraceSession;
class FJsonObject;
class FJsonValue;
class FMcpClient;

namespace UE::Tasks
{
	class FCancellationToken;
}

/**
 * Tool-list visibility mode, mirroring Epic's bEnableToolSearch semantics. It is selected by
 * an environment variable of the MCP client's server process: the command line only selects
 * the mode (CLI, single-process server, proxy, daemon). Behind a proxy, the proxy reads the
 * variable and sends it with its hello, so it applies per connection.
 *
 *   - ToolSearch (the ship default): tools/list advertises only the top-level trace_open plus
 *     the three meta-tools; the toolset tools are neither listed nor directly dispatchable,
 *     and are reachable only through call_tool after list_toolsets / describe_toolset.
 *   - Eager: tools/list advertises every registered tool natively; the three meta-tools are
 *     neither listed nor dispatchable (calling one is an unknown tool). Opt in with
 *     UNREAL_INSIGHTS_MCP_EAGER_TOOLS=1.
 */
enum class EToolVisibility : uint8
{
	Eager,
	ToolSearch
};

/** Reads UNREAL_INSIGHTS_MCP_EAGER_TOOLS from this process's environment. */
EToolVisibility ResolveToolVisibilityFromEnv();

/** JSON-RPC ids are strings or numbers and match exactly (type and case). */
bool IsSameRequestId(const FJsonValue& A, const FJsonValue& B);

/**
 * The server's version, in the initialize result and in server_info. Bump it when tools, their
 * arguments or their results change. The proxy and the daemon compare build ids instead
 * (McpHost::ComputeBuildId), which change with every build.
 */
inline constexpr const TCHAR* McpServerVersion = TEXT("1.7.6");

/** The MCP protocol version the server implements. */
inline constexpr const TCHAR* McpProtocolVersion = TEXT("2025-06-18");

/** The result of the initialize request. Static, so the stdio proxy can answer it without the daemon. */
TSharedRef<FJsonObject> MakeInitializeResult();

/** Serializes a JSON-RPC message as one line of condensed JSON, as the MCP stdio transport requires. */
FString SerializeMessage(const TSharedRef<FJsonObject>& Message);

/** Builds a JSON-RPC error response. Id may be null (a parse error, for example). */
TSharedRef<FJsonObject> MakeErrorResponse(const TSharedPtr<FJsonValue>& Id, int32 Code, const FString& Message);

/**
 * Where a client's responses go: stdout in single-process mode, a proxy's connection in daemon
 * mode. The owner reads the client's input and passes each line to FMcpServer::ReceiveLine.
 */
class IMcpConnection
{
public:
	virtual ~IMcpConnection() = default;

	/**
	 * Writes one message line, without the newline. Called on the main thread. Returns false if the
	 * peer is gone. With several clients it must not wait for a slow client: the main thread serves
	 * them all (daemon connections queue the line for a writer thread).
	 */
	virtual bool WriteLine(const FString& Line) = 0;

	/**
	 * Called on the main thread once the client is finished: its input is closed and every message it
	 * sent is handled. Lines already written are still delivered.
	 */
	virtual void Close() = 0;
};

/** One client of the server and the settings it brought. */
struct FMcpClientInfo
{
	/** Shown in log lines. */
	FString Name;

	/** Clients with the same key share the current trace session; in daemon mode, the conversation key from the proxy's hello. */
	FString ConversationKey;

	/**
	 * Owns the traces its conversations open, and scopes trace_sessions; in daemon mode, from the proxy's
	 * hello. Empty when unknown.
	 */
	FString WorkspaceKey;

	EToolVisibility Visibility = EToolVisibility::ToolSearch;
};

/**
 * Caps on the traces loaded at once. trace_open frees the least recently used traces over a cap, never a live
 * conversation's current trace: before it loads, and again once the new trace is loaded and its memory counts.
 */
struct FMcpSessionLimits
{
	/** 0: no cap by count. */
	int32 MaxSessions = 4;
	/** The process's resident memory above which traces are freed; 0: no cap by memory. */
	uint64 MaxMemoryBytes = 0;

	/** The caps for the log, such as "4 traces, 32768 MB resident (50% of the physical memory)". */
	FString Describe() const;
};

/**
 * UNREAL_INSIGHTS_MCP_MAX_SESSIONS (default 4; 0 for no cap), and the memory cap: UNREAL_INSIGHTS_MCP_MAX_MEMORY_MB
 * when set, else UNREAL_INSIGHTS_MCP_MAX_MEMORY_PERCENT (0 to 100) of the physical memory, default 50; 0 for no cap.
 */
FMcpSessionLimits ReadSessionLimitsFromEnv();

/**
 * MCP JSON-RPC 2.0 server.
 *
 * Clients (the stdio streams in single-process mode, the stdio proxies' connections in daemon mode)
 * pass every line they read to ReceiveLine, on their own reader threads. The main thread (attached
 * to the task graph as GameThread) calls Pump in a loop: it runs the GameThread task queue and the
 * core ticker, and dispatches the queued messages one at a time, in arrival order across clients.
 * Each response goes back to the client that sent the request, as one line of condensed JSON.
 *
 * The loaded traces live in one registry, shared by every client. `trace_open` adds one, with an id,
 * and makes it the calling conversation's current trace; a call names another trace with `session_id`;
 * `trace_close` frees one. A trace stays loaded while a live conversation has it as its current trace,
 * and otherwise until no call has used it for ConversationGraceSeconds, until the session caps free it
 * for a new trace, or until `trace_close`. So a client that reconnects within the grace finds its
 * trace still loaded.
 *
 * notifications/cancelled is handled on the reader thread that receives it, so a cancel reaches a
 * request while it runs: it cancels the request's token, which the long memory queries poll through
 * UE::Tasks::FCancellationTokenScope. A cancelled request gets no response, as MCP specifies.
 */
class FMcpServer
{
public:
	/**
	 * ConversationGraceSeconds < 0: sessions are kept until the server is destroyed. InLimits: the session caps, as
	 * ReadSessionLimitsFromEnv() reads them (a default-constructed FMcpSessionLimits would have no memory cap).
	 */
	FMcpServer(EMcpServerMode InMode, double InConversationGraceSeconds, const FMcpSessionLimits& InLimits);
	~FMcpServer();

	/** Thread-safe. Adds a client; it counts as connected from now until it is finished. */
	TSharedRef<FMcpClient> AddClient(const TSharedRef<IMcpConnection>& Connection, const FMcpClientInfo& Info);

	/**
	 * The longest request line the daemon reads from a client; a longer one ends the client's connection, since it
	 * cannot be answered without its id.
	 */
	static constexpr int64 MaxRequestLineBytes = 4 * 1024 * 1024;

	/**
	 * A daemon client's requests queued behind the one the main thread handles, their lines counted in UTF-8 bytes:
	 * past either limit, a request gets a -32000 error at once instead, so that one client cannot fill the memory of
	 * the server its proxies share while a long request runs. The single-process server's one client, the host that
	 * started it, has no limit.
	 */
	static constexpr int32 MaxQueuedRequestsPerClient = 256;
	static constexpr int64 MaxQueuedRequestBytesPerClient = 16 * 1024 * 1024;

	/**
	 * Thread-safe. Queues one line read from the client, or handles it at once if it is notifications/cancelled. A line
	 * past a daemon client's queue limits is not queued: it is answered at once with an error when it has an id, and with
	 * the parse error when it is not a JSON object.
	 */
	void ReceiveLine(const TSharedRef<FMcpClient>& Client, const FString& Line);

	/** Thread-safe. The client's input reached EOF: its queued messages are still handled, then its connection is closed. */
	void CloseClientInput(const TSharedRef<FMcpClient>& Client);

	/**
	 * Main thread. Runs the GameThread task queue and the core ticker, registers new clients, closes
	 * finished clients, frees sessions whose grace expired, then handles one queued message, or waits
	 * up to WaitMs for one.
	 */
	void Pump(uint32 WaitMs);

	/** Thread-safe. Clients added and not yet finished. */
	int32 GetNumClients() const { return NumClients.load(); }

	const FMcpSessionLimits& GetSessionLimits() const { return Limits; }

private:
	struct FInputMessage
	{
		TSharedPtr<FMcpClient> Client;
		/** Null when the line is not a JSON object. */
		TSharedPtr<FJsonObject> Request;
		/** The JSON-RPC id; null for notifications and unparsable lines. */
		TSharedPtr<FJsonValue> Id;
		/** The line's UTF-8 bytes, counted against its client's queue limits while the message is queued. */
		int64 LineBytes = 0;
	};

	/** Under InputLock: takes a message leaving PendingMessages off its client's queue counts. */
	static void ForgetQueued(const FInputMessage& Message);

	struct FConversation
	{
		/** Id of the conversation's current trace; empty when it has none, or when that trace was freed. */
		FString CurrentSessionId;
		int32 NumClients = 0;
		/** When NumClients dropped to 0. */
		double IdleSinceSeconds = 0.0;
	};

	/** A loaded trace of the registry. */
	struct FTraceSessionEntry
	{
		TUniquePtr<FInsightsTraceSession> Session;
		/**
		 * The keys of the conversation that opened it. A client without a workspace key shares its traces
		 * with nobody.
		 */
		FString WorkspaceKey;
		FString OwnerConversationKey;
		double OpenedSeconds = 0.0;
		/** When a call last worked on it; its open to begin with. */
		double LastUsedSeconds = 0.0;
	};

	/** Reader thread: cancels the running request, or drops the queued one, that the notification names. */
	void CancelRequest(const TSharedRef<FMcpClient>& Client, const FJsonObject& Notification);

	/**
	 * Main thread: removes the conversations that had no client for ConversationGraceSeconds, then frees the
	 * traces that no conversation, connected or within its grace, has as its current trace and that no call
	 * used for that long.
	 */
	void ExpireConversations();

	/**
	 * Main thread. Adds an empty session as the conversation's current trace and returns its id, after
	 * freeing the traces over the caps. trace_open applies the caps once more, through EvictOverCaps, once
	 * its trace is loaded and its memory counts.
	 */
	FString OpenSession(
		const FString& WorkspaceKey, const FString& ConversationKey, TArray<FMcpEvictedSession>& OutEvicted);
	FInsightsTraceSession* FindSession(const FString& Id) const;
	/** Frees the session and clears it as every conversation's current trace; false when there is no such session. */
	bool FreeSession(const FString& Id, const FString& Reason);
	/** Whether a conversation has the session as its current trace: any conversation, or only one with a client. */
	bool IsHeldAsCurrent(const FString& Id, bool bLiveOnly) const;
	/** Frees the least recently used traces over the caps, except the current traces of live conversations. */
	void EvictOverCaps(TArray<FMcpEvictedSession>& OutEvicted);
	/**
	 * Sets the call's Session: the conversation's current trace, else the only trace of its workspace, else none, with
	 * a hint when several are loaded. Changes no current trace: HandleToolsCall makes the workspace's only trace the
	 * conversation's current one once a tool has worked on it.
	 */
	void ResolveCurrentSession(FMcpToolContext& Context);
	/** The loaded traces of the workspace (of the conversation alone, without a workspace key), or of all. */
	TArray<FMcpSessionListing> ListSessions(const FMcpToolContext& Context, bool bAllWorkspaces) const;
	/** Whether a loaded trace belongs to the caller's workspace (or conversation, without a workspace key). */
	static bool IsOwnTrace(
		const FTraceSessionEntry& Entry, const FString& WorkspaceKey, const FString& ConversationKey);
	int32 CountLoadedSessions() const;
	void HandleMessage(FInputMessage& Message);

	void SendResponse(const TSharedPtr<FJsonObject>& Response);
	void SendError(const TSharedPtr<FJsonValue>& Id, int32 Code, const FString& Message);
	void LogToStderr(const FString& Message);

	void HandleRequest(const TSharedPtr<FJsonObject>& Request);
	void HandleInitialize(const TSharedPtr<FJsonValue>& Id, const TSharedPtr<FJsonObject>& Params);
	void HandleToolsList(const TSharedPtr<FJsonValue>& Id);
	void HandleToolsCall(const TSharedPtr<FJsonValue>& Id, const TSharedPtr<FJsonObject>& Params);
	void HandleNotification(const FString& Method);

	void SendToolResult(const TSharedPtr<FJsonValue>& Id, const FString& Text, bool bIsError);

	// Query handlers read the live session through a per-call FMcpToolContext built in HandleToolsCall.
	FMcpToolRegistry Registry;

	const EMcpServerMode Mode;
	const double ConversationGraceSeconds;
	const FMcpSessionLimits Limits;

	/** Compares keys exactly: FString's == and GetTypeHash ignore case, and paths on Linux and Mac don't. */
	template <typename ValueType>
	struct FExactKeyFuncs : BaseKeyFuncs<TPair<FString, ValueType>, FString>
	{
		static const FString& GetSetKey(const TPair<FString, ValueType>& Element)
		{
			return Element.Key;
		}
		static bool Matches(const FString& A, const FString& B)
		{
			return A.Equals(B, ESearchCase::CaseSensitive);
		}
		static uint32 GetKeyHash(const FString& Key)
		{
			return FCrc::StrCrc32(*Key);
		}
	};

	// Main thread only.
	TArray<TSharedRef<FMcpClient>> Clients;
	TMap<FString, FConversation, FDefaultSetAllocator, FExactKeyFuncs<FConversation>> Conversations;
	/** The loaded traces, by session id ("s1", "s2", ...; the number counts up for the life of the server). */
	TMap<FString, FTraceSessionEntry, FDefaultSetAllocator, FExactKeyFuncs<FTraceSessionEntry>> Sessions;
	int32 NextSessionNumber = 1;
	// The client whose message the main thread is handling.
	TSharedPtr<FMcpClient> CurrentClient;
	double LastTickSeconds = 0.0;

	std::atomic<int32> NumClients = 0;
	std::atomic<uint32> NextClientId = 1;

	// Signalled when a reader queues a message, closes its input, or a client is added.
	FEventRef InputEvent;

	// Guards the members below, which the reader threads and the main thread share.
	FCriticalSection InputLock;
	TArray<TSharedRef<FMcpClient>> NewClients;
	TArray<FInputMessage> PendingMessages;
	// The client, id and token of the message the main thread is handling; the token is null between messages.
	TSharedPtr<FMcpClient> RunningClient;
	TSharedPtr<FJsonValue> RunningRequestId;
	UE::Tasks::FCancellationToken* RunningRequestToken = nullptr;
};

/** Reads one line from stdin, without the newline. Returns false at EOF. */
bool ReadStdinLine(FString& OutLine);

/**
 * Writes one line to stdout and flushes it. Thread-safe: concurrent lines are never interleaved.
 * Returns false if stdout is closed.
 */
bool WriteStdoutLine(const FString& Line);

/** As WriteStdoutLine, for a line that is already UTF-8. Returns false if stdout is closed. */
bool WriteStdoutUtf8Line(const ANSICHAR* Utf8, int32 Length);

/**
 * Single-process mode (no arguments): serves the MCP client on this process's stdin/stdout,
 * without a daemon. Returns when stdin reaches EOF and every message read is handled.
 */
void RunStdioServer();
