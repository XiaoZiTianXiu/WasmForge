// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FUnrealCanvasBoardDoc;

/**
 * Canvas documents fetched by id, kept for the session.
 *
 * A canvas is not self-contained: a workflow or subgraph node draws its tiles from nodes in ANOTHER
 * canvas, so rendering one document means having several open. That makes "fetch a canvas by id"
 * a shared need rather than the graph view's private business, and it has to be shared to be
 * correct -- a face with eight tiles pointing at one child canvas must produce one HTTP request,
 * not eight, and re-entering a subgraph must not re-fetch what is already in hand.
 *
 * Requests coalesce per id: callers arriving while a fetch is in flight are queued and all fire
 * when it lands. A failed fetch caches nothing, so the next caller retries rather than inheriting
 * the failure forever.
 *
 * Read-only for now, and deliberately not a write path: saving goes back through the document's own
 * container, which is what owns the round-trip contract.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasBoardDocCache
{
public:
	/** Process-wide cache. Game thread only. */
	static FUnrealCanvasBoardDocCache& Get();

	/** The document if it is already loaded, else null. Never starts a fetch -- callers that can
	 *  render without it (a first frame, a thumbnail) use this and take the empty answer. */
	TSharedPtr<FUnrealCanvasBoardDoc> Find(const FString& CanvasId) const;

	/**
	 * The document, fetching it if needed. OnReady fires on the game thread exactly once -- inline
	 * and synchronously when the document is already cached, so a caller must be safe to be called
	 * back before Request returns.
	 *
	 * OnReady receives null when the fetch or the parse failed. The reason is logged rather than
	 * handed over: every caller so far renders the same "nothing to show" either way, and inventing
	 * a per-caller error surface for a case that has one honest presentation is how a UI grows two
	 * of them.
	 */
	void Request(const FString& CanvasId, TFunction<void(TSharedPtr<FUnrealCanvasBoardDoc>)> OnReady);

	/** Drops everything. Used when the server URL or the project changes: canvas ids are scoped to a
	 *  server's storage, so a stale entry after a switch is a document from another project. */
	void Clear();

private:
	TMap<FString, TSharedPtr<FUnrealCanvasBoardDoc>> Documents;

	/** Callers waiting on an in-flight fetch, keyed by canvas id. The key's presence IS the
	 *  "already fetching" flag, so there is no second piece of state to keep in step. */
	TMap<FString, TArray<TFunction<void(TSharedPtr<FUnrealCanvasBoardDoc>)>>> Pending;
};
