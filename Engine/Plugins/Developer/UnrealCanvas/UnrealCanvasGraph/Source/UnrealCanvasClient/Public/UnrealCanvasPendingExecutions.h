// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;

/**
 * The proof that an unfinished generation is *ours* to claim.
 *
 * The server owns the generation lifecycle, so a run outlives the client that started it: close
 * the editor mid-generation and the execution keeps going, still listed by
 * `/api/services/executions/list` when the editor comes back. Re-adopting a **running** one needs no
 * proof of ownership -- whoever ends up holding it will persist the same outputs onto the same node,
 * and the node is named in the summary.
 *
 * A **terminal** one is different, and the difference is the whole reason this file exists. A `done`
 * execution nobody has acked is a set of outputs sitting on the server waiting for exactly one client
 * to write them onto a node. Claiming one on sight would mean persisting another client's outputs
 * onto this node with this node's *current* params -- so before this, `FUnrealCanvasRunCoordinator::Adopt`
 * skipped every terminal entry, which is safe and loses the result: a generation that finished during
 * the ninety seconds an editor takes to restart was simply gone, and it was a paid one.
 *
 * The marker closes that. At dispatch the coordinator stamps the execution id onto the node it is
 * running, in the document, where it survives the process. On reopen a terminal execution named by
 * the node's own marker is provably this node's work and is claimed; one that is not is still skipped.
 *
 * ── Why this exact shape ─────────────────────────────────────────────────────────────────────────
 *
 * `params._pendingExecutions`, an array of `{executionId, fingerprint, innerNodeId}`, because that is
 * the shape the WEB already writes (`serviceExecution.ts`, `PENDING_EXECUTIONS_PARAM` in
 * `cacheKey.ts`). Inventing a second marker would have been easier and would have quietly broken the
 * thing this whole port is for: with one shared marker, a generation started in Slate can be
 * recovered by the web UI and one started in the web can be recovered by Slate, on the same canvas.
 * The underscore prefix is Unreal Canvas's private-param convention, which keeps it out of cache keys in the
 * web and out of the params sent to a provider here.
 *
 * `innerNodeId` is the generator that actually ran. It differs from the marker's own node only in the
 * web, which clones a subgraph per run and therefore has to stamp the *container* on the parent
 * canvas -- the clone's ids do not survive the run. Slate runs the child canvas in place, so the
 * marker lands on the generator itself and the two are equal. Written anyway, and read as written,
 * because the field is part of the shared contract and a web-authored marker will carry a different
 * value.
 *
 * An ARRAY rather than a single entry, also from the web's shape: one node can hold several
 * executions at once (`numOutputs` fan-out, a container running several children), and a marker that
 * could only remember the last would strand the rest.
 *
 * ── The lifetime rule ────────────────────────────────────────────────────────────────────────────
 *
 * An entry is written at dispatch and removed exactly where the execution stops being claimable.
 * There are three such places and no others:
 *
 * - the write-back, **in the same document mutation as the version** -- once the result is durably on
 *   the node there is nothing left to claim, and doing it in one write is what stops disk from ever
 *   holding the version and an open claim at once, which a reopen would read as "record this again";
 * - the ack, which tells the server the outputs are no longer needed;
 * - the cancel, because the user said stop.
 *
 * Everywhere else the marker deliberately stays, including the failures. A run that dies at persist
 * or at the save does not ack, and that execution is still claimable -- by a retry here or by the web
 * UI -- so dropping its marker would be the one action that made it unrecoverable.
 *
 * Markers do leak: a dispatch made while the server is down never registers and never acks, so
 * nothing ever takes its claim away. `FUnrealCanvasRunCoordinator::ForgetDeadMarkers` sweeps those on
 * reopen -- but ONLY the ones this process minted, which is a much narrower rule than it first looks
 * like it should be, for a reason worth knowing before touching it: nothing in the document records
 * who wrote an entry, and the reopen's executions list is fetched per canvas, so "absent from the
 * list" is the ordinary state of every marker on every idle canvas rather than evidence of death.
 * The alternative sweep -- prune whatever the list does not name -- deletes the web UI's claims, and
 * a claim is the only record that a paid generation is waiting to be collected. See the note on
 * `FUnrealCanvasRunCoordinator::DispatchedIds`.
 */
namespace UnrealCanvasPendingExecutions
{
	/** The param key, matching the web's `PENDING_EXECUTIONS_PARAM`. */
	UNREALCANVASCLIENT_API extern const TCHAR* const ParamKey;

	/** One stamped execution. */
	struct FEntry
	{
		FString ExecutionId;

		/** The request fingerprint at dispatch, so a claim can tell whether the node has been edited
		 *  since. Empty when the dispatching client did not record one. */
		FString Fingerprint;

		/** The node that actually ran. Equal to the marker's node for everything Slate dispatches; see
		 *  the note above for why the web's can differ. */
		FString InnerNodeId;
	};

	/** Every execution stamped on this node. Empty for a node with no marker, a malformed one, or no
	 *  params at all -- a marker is a hint, and a damaged hint must read as "nothing to claim" rather
	 *  than throw away the run that is asking. */
	UNREALCANVASCLIENT_API TArray<FEntry> Read(const TSharedPtr<FJsonObject>& NodeJson);

	/** The entry naming `ExecutionId`, or nullptr. */
	UNREALCANVASCLIENT_API const FEntry* Find(const TArray<FEntry>& Entries, const FString& ExecutionId);

	/**
	 * Stamp an execution onto a node, and mark the document dirty. Returns true when the document
	 * changed.
	 *
	 * Appends; an id already present is left alone rather than duplicated, so a re-entrant dispatch
	 * cannot grow the array without bound.
	 */
	UNREALCANVASCLIENT_API bool Record(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FEntry& Entry);

	/**
	 * Remove one stamped execution, and mark the document dirty. Returns true when the document
	 * changed.
	 *
	 * Removes the whole key when the last entry goes, rather than leaving an empty array behind. This
	 * is a divergence from the web, which writes `[]` -- 347 nodes of the reference corpus carry one
	 * -- and it is safe *because* of how the web reads it: `Array.isArray(raw) ? raw : []` makes an
	 * absent key and an empty array the same value, so neither client can tell them apart. Given they
	 * read identically, the smaller document wins.
	 */
	UNREALCANVASCLIENT_API bool Clear(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& ExecutionId);
}
