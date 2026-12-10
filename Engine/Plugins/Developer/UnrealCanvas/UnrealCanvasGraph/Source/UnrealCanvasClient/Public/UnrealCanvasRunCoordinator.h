// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "HttpFwd.h"
#include "UnrealCanvasNodeRunState.h"
#include "UnrealCanvasRunRequest.h"
#include "UnrealCanvasRunStateStore.h"

class FUnrealCanvasBoardDoc;
class FUnrealCanvasNodeKindManifest;
class FUnrealCanvasResultCache;
class FUnrealCanvasServiceRegistry;
struct FUnrealCanvasResponse;

/**
 * One row of `POST /api/services/executions/list` -- the server's account of a tracked execution.
 *
 * This route is the *whole* channel between a running generation and this editor, which is not the
 * arrangement the web UI has. The web subscribes to `/api/services/execute`'s Server-Sent Events
 * stream and gets progress pushed to it; UE's HTTP client has no event-stream reader and buffers a
 * response until the connection closes, so for a four-minute generation the entire stream arrives
 * at once, four minutes after any of it was progress. Polling this list is therefore not a
 * simplification of the web's design, it is the only shape available -- and the two fields the web
 * never needed here (`poll_status`, `message`) were added to the route for exactly that reason.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasExecutionSummary
{
	FString ExecutionId;
	FString CanvasId;
	FString NodeId;
	FString SchemaId;

	/** The client-minted request digest. Present when the dispatcher sent one; the only thing that
	 *  can tell "this is the run I started" from "someone else's run on the same node". */
	FString Fingerprint;

	/** "running" | "done" | "failed", exactly as the registry spells it. */
	FString Status;

	/** The provider's own word for the phase -- "queued", "in_progress", "finalizing". Running only. */
	FString PollStatus;

	/** Why it failed. Failed only. */
	FString Message;

	/** 0..1 when the schema reports progress. Unset is the common case and means indeterminate --
	 *  genuinely different from 0, which is a determinate bar at the start. */
	TOptional<float> Progress;

	double CreatedAtMs = 0.0;

	bool IsDone() const { return Status == TEXT("done"); }
	bool IsFailed() const { return Status == TEXT("failed"); }

	/** True for anything the coordinator should stop waiting on. Written as "not running" rather than
	 *  "done or failed" so a status this build has never heard of ends the wait instead of spinning
	 *  forever -- see ToRunState on the same choice from the other side. */
	bool IsTerminal() const { return IsDone() || IsFailed(); }

	/** Parses the route's `{ "executions": [ … ] }` payload. Separated from fetching so the mapping
	 *  is testable with no server: this is the one place a field-name change on the Rust side would
	 *  show up as a node that never leaves "queued". */
	static bool ParseList(const TSharedPtr<FJsonObject>& Root, TArray<FUnrealCanvasExecutionSummary>& OutSummaries, FText& OutError);

	/**
	 * The live node state this summary implies, for FUnrealCanvasRunStateStore.
	 *
	 * RunStartedAtMs is passed in rather than taken from `CreatedAtMs`, because the two answer
	 * different questions: the registry timestamps when the *server* registered the execution, and
	 * the node's timer should count from when the user pressed Run. On a re-adopted run they are the
	 * same thing, and passing it makes that a caller's decision rather than a hidden one.
	 */
	FUnrealCanvasNodeRunState ToRunState(double RunStartedAtMs) const;
};

/**
 * The three lookup tables every dispatch needs, bundled.
 *
 * Held by reference: the editor owns all three for the session, and copying a service registry per
 * run to pass it around would be the expensive way to say the same thing. Bundled because they are
 * only ever useful together -- a call site that has two of them and not the third cannot build a
 * request at all, so the compiler may as well say so.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasRunContext
{
	const FUnrealCanvasNodeKindManifest& Manifest;
	const FUnrealCanvasServiceRegistry& Registry;
	const FUnrealCanvasResultCache& Cache;

	/**
	 * The three process-wide caches, bundled.
	 *
	 * Says nothing about whether they are *loaded* -- that is FUnrealCanvasRunLauncher's chained
	 * EnsureLoaded, and it stays there, because waiting is a decision about a user gesture and this
	 * is only the assembly. What it does is stop the assembly from being written twice: a chain
	 * dispatching its fourth node four minutes in has no caller's context to borrow, and re-deriving
	 * it from the same singletons is the only correct answer -- holding a struct of references across
	 * a generation would be vouching for a lifetime nothing here owns.
	 */
	static FUnrealCanvasRunContext FromCaches();
};

/**
 * Running nodes: dispatch, progress, cancel, persist, and the version that lands on the document.
 *
 * Explicitly **not** a port of the web's `executor.ts`. There is no scheduler here, no topological
 * order and no cache-key parity: this runs the node it is
 * asked to run and reports what happened. Everything it decides *before* the network -- which
 * schema, which input goes where, which output key belongs on which pin -- lives in
 * FUnrealCanvasRunRequest, which is a pure function and is checked against the real canvas corpus. What is
 * left here is the part that can only be tested against a server, kept as thin as that split allows.
 *
 * The lifecycle of one run, and why each step is where it is:
 *
 *  1. **Build** the request. A refusal here is a refusal to dispatch -- an unroutable reference
 *     image is a generation that succeeds and silently ignores half its inputs.
 *  2. **Mint** the `execution_id` client-side and POST `/api/services/execute` with it. The response
 *     is an SSE stream this client cannot read (see FUnrealCanvasExecutionSummary), so the id has to
 *     exist before the request rather than come back from it. The same id is stamped onto the node
 *     as a `_pendingExecutions` claim and written to disk -- the one part of a run that survives the
 *     process, and what makes step 6's window recoverable in the first place (UnrealCanvasPendingExecutions).
 *  3. **Poll** `/api/services/executions/list` on a ticker, once for every run in flight, matching
 *     on execution id. The first sighting confirms registration and the execute stream is cancelled
 *     -- it has nothing left to say, and holding it would cost one connection per running node.
 *  4. **Claim** on `done`: POST `/api/services/attach` and read the outputs off the terminal event of
 *     the stream step 3 cancelled -- the only channel they are ever delivered on -- then mint the
 *     result document from them. There is no route that does this for a client, and the one both
 *     clients used to POST to has never existed; see UnrealCanvasServiceRoutes.h. For an execution the poll
 *     has just called done, attach publishes one event and closes, so it is a short buffered request
 *     rather than the open-ended stream this client cannot read.
 *  5. **Record** it as a version on the node, drop the claim in the same mutation, and save. One
 *     write, so there is never a moment on disk where the result is recorded and the claim is still
 *     open -- that moment is the one that would let a reopen record the same result twice.
 *  6. **Ack** -- last, and only after the save. Acking earlier would re-open the window this whole
 *     arrangement closes: a crash between "the server has the outputs" and "the document knows
 *     about them" has to stay recoverable, and an acked execution is gone.
 *
 * Live state goes to FUnrealCanvasRunStateStore, never into the document. A canvas the user is only
 * looking at must not be dirtied by a generation ticking a percentage.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasRunCoordinator
{
public:
	/** Process-wide. Game thread only, like everything it calls. */
	static FUnrealCanvasRunCoordinator& Get();

	/**
	 * Dispatch one node.
	 *
	 * `CanvasPath` is root-first and ends at CanvasId; it is what lights the chip on every container
	 * above a node running inside a subgraph (see FUnrealCanvasRunStateStore). Empty means "the canvas on
	 * screen", which is the right answer for a top-level run.
	 *
	 * `External` is what a parent container wired into this canvas, and is `FUnrealCanvasExternalInputs::
	 * None()` for every run the user starts directly. It is passed through rather than stored,
	 * because the only thing that consumes it is the request this call builds -- see
	 * FUnrealCanvasExternalInputs for why it does not live on the document.
	 *
	 * Returns false with a reason fit to show a user, and having changed nothing, for: a document
	 * that cannot be saved, a node already running, and every refusal FUnrealCanvasRunRequest::Build makes.
	 */
	bool Start(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FString& CanvasId,
		const FString& NodeId,
		const FUnrealCanvasRunContext& Context,
		const TArray<FString>& CanvasPath,
		const FUnrealCanvasExternalInputs& External,
		FText& OutError);

	/**
	 * Ask the server to stop a run, and stop tracking it here.
	 *
	 * Deliberately does not ack. The cancel races the provider, and an execution that finished in the
	 * instant before the request landed still holds its outputs -- leaving it unacked destroys
	 * nothing, and the registry expires it. It does drop this node's `_pendingExecutions` claim,
	 * which is the opposite decision and the right one for the same reason: not acking is about not
	 * throwing work away, while the claim is a promise to finish, and the user just said stop. A
	 * cancel that came back after the next reopen as a version nobody asked for would be the run
	 * refusing to end.
	 */
	void Cancel(const FUnrealCanvasRunKey& Key);

	/** Cancel everything. What closing a project does. */
	void CancelAll();

	/**
	 * Re-adopt executions the server has for this canvas -- the reopen path.
	 *
	 * Recovery is nearly free because the server, not the client, owns the generation lifecycle: an
	 * editor restart loses the poll, not the run. What it *does* lose is the request that started it,
	 * so an adopted run re-Builds one from the node as it stands now and keeps its params only when
	 * the fingerprints still agree. They disagree when the node was edited mid-run, and recording
	 * edited params as `_executionParams` would make the version claim it was generated with settings
	 * it never saw -- so in that case the params are simply omitted and the outputs still land.
	 *
	 * Still-**running** executions are re-adopted unconditionally: whoever ends up holding one
	 * persists the same outputs onto the same node, so there is nothing to prove. A **terminal** one
	 * is claimed only when the node's `_pendingExecutions` marker names it -- a generation that
	 * finished during the restart, whose result would otherwise be dropped on the floor. Anything
	 * terminal that this editor cannot prove it started is left for its owner. See
	 * UnrealCanvasPendingExecutions.
	 *
	 * OnDone reports how many runs were adopted, so a caller can say "resumed 2 generations" rather
	 * than leaving the user to notice.
	 */
	void Adopt(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FString& CanvasId,
		const FUnrealCanvasRunContext& Context,
		const TArray<FString>& CanvasPath,
		TFunction<void(int32 NumAdopted)> OnDone = nullptr);

	bool IsRunning(const FUnrealCanvasRunKey& Key) const { return Runs.Contains(Key); }

	/** How many runs this coordinator is tracking. For the debug dump and for tests. */
	int32 NumActive() const { return Runs.Num(); }

	/**
	 * Every run in flight, as node -> execution id.
	 *
	 * The execution id is the point: it is the only name this editor and the server share for a
	 * generation, so a harness that has it can cross-check the node's chips against
	 * `/api/services/executions/list` instead of believing the UI's account of itself. Empty on an
	 * idle editor, which is what keeps it off the debug channel entirely.
	 */
	TMap<FUnrealCanvasRunKey, FString> GetActiveExecutions() const;

	/** Fired once per run when it stops, for any reason. `bSuccess` is true only when a version
	 *  reached the document; a cancel reports false with a cancellation message, not an error. */
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnRunFinished, const FUnrealCanvasRunKey& /*Key*/, bool /*bSuccess*/, const FText& /*Message*/);
	FOnRunFinished& OnRunFinished() { return FinishedEvent; }

	/**
	 * Append a persisted result document to a node as its newest, active version.
	 *
	 * Static and document-only so the write-back is testable with no server and no run: this is the
	 * step that decides whether a finished generation is visible, and getting it wrong shows up as a
	 * node that generated something and still looks empty.
	 *
	 * The version **is** the result document plus `type: "result"` -- copied whole rather than field
	 * by field, because `metadata` carries `_outputValues`, `_contentHashes` and `_executionParams`
	 * and both clients keep adding to that map. A field-by-field copy would quietly drop whatever the
	 * server learns to write next.
	 *
	 * `results[]` is deliberately left alone. The web's in-memory node has both arrays, but a canvas
	 * is *saved* with `results: []` and repopulated on load from the on-disk index -- which the
	 * persist route has already written. All 2897 nodes of the 332-canvas reference corpus carry an
	 * empty `results`, so writing one here would put bytes in the document that the other client
	 * strips on its next save.
	 */
	static bool AppendResultVersion(
		FUnrealCanvasBoardDoc& Doc,
		const FString& NodeId,
		const TSharedPtr<FJsonObject>& Result,
		FText& OutError);

	/**
	 * Clear every `_pendingExecutions` entry that is BOTH ours and unknown to the server. Returns the
	 * ids actually cleared -- empty means the document was not touched. Does not save; the caller
	 * schedules that.
	 *
	 * Static and set-driven so the one operation here that can destroy a claim is testable with no
	 * server, no run and no editor -- the same reason `AppendResultVersion` is. The failure worth
	 * having a test for is not "a dead marker survived", it is "a live one did not": see
	 * `ForgetDeadMarkers` for why `LiveIds` being empty is normal rather than damning, and why
	 * `OwnedIds` is the only thing standing between this sweep and the other client's claims.
	 */
	static TArray<FString> SweepDeadMarkers(
		FUnrealCanvasBoardDoc& Doc,
		const TSet<FString>& OwnedIds,
		const TSet<FString>& LiveIds);

	/** How often the executions list is polled, in seconds. Half a second is the web's own progress
	 *  cadence for a poll-transport schema, so a chip moves at the same rate in both clients. */
	static constexpr float PollIntervalSeconds = 0.5f;

	/** Polls to wait for a dispatched execution to appear in the list before giving up on it.
	 *  `post_execute` registers before it streams anything, so one poll should be enough; this is
	 *  slack for a slow first request, not a retry budget. */
	static constexpr int32 RegistrationPolls = 20;

private:
	FUnrealCanvasRunCoordinator() = default;

	struct FActiveRun
	{
		FUnrealCanvasRunKey Key;
		FString ExecutionId;
		TArray<FString> CanvasPath;
		TSharedPtr<FUnrealCanvasBoardDoc> Doc;

		/** What was dispatched, and what persist is built from. On an adopted run this is rebuilt from
		 *  the node and may carry no Params -- see Adopt. */
		FUnrealCanvasRunRequest Request;

		double StartedAtMs = 0.0;

		/** The execute POST, held only so it can be cancelled once the poll confirms registration.
		 *  Its body is never read. */
		FHttpRequestPtr ExecuteRequest;

		/** True once the execution has been seen in the list. Also the flag that says "I cancelled the
		 *  execute stream myself", which is why the stream's failure callback consults it: a cancelled
		 *  UE request reports Unreachable and nothing at that layer can tell it from a dropped one. */
		bool bSeen = false;

		/** True while the persist POST is in flight, so the poll leaves the run alone. */
		bool bPersisting = false;

		int32 PollsWithoutSighting = 0;
	};

	void EnsureTicker();
	bool Tick(float DeltaTime);

	void OnPollResponse(const FUnrealCanvasResponse& Response);
	void OnExecuteResponse(const FUnrealCanvasResponse& Response, FUnrealCanvasRunKey Key);
	void OnPersistResponse(const FUnrealCanvasResponse& Response, FUnrealCanvasRunKey Key);
	void OnAdoptResponse(const FUnrealCanvasResponse& Response);

	/** The run stopped badly. `bAckExecution` is true only when the *execution* failed -- when the
	 *  failure was ours (persist, write-back, save), the outputs are still on the server and acking
	 *  them would throw away work that a retry could still claim. */
	void Fail(const FUnrealCanvasRunKey& Key, const FText& Error, bool bAckExecution);

	void Finish(const FUnrealCanvasRunKey& Key, bool bSuccess, const FText& Message);

	void BeginPersist(const FUnrealCanvasRunKey& Key);
	static void Ack(const FString& ExecutionId);

	/** Drop this run's `_pendingExecutions` claim and schedule the write. For the paths that end an
	 *  execution outright -- ack and cancel. Persist clears its own, in the same write as the version;
	 *  see OnPersistResponse for why that pairing has to be atomic. */
	void ForgetMarker(const FActiveRun& Run);

	/**
	 * Drop claims this process wrote that name executions the server has never heard of.
	 *
	 * Markers leak: a dispatch made while the server was down never registers and never acks, so
	 * its claim is written and nothing ever takes it away. `Adopt` already has the list of what the
	 * server is tracking for this canvas, so the sweep is free there.
	 *
	 * **Only ids in `DispatchedIds` are eligible**, and that restriction is the whole design rather
	 * than caution. `Adopt` asks for one canvas (`{"canvas_id": ...}`), so an EMPTY list is not
	 * evidence of anything -- it is the ordinary answer for any canvas with nothing running, which is
	 * nearly all of them. A sweep that treated "absent from this list" as "dead" would therefore
	 * delete every marker on every canvas it opened, including the web UI's, including ones the web
	 * wrote against a *different* server (both clients run here on different ports). That is
	 * not tidying, it is destroying another client's only record of a paid generation -- the exact
	 * loss this whole marker exists to prevent. `DispatchedIds` narrows it to the one case this editor
	 * can actually judge: an id it minted itself, in this process, that the server does not have.
	 *
	 * Residual leak, accepted and named: a claim leaked by a *previous* Slate session is not in the
	 * set and is never swept here. It is inert -- the web's own scan drops a marker whose execution is
	 * absent (`generationRecovery.ts`, "Marker outlived its registry entry") without surfacing
	 * anything to the user -- so the cost is a stale key, against a sweep that cannot tell that key
	 * from a live claim.
	 *
	 * Self-healing rather than scheduled: a canvas with no dead markers of ours writes nothing, so
	 * opening one still costs zero writes, and a canvas with them is cleaned once and stays clean.
	 */
	void ForgetDeadMarkers(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const TArray<FUnrealCanvasExecutionSummary>& Summaries);

	TMap<FUnrealCanvasRunKey, FActiveRun> Runs;

	/**
	 * Execution ids THIS process minted, still carrying a `_pendingExecutions` claim somewhere.
	 *
	 * The provenance record that makes `ForgetDeadMarkers` safe: it is the only way to tell a claim
	 * this editor wrote from one the web UI wrote, once both are just entries in the same array in
	 * the same document. An id joins at dispatch and leaves wherever its marker is cleared, so the
	 * set is empty on an idle editor and bounded by the dispatches that leaked.
	 *
	 * Deliberately NOT populated by `Adopt`: a re-adopted execution's claim was written by some other
	 * process -- a previous session here, or the web -- and this one has no standing to judge it.
	 */
	TSet<FString> DispatchedIds;

	FTSTicker::FDelegateHandle TickerHandle;

	/** One list request at a time. Without this a slow server turns a 0.5s ticker into a queue of
	 *  identical requests that all land at once. */
	bool bPollInFlight = false;

	FOnRunFinished FinishedEvent;

	/** Adopt's pending work, so its response handler can rebuild runs it has no other way to reach.
	 *  One at a time: adoption happens on canvas open, and a second open supersedes the first. */
	struct FPendingAdopt
	{
		TSharedPtr<FUnrealCanvasBoardDoc> Doc;
		FString CanvasId;
		TArray<FString> CanvasPath;
		const FUnrealCanvasNodeKindManifest* Manifest = nullptr;
		const FUnrealCanvasServiceRegistry* Registry = nullptr;
		const FUnrealCanvasResultCache* Cache = nullptr;
		TFunction<void(int32)> OnDone;
	};
	TOptional<FPendingAdopt> PendingAdopt;
};
