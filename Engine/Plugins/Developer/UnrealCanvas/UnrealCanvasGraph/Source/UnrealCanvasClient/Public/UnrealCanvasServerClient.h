// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HttpFwd.h"

/**
 * The server's HTTP client.
 *
 * The server owns generation, storage and every fact about the product's node kinds and
 * services. This editor is its second client, next to the web UI -- so anything this file fetches
 * is something the editor deliberately does NOT know on its own.
 *
 * No Slate, no editor: this lives in UnrealCanvasClient so automation tests and commandlets can use it,
 * and so UnrealCanvasBridge can eventually consume it instead of keeping its own copy of the same calls.
 */

/** Why a request failed. Callers branch on this; the message is for humans. */
enum class EUnrealCanvasRequestError : uint8
{
	/** No failure. */
	None,

	/**
	 * The request never reached a server: connection refused, DNS failure, timeout.
	 *
	 * Kept distinct from every other failure because it is the one with a user action attached
	 * ("the server isn't running") and the one users hit most. In the web UI, a bare "Failed to fetch"
	 * sent people debugging their canvas instead of starting the server. Anything user-facing should
	 * say the server is unreachable and name the URL.
	 */
	Unreachable,

	/** A server answered with a non-2xx status. StatusCode and Body carry its side of the story. */
	HttpStatus,

	/** A 2xx response whose body was not the JSON shape the caller asked for. */
	BadResponse,

	/** Cancelled, or issued while the module was shutting down. */
	Cancelled,
};

/** One request's outcome. Body is kept raw -- see FUnrealCanvasBoardDoc on why re-serialising loses fields. */
struct FUnrealCanvasResponse
{
	bool bSuccess = false;
	EUnrealCanvasRequestError Error = EUnrealCanvasRequestError::None;

	/** 0 when nothing answered (Unreachable), otherwise the HTTP status. */
	int32 StatusCode = 0;

	/** Raw response body, exactly as received. */
	FString Body;

	/** Parsed body, when the request asked for JSON and it parsed. */
	TSharedPtr<FJsonObject> Json;

	/** Human-readable failure, naming the URL and the cause. Empty on success. */
	FText ErrorText;
};

DECLARE_DELEGATE_OneParam(FOnUnrealCanvasResponse, const FUnrealCanvasResponse&);

/** One row of GET /api/canvases. */
struct FUnrealCanvasBoardListItem
{
	FString CanvasId;
	FString Name;

	/** File mtime in ms. Unset when the server could not read it -- distinct from 0, which would be
	 *  the epoch. Render an unset value as "unknown", never as a date. */
	TOptional<uint64> UpdatedAtMs;

	/** True when this canvas is hidden from other users' listings. */
	bool bPrivate = false;

	bool bCanChangeVisibility = false;
};

class UNREALCANVASCLIENT_API FUnrealCanvasServerClient
{
public:
	/** Process-wide client. Safe from the game thread only. */
	static FUnrealCanvasServerClient& Get();

	/**
	 * Base URL, no trailing slash, e.g. "http://localhost:7777".
	 *
	 * Resolved once, in order: `-UnrealCanvasServerUrl=<url>` on the command line, the UNREALCANVAS_SERVER_URL
	 * environment variable, then http://localhost:7777. The default is only ever right by luck --
	 * the server binds an ephemeral port when 7777 is taken and announces it in its ready event,
	 * which is what SetBaseUrl exists for. UnrealCanvasBridge already parses that event, so
	 * in an editor session that launched the server it should push the real URL in here.
	 */
	const FString& GetBaseUrl() const { return BaseUrl; }

	/** Overrides the resolved base URL. A trailing slash is stripped so path joining stays exact. */
	void SetBaseUrl(const FString& InBaseUrl);

	/**
	 * The launcher's push: UnrealCanvasBridge parses the ready event of the
	 * server it spawned and hands the ACTUAL bound URL here -- the ephemeral port
	 * the default above only guesses at. An explicit `-UnrealCanvasServerUrl=` /
	 * UNREALCANVAS_SERVER_URL still wins: someone aiming the editor at a specific
	 * server outranks the sidecar's self-report, which is what makes the test
	 * rigs (own server, own port) keep working inside a bridge-launched editor.
	 */
	void AdoptLaunchedServerUrl(const FString& InBaseUrl);

	/** Whether the base URL was pinned by `-UnrealCanvasServerUrl=` / UNREALCANVAS_SERVER_URL
	 *  — the state in which AdoptLaunchedServerUrl refuses. */
	bool HasExplicitBaseUrl() const { return bExplicitBaseUrl; }

	/** GET a JSON endpoint. Path is server-relative and must start with '/', e.g. "/api/canvases".
	 *  OnDone fires on the game thread, exactly once, success or failure. */
	void GetJson(const FString& Path, FOnUnrealCanvasResponse OnDone);

	/**
	 * Blocking GET. **Automation tests and commandlets only** -- it pumps the HTTP manager in a
	 * loop, so calling it from the game thread freezes the editor for the whole request.
	 */
	FUnrealCanvasResponse GetJsonBlocking(const FString& Path, float TimeoutSeconds = 15.f);

	/**
	 * POST a JSON body and read a JSON reply. Path is server-relative and must start with '/'.
	 * OnDone fires on the game thread, exactly once, success or failure.
	 *
	 * Note the wire convention this is used against: `/api/services/<route>` takes **snake_case** request
	 * fields (`schema_id`, `canvas_id`, `execution_id`) while the result documents it hands back are
	 * camelCase. They are different things -- a route's own request shape versus the canvas schema --
	 * and they meet here, so a caller assembling a body cannot assume either style applies to both.
	 */
	void PostJson(const FString& Path, const FString& Body, FOnUnrealCanvasResponse OnDone);

	/** Blocking POST. Same caveat as GetJsonBlocking -- automation tests and commandlets only. */
	FUnrealCanvasResponse PostJsonBlocking(const FString& Path, const FString& Body, float TimeoutSeconds = 30.f);

	/**
	 * PUT a JSON body and read a JSON reply. Path is server-relative and must start with '/'.
	 * OnDone fires on the game thread, exactly once, success or failure.
	 *
	 * Used for whole-document writes -- `PUT /api/canvas/{id}` replaces the file. There is
	 * deliberately no blocking counterpart: a canvas is up to a few megabytes and saving is not
	 * something the editor may freeze on, so every caller has to be prepared to finish later.
	 */
	void PutJson(const FString& Path, const FString& Body, FOnUnrealCanvasResponse OnDone);

	/**
	 * POST whose response is deliberately not read as JSON and not waited on for meaning.
	 *
	 * This exists for one route. `/api/services/execute` answers with a Server-Sent Events stream that
	 * stays open for the whole generation, and UE's HTTP client has no event-stream reader -- it
	 * buffers a response until the connection closes, so a four-minute generation is a four-minute
	 * request whose body arrives in one piece, long after any of it could have been progress. The run
	 * coordinator therefore mints its own `execution_id`, fires this, and learns everything else by
	 * polling `/api/services/executions/list`.
	 *
	 * **Cancel the returned request once the execution has been confirmed another way.** Cancelling it
	 * does not cancel the generation: `post_execute` detaches the work into its own task and
	 * `execution_sse` treats a departed subscriber as "client went away; the entry keeps living". Not
	 * cancelling it holds one connection per running node for the length of that node's generation, and
	 * the per-host connection limit would eventually starve the poll everything else depends on.
	 *
	 * OnDone still fires exactly once, and a 2xx counts as success with the raw body in `Body` and no
	 * `Json`. A cancelled request reports Unreachable -- nothing at this layer can tell a deliberate
	 * cancel from a dropped connection, so the caller has to remember that it cancelled.
	 */
	FHttpRequestPtr PostStream(const FString& Path, const FString& Body, FOnUnrealCanvasResponse OnDone);

	/**
	 * POST a JSON body and read the reply as raw bytes.
	 *
	 * `FUnrealCanvasResponse::Body` is an FString built by `GetContentAsString`, which decodes the payload
	 * as text -- fine for JSON and destructive for anything else, so a route that answers with image
	 * bytes cannot go through the JSON path at all. Kept as a separate entry point rather than a flag
	 * on `PostJson` because the two hand back different things and a caller has to know which.
	 *
	 * OnDone fires on the game thread, exactly once. On failure the byte array is empty and the text
	 * names the URL and the cause, same as everywhere else here.
	 */
	void PostForBytes(
		const FString& Path,
		const FString& Body,
		TFunction<void(bool bSuccess, const TArray<uint8>& Bytes, const FText& Error)> OnDone);

	/** GET /api/meta/node-kinds, parsed. OutManifest is only touched on success. */
	void FetchNodeKindManifest(TFunction<void(bool bSuccess, class FUnrealCanvasNodeKindManifest&& Manifest, const FText& Error)> OnDone);

	/** GET /api/services/registry, parsed. The registry is only handed over on success. */
	void FetchServiceRegistry(TFunction<void(bool bSuccess, class FUnrealCanvasServiceRegistry&& Registry, const FText& Error)> OnDone);

	/**
	 * GET /api/project -> `strictApproval`.
	 *
	 * False when there is no active project, and false when the field is absent: approval status is
	 * advisory unless a project turns the gate on, which is the web's own default (`registryHelpers.ts`
	 * treats a missing project as permissive). Reporting it as strict instead would make every
	 * Unreviewed model read as unrunnable on a machine with no project configured.
	 */
	void FetchStrictApproval(TFunction<void(bool bSuccess, bool bStrictApproval, const FText& Error)> OnDone);

	/** GET /api/canvases. Child canvases (subgraphs, snapshots) are already filtered out server-side. */
	void FetchCanvasList(TFunction<void(bool bSuccess, TArray<FUnrealCanvasBoardListItem>&& Canvases, const FText& Error)> OnDone);

	/** GET /api/canvas/{id}. Hands back the RAW document -- the round-trip contract starts here. */
	void FetchCanvasDocument(const FString& CanvasId, TFunction<void(bool bSuccess, const FString& Json, const FText& Error)> OnDone);

	/**
	 * GET /api/project -> the storage roots, in the server's own read order.
	 *
	 * Unreal Canvas's storage is a layer stack, not a path: the server reads layer 0 first and falls through
	 * to the overlays below it. Handing the same ordered list to FUnrealCanvasResultCache is what makes a
	 * result written against an overlay resolve here exactly as it does in the web UI.
	 *
	 * When there is no active project the server answers this route with a literal `null` even though
	 * it is happily reading and writing a real store, so this falls back to `/api/config/paths`. That
	 * fallback is complete rather than partial: the layer stack is configured *by* the project config,
	 * so a server with no project config has exactly one root and nothing is being left out.
	 */
	void FetchStorageRoots(TFunction<void(bool bSuccess, TArray<FString>&& Roots, const FText& Error)> OnDone);

	/** Parses a /api/canvases payload. Separated from fetching so it is testable with no server. */
	static bool ParseCanvasList(const TSharedPtr<FJsonObject>& Root, TArray<FUnrealCanvasBoardListItem>& OutCanvases, FText& OutError);

	/** Parses /api/project's storage block into read-order roots. Separated from fetching for the
	 *  same reason, and because the layer-order rule is the part actually worth asserting. */
	static bool ParseStorageRoots(const TSharedPtr<FJsonObject>& Root, TArray<FString>& OutRoots, FText& OutError);

	/** Parses `/api/config/paths` -> `storageProjectRoot`, the developer-mode answer to the same
	 *  question. One root, never a stack -- see FetchStorageRoots on why that is the whole answer. */
	static bool ParseStorageRootFromPaths(const TSharedPtr<FJsonObject>& Root, TArray<FString>& OutRoots, FText& OutError);

	/** Joins BaseUrl and Path without producing "//" or swallowing a segment. Public because
	 *  viewers need absolute URLs for things this client does not fetch itself -- blob bytes and
	 *  display proxies stream straight into a texture rather than through FUnrealCanvasResponse. */
	FString BuildUrl(const FString& Path) const;

private:
	FUnrealCanvasServerClient();

	FString BaseUrl;

	/** True when the URL came from the command line or the environment -- the
	 *  two sources AdoptLaunchedServerUrl must not override. */
	bool bExplicitBaseUrl = false;
};
