// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Templates/Function.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Queue.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "HttpResultCallback.h"
#include "HttpRouteHandle.h"
#include "HttpServerRequest.h"
#include "Interfaces/IHttpRequest.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"
#include "Misc/Timespan.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "ToolsetRegistry/Toolset.h"

class FJsonObject;
class FJsonValue;
class FMCPClientToolsetSpec;
class IHttpRouter;

#define UE_API MCPCLIENTTOOLSET_API

namespace UE::ToolsetRegistry
{

/** Local child process backing the stdio transport. Defined in the .cpp. */
class FMCPStdioProcess;

/**
 * A toolset that connects to an external MCP (Model Context Protocol) server.
 *
 * Use the async factory Create() to construct an instance. Depending on the FConfig settings
 * the factory will use one of these startup paths:
 *   - Local stdio transport                 (Transport == Stdio)
 *   - OAuth 2.0 Authorization Code + PKCE   (bOAuth = true; HTTP transports only)
 *   - Streamable HTTP transport             (Transport == StreamableHTTP)
 *   - Legacy HTTP+SSE transport             (Transport == SSE, default)
 *
 * Transport options:
 *   Legacy SSE (MCP pre-2025-03-26):
 *     GET  /sse      - server->client event stream (long-lived)
 *     POST /message  - client->server JSON-RPC requests
 *
 *   Streamable HTTP (MCP 2025-03-26):
 *     POST {ServerUrl}  - single endpoint; response is application/json or text/event-stream
 */
class FMCPClientToolset : public FToolset, public TSharedFromThis<FMCPClientToolset>
{
	// Spec reaches the private static helpers below directly so they can be unit-tested
	// without going through the HTTP/OAuth orchestration.
	friend class ::FMCPClientToolsetSpec;

public:
	/** Configuration for one MCP server connection. */
	struct FConfig
	{
		/** Display name used as the toolset name in the registry. */
		FString Name;
		/** Human-readable description of the toolset, surfaced to the AI as context.
		 *  Falls back to a generic line naming the server if empty; see BuildToolsetDescription. */
		FString Description;
		/** Base URL of the server, e.g. "http://localhost:3000". */
		FString ServerUrl;
		/** Optional API key sent as "Authorization: Bearer <ApiKey>". */
		FString ApiKey;

		/** Wire transport. Mutually exclusive by construction. */
		enum class ETransport : uint8 { SSE, StreamableHTTP, Stdio };
		ETransport Transport = ETransport::SSE;

		/** Use OAuth 2.0 Authorization Code + PKCE instead of a static API key. Auth axis,
		 *  orthogonal to Transport; only valid with the HTTP transports. */
		bool    bOAuth = false;
		/** OAuth 2.0 client ID (optional - leave empty for dynamic client registration). */
		FString OAuthClientId;
		/** OAuth 2.0 scope string, e.g. "read:me offline_access". */
		FString OAuthScope;
		/** Local port for the OAuth callback listener. 0 = auto-scan 49152-49162;
		 *  non-zero = bind only that port (use when the OAuth app allowlists a fixed port). */
		int32 OAuthCallbackPort = 0;

		/** Executable path to launch. */
		FString ExePath;
		/** Command-line arguments. */
		TArray<FString> Args;

		/** Invoked when the synthetic "reconnect" tool is called, to re-establish a live-but-stale
		 *  connection - a toolset that's actually in backoff was never registered in the first
		 *  place, so this can't be called on one. Set by
		 *  UMCPClientToolsetSubsystem::TryConnectToolset. Unset outside that owner (e.g. in unit
		 *  tests), in which case the reconnect tool call returns an immediate error instead of
		 *  reconnecting anything. */
		TFunction<void()> OnReconnectRequested;

		/** Invoked after a mid-session (not the initial handshake) tools/list refresh updates
		 *  CachedSchema, so the owning subsystem can re-apply the schema through the registry
		 *  (recomputing tool filters, firing the registry's rebuild broadcasts) instead of the raw
		 *  cache write silently drifting out of sync with them. bWentToZero is true when the
		 *  refresh dropped a previously non-empty tool list to zero - treated as a connection
		 *  failure (unregistered and retried through the normal backoff loop) rather than a live
		 *  re-registration with an empty schema, since a toolset with no tools isn't useful and the
		 *  drop itself is the strongest available signal that something broke. Set by
		 *  UMCPClientToolsetSubsystem::TryConnectToolset; unset outside that owner, in which case a
		 *  mid-session schema change isn't reflected in the registry until some unrelated event
		 *  (register/unregister, RefreshTools, a tool-search toggle) rebuilds it anyway. */
		TFunction<void(bool bWentToZero)> OnMidSessionSchemaRefreshed;
	};

	/**
	 * Opaque tag used so MakeShared can invoke the private-intent constructor.
	 * Call Create() instead of constructing directly.
	 */
	struct FPrivateToken { explicit FPrivateToken() = default; };
	UE_API FMCPClientToolset(FPrivateToken, FConfig InConfig);
	UE_API virtual ~FMCPClientToolset();

	/**
	 * Async factory. Runs the appropriate startup sequence (OAuth -> handshake, or direct
	 * handshake), then resolves the future with the ready toolset or an error string.
	 */
	UE_API static TFuture<TValueOrError<TSharedPtr<FMCPClientToolset>, FString>> Create(FConfig Config);

	// FToolset interface
	UE_API virtual TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(
		const FString& ToolName, const FString& JsonInput, FToolCallContext Context) override;
	UE_API virtual UE::ToolsetRegistry::FToolsetJsonSchema GetJsonSchemaInternal() const override;
	UE_API virtual FString GetToolsetName()    const override;
	UE_API virtual FString GetToolsetVersion() const override;
	UE_API virtual FString GetToolsetDescription() const override;

	/** The _meta object of the server's most recent initialize result, or null when the server sent none. */
	UE_API TSharedPtr<const FJsonObject> GetServerMetadata() const;

protected:
	// The _meta object of the most recent initialize result. Replaced on each session reinitialization.
	TSharedPtr<const FJsonObject> ServerMetadata;

private:
	// ---- SSE connection ----
	void StartSSEConnection();
	bool OnSSETick(float DeltaTime);
	void OnSSEComplete(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnectedSuccessfully);
	void FlushSSEBuffer();
	void DispatchSSEEvent(const FString& EventType, const FString& Data);

	// ---- JSON-RPC helpers ----
	// NOTE: the Future returned by SendRequest / SendStreamableHTTPRequest may be fulfilled either
	// promptly (the HTTP handler resolved it) or much later (request was parked on a 401, refreshed,
	// then replayed). Any .Next() continuation MUST capture [WeakThis = AsWeak()] and Pin - never a
	// raw 'this' - because the toolset can be destroyed across that gap.
	TFuture<TSharedPtr<FJsonObject>> SendRequest(const FString& Method, TSharedPtr<FJsonObject> Params);
	// Dispatches like SendRequest, but with auth-retry-on-401 disabled (stdio has no auth-retry
	// concept either way). For a request minted from inside an auth-recovery completion itself
	// (e.g. the post-refresh tools/list), where a second 401 must fail cleanly rather than kick
	// off another refresh - see BeginTokenRefreshIfNeeded.
	TFuture<TSharedPtr<FJsonObject>> SendRequestNoAuthRetry(const FString& Method, TSharedPtr<FJsonObject> Params);
	// Fires one SSE /message POST into an existing promise. bAllowAuthRetry guards a single
	// mid-session 401 -> refresh -> replay so a refreshed call can't loop on a second 401.
	void FireSSERequest(
		const FString& Method, TSharedPtr<FJsonObject> Params,
		TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise, bool bAllowAuthRetry);
	void RejectAllPendingRequests();
	// Fail Create with Stage and the server's error, if any. May destroy *this; callers must not touch members afterwards.
	void FailHandshake(const FString& Stage, const FString& ServerError = FString());
	// Resolve Create once and release the self-reference. May destroy *this; callers must not touch members afterwards.
	void CompleteHandshake(TValueOrError<TSharedPtr<FMCPClientToolset>, FString> Result);

	// ---- Pure helpers ----

	static constexpr double ProactiveRefreshWindowMinutes = 5.0;
	static constexpr int32  TokenExpirySkewSeconds        = 60;
	static constexpr int32  OAuthTokenKeySize             = 32;
	// Cap on how much of a failure response body TruncatedBodyForLog keeps.
	static constexpr int32  MaxLogBodyBytes               = 500;

	// True when the token expires within RefreshWindow of Now (including the already-expired case).
	static bool ShouldProactivelyRefresh(const FDateTime& ExpiresAt, const FDateTime& Now, const FTimespan& RefreshWindow)
	{
		return (ExpiresAt - RefreshWindow) <= Now;
	}

	// A request with a session ID must reinitialize after HTTP 404 regardless of the response body.
	static bool IsSessionExpired(int32 ResponseCode, int32 JsonRpcErrorCode, bool bSessionNotFound, bool bHasSessionId = false)
	{
		return ResponseCode == 404 && (bHasSessionId || JsonRpcErrorCode == -32000 || bSessionNotFound);
	}

	// True when Port is a fixed, caller-specified OAuth callback port (non-zero); 0 means auto-scan.
	static bool UseFixedOAuthPort(int32 Port)
	{
		return Port != 0;
	}

	// What a failed HTTP response body says, decoded once.
	struct FFailedResponseBody
	{
		// A JSON-RPC 2.0 error object, the only shape whose message the caller may see.
		TSharedPtr<FJsonObject> ErrorResponse;
		// error.code even without "jsonrpc":"2.0"; 0 when absent.
		int32 JsonRpcErrorCode = 0;
		// The plain-text session-expiry signal some servers send.
		bool bSessionNotFound = false;
	};

	// Read the error object and session-expiry signal from a failed UTF-8 response body.
	static FFailedResponseBody ParseFailedResponseBody(const TArrayView<const uint8> Body);

	// UTF-8-decode Body for a log line, capped to a few hundred bytes; "<no body>" when empty.
	static FString TruncatedBodyForLog(const TArrayView<const uint8> Body);

	// Pop one complete event block from the front of Buffer at the blank-line delimiter.
	static bool ExtractSSEEventBlock(FString& Buffer, FString& OutBlock);

	// Parse one event block's event:/data: fields; multi-line data fields concatenate with LF per WHATWG SSE 9.2.
	static bool ParseSSEEventBlock(const FString& EventBlock, FString& OutEventType, FString& OutEventData);

	// AES-256-encrypt Plaintext and return a base64 blob; empty on failure.
	static FString EncryptTokenForStorage(const FString& Plaintext, const TArrayView<const uint8> Key);

	// Inverse of EncryptTokenForStorage; empty when the blob is malformed or the key is wrong.
	static FString DecryptTokenFromStorage(const FString& Base64Blob, const TArrayView<const uint8> Key);

	// Per-user AES key, persisted under UserSettingsDir; minted on first call.
	static TArray<uint8> LoadOrCreateOAuthTokenKey();

	// Bearer auth header from AccessToken (preferred) or ApiKey (fallback); empty when neither is set.
	static FString BuildAuthHeader(const FString& AccessToken, const FString& ApiKey);

	// LLM-visible toolset description; falls back to a generic line naming the server when empty.
	// When Instructions is non-empty, appends it (blank-line separated) so the server's
	// cross-tool preamble rides along in the description the agent sees.
	static FString BuildToolsetDescription(const FString& Description, const FString& Name, const FString& Instructions = FString());

	// Build an RFC 6749 Authorization Code + PKCE authorize URL. Shared by the browser launch and the
	// pre-redirect client-validation probe so both send an identically-shaped request.
	static FString BuildAuthorizeUrl(
		const FString& AuthEndpoint, const FString& ClientId, const FString& RedirectUri,
		const FString& Scope, const FString& State, const FString& CodeChallenge);

	// True when an authorize-endpoint probe body identifies a rejected client through an OAuth JSON error or an invalid-client HTML page.
	static bool IsClientRejectedByProbe(const FString& Body);

	// Per-server INI section name for OAuth token storage; non-alnum chars in ServerName become '_'.
	static FString GetOAuthConfigSection(const FString& ServerName);

	// Splice Data into ServerUrl (replacing the path) when Data is absolute; pass Data through otherwise.
	static FString ResolveSSEEndpointUrl(const FString& ServerUrl, const FString& Data);

	// Wrap an MCP tool result in the backend's {text: ...} envelope, joining text content items with LF.
	static FString MCPResultToString(TSharedPtr<FJsonObject> Result);

	// The caller-visible outcome of a tools/call response; Response is null when the transport got none.
	static TValueOrError<FString, FString> ToolCallResponseToResult(const TSharedPtr<FJsonObject>& Response);

	// The text of each MCP "text" content item in Result, in order.
	static TArray<FString> GetTextContent(const FJsonObject& Result);

	// error.message of a JSON-RPC error response, empty when it has none; unset when Response is not an error.
	static TOptional<FString> GetJsonRpcErrorMessage(const FJsonObject& Response);

	// Build the ToolsetRegistry schema envelope; qualifies tool names and strips backend-rejected
	// fields. When OutHasReconnectCollision is non-null, it's set to whether a real tool's
	// unqualified name collides (case-insensitively) with the synthetic "reconnect" tool - the
	// caller needs this to also suppress ExecuteToolInternal's local interception of that name, or
	// the real tool would be advertised but never actually reachable.
	static UE::ToolsetRegistry::FToolsetJsonSchema BuildSchemaFromMCPTools(
		const FString& Name, const FString& Description, const FString& Instructions,
		const TArray<TSharedPtr<FJsonValue>>& Tools,
		bool* OutHasReconnectCollision = nullptr);

	static bool IsValidTool(const TSharedPtr<FJsonValue>& Tool);

	// Extracts the tools array from a tools/list JSON-RPC response, rebuilds CachedSchema from
	// it, and logs the outcome once (Warning if the result is empty, Log otherwise) - shared by all
	// three transports' initial handshake and the post-refresh re-list. ContextLabel is appended
	// after "tool(s)" to distinguish the log line's origin, e.g. " over stdio"; pass an empty string
	// for none. When OutWentFromNonEmptyToZero is non-null, it's set to whether this call dropped a
	// previously non-empty tool count to zero (compared against LastKnownToolCount); the three
	// initial-handshake call sites have no meaningful "previous" state and pass nullptr. Also updates
	// bServerOwnsReconnectName from BuildSchemaFromMCPTools's collision output, so ExecuteToolInternal
	// stays in sync with whichever tool list this called last applied. Returns the tool count, or INDEX_NONE for an invalid response without changing the cache. Initial handshakes skip invalid tools when bSkipInvalidTools is true.
	// When OutServerError is non-null and the response is a JSON-RPC error, it is set to the server's message.
	int32 ApplyToolsListResult(const TSharedPtr<FJsonObject>& Response, const TCHAR* ContextLabel, bool* OutWentFromNonEmptyToZero = nullptr, bool bSkipInvalidTools = false, TOptional<FString>* OutServerError = nullptr);

	// SHA-256 digest of Msg into OutHash[32]; self-contained because FPlatformMisc::GetSHA256Signature isn't on every platform.
	static void ComputeSHA256(const uint8* Msg, uint32 MsgLen, uint8 OutHash[32]);

	// ---- Unified auth header (OAuth token > static API key > empty) ----
	FString GetAuthHeader() const;

	// ---- Streamable HTTP transport ----
	void StartStreamableHTTPHandshake();
	TFuture<bool> SendStreamableHTTPInitialized();
	TFuture<TSharedPtr<FJsonObject>> SendStreamableHTTPRequest(
		const FString& Method, TSharedPtr<FJsonObject> Params);
	// Separate auth and session retry flags prevent either recovery path from looping.
	void FireStreamableHTTPRequest(
		const FString& Method, TSharedPtr<FJsonObject> Params,
		TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise,
		bool bAllowAuthRetry, bool bAllowSessionRetry = true);

	// ---- Stdio transport ----
	void StartStdioHandshake();
	TFuture<TSharedPtr<FJsonObject>> SendStdioRequest(const FString& Method, TSharedPtr<FJsonObject> Params);
	void SendStdioNotification(const FString& Method);
	bool OnStdioTick(float DeltaTime);
	void HandleStdioLine(const FString& Line);
	void DecodeAndHandleStdioLine(const uint8* Data, int32 Len); // UTF-8-decode one framed line, then HandleStdioLine
	void OnStdioCompleted(int32 ReturnCode);
	bool OnStdioTimeout(float DeltaTime);
	void ShutdownStdio(); // stop tickers, kill child, join reader thread (called from the destructor)

	// ---- Mid-session recovery (coalesced retry: 401 -> token refresh; dead session -> reinit) ----
	enum class ERetryKind : uint8 { Auth, Session };

	// HTTP-completion hook. Returns true (request parked) when the response signals an auth or
	// dead-session failure we can recover from. Checks auth first (a session reinit sends
	// Authorization, so a dead token must be healed first). Session retry only triggers for streamable HTTP.
	bool TryEnqueueRecoveryRetry(
		int32 ResponseCode, int32 JsonRpcErrorCode, bool bSessionNotFound,
		bool bAllowAuthRetry, bool bAllowSessionRetry, int32 CapturedId,
		const FString& Method, TSharedPtr<FJsonObject> Params,
		TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise, bool bIsStreamable, const FString& RequestSessionId = FString());
	// Park a failed request tagged with Kind; kicks the matching coalesced recovery.
	// bOrigAllowAuthRetry/bOrigAllowSessionRetry are the original call's retry flags, carried
	// through so a later replay can't regain a kind the caller explicitly disabled (e.g.
	// SendRequestNoAuthRetry). See DrainRecoveryRetries.
	void EnqueueRecoveryRetry(
		ERetryKind Kind,
		const FString& Method, TSharedPtr<FJsonObject> Params,
		TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise, bool bIsStreamable,
		bool bOrigAllowAuthRetry, bool bOrigAllowSessionRetry);
	// Start a token refresh if one isn't already in flight; fails the Auth queue if we can't refresh.
	void BeginTokenRefreshIfNeeded();
	// Start a session re-initialize if one isn't already in flight; clears StreamableSessionId,
	// re-runs `initialize` + `notifications/initialized`, then drains the Session queue.
	void BeginSessionReinitIfNeeded();
	void CompleteSessionReinit(bool bSucceeded, const FString& ServerError = FString());
	// Replay every parked request matching Kind (success) or resolve them with a null result
	// (failure). Other-kind retries stay queued for their own recovery.
	void DrainRecoveryRetries(ERetryKind Kind, bool bRecoverySucceeded);

	// ---- OAuth 2.0 Authorization Code + PKCE ----
	void StartOAuthFlow();
	void OnOAuthDiscoveryComplete(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bSuccess);
	void AllocateOAuthPort();
	void RegisterOAuthClient();
	void OnOAuthClientRegistered(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bSuccess);
	void LaunchOAuthBrowser();
	bool HandleOAuthCallback(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);
	void ExchangeOAuthCode(const FString& Code);
	void OnOAuthTokenExchangeComplete(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bSuccess);
	bool OnOAuthTimeout(float DeltaTime);
	void FailOAuth(const FString& Reason);
	void TryRefreshToken();
	// Shared refresh_token grant POST used by both startup and mid-session refresh. Parses +
	// persists the new tokens on success, then invokes OnComplete(bRefreshed).
	void IssueRefreshTokenRequest(TFunction<void(bool bRefreshed)> OnComplete);
	// Parse a refresh response and store the new tokens. Returns true if a token was applied.
	bool ApplyRefreshedTokens(FHttpResponsePtr Response, bool bSuccess);
	// Allocate the callback port and either register the client (no client ID + RFC 7591), validate a
	// dynamically-registered client before redirecting, or launch the browser directly (user-configured
	// client ID). Shared tail of OnOAuthDiscoveryComplete and FallBackToBrowserAuth.
	void BeginBrowserAuthFlow();
	void ResetOAuthClientForPortChange();
	// Probe the authorize endpoint to confirm a dynamically-registered client_id is still accepted
	// before we send the user's browser there. A gateway that forgot/expired the registration answers
	// with "unknown client_id" in the browser and fires no callback, so validating first is the only
	// way to detect - and self-heal - that failure.
	void ValidateClientThenBrowser();
	// Probe completion: re-register on a rejected client (then launch), else launch with the cached one.
	void OnClientValidationComplete(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bSuccess);
	// Clear the dead refresh token and start a fresh browser-based OAuth flow.
	void FallBackToBrowserAuth();
	void SaveTokensToConfig();
	void LoadTokensFromConfig();

	// ---- Config / capabilities ----
	FConfig Config;
	FString ServerVersion;
	// Cross-tool instructions preamble from the server's initialize result (MCP
	// InitializeResult.instructions); folded into the toolset description so the
	// driving agent sees it. Empty when the server sends none. (UE-387783)
	FString ServerInstructions;

	// ---- SSE state ----
	struct FSSEStreamState
	{
		TQueue<TArray<uint8>, EQueueMode::Spsc> Queue;
	};

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> SSERequest;
	FTSTicker::FDelegateHandle SSETickerHandle;
	FString MessageEndpointUrl;
	FString SSEBuffer;
	TSharedPtr<FSSEStreamState, ESPMode::ThreadSafe> SSEStreamState;

	// ---- Streamable HTTP state ----
	FString StreamableSessionId;

	// ---- Stdio state ----
	// SPSC byte queue: reader thread (OnBytes) produces, game thread (OnStdioTick) consumes.
	struct FStdioStreamState
	{
		TQueue<TArray<uint8>, EQueueMode::Spsc> Queue;
	};
	TSharedPtr<FMCPStdioProcess>                       StdioProcess;
	TSharedPtr<FStdioStreamState, ESPMode::ThreadSafe> StdioStreamState;
	FTSTicker::FDelegateHandle                         StdioTickerHandle;
	FTSTicker::FDelegateHandle                         StdioTimeoutHandle;
	TArray<uint8>                                      StdioBuffer;
	// FPlatformTime::Seconds() of the last stdout byte; drives the inactivity watchdog in OnStdioTick.
	double                                             LastStdioActivitySeconds = 0.0;

	// ---- Request tracking ----
	int32 NextRequestId = 0;
	TMap<int32, TSharedPtr<TPromise<TSharedPtr<FJsonObject>>>> PendingRequests;
	TArray<TSharedPtr<TPromise<bool>>> PendingNotifications;

	// ---- Mid-session recovery coalescing ----
	struct FPendingRecoveryRetry
	{
		ERetryKind                                    Kind          = ERetryKind::Auth;
		FString                                       Method;
		TSharedPtr<FJsonObject>                       Params;
		TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise;
		bool                                          bIsStreamable = true;
		// The original call's retry flags; see DrainRecoveryRetries for why these are preserved.
		bool                                          bOrigAllowAuthRetry    = true;
		bool                                          bOrigAllowSessionRetry = true;
	};
	bool                          bAuthRefreshInFlight   = false;
	bool                          bSessionReinitInFlight = false;
	bool                          bSessionRecoveryFailed = false;
	uint64                        SessionRecoveryGeneration = 0;
	TArray<FPendingRecoveryRetry> PendingRecoveryRetries;

	// ---- Cached schema ----
	UE::ToolsetRegistry::FToolsetJsonSchema CachedSchema;
	// Tool count as of the last ApplyToolsListResult call; 0 before the first one. Lets that
	// function detect a mid-session drop from a previously non-empty list to zero.
	int32 LastKnownToolCount = 0;
	// Whether the server's own tool list has a real tool literally named "reconnect" (as of the
	// last ApplyToolsListResult call) - set from BuildSchemaFromMCPTools's collision output.
	// ExecuteToolInternal consults this so it never intercepts that name out from under a genuine
	// server tool of the same name.
	bool bServerOwnsReconnectName = false;

	// ---- Create() promise, fulfilled after handshake ----
	TSharedPtr<TPromise<TValueOrError<TSharedPtr<FMCPClientToolset>, FString>>> CreatePromise;
	TSharedPtr<FMCPClientToolset> Self;

	// ---- OAuth 2.0 state ----
	enum class EOAuthState : uint8 { Idle, Discovering, WaitingForCode, Exchanging, Complete };

	EOAuthState                OAuthState              = EOAuthState::Idle;
	// True when Config.OAuthClientId came from dynamic registration (freshly registered or restored
	// from cache) rather than the user's settings. Only a dynamic client is validated and re-registered
	// when the gateway rejects it; a user-configured client_id is trusted as-is and never overwritten.
	bool                       bClientIdFromDynamicRegistration = false;
	FString                    AccessToken;
	FString                    RefreshToken;
	FDateTime                  TokenExpiresAt;
	FString                    OAuthCodeVerifier;
	FString                    OAuthCSRFState;
	FString                    OAuthAuthEndpoint;
	FString                    OAuthTokenEndpoint;
	FString                    OAuthRegistrationEndpoint;
	int32                      OAuthRegisteredPort     = 0;
	int32                      OAuthLocalPort          = 0;
	TSharedPtr<IHttpRouter>    OAuthRouter;
	FHttpRouteHandle           OAuthRouteHandle;
	FTSTicker::FDelegateHandle OAuthTimeoutHandle;
};

} // namespace UE::ToolsetRegistry

#undef UE_API
