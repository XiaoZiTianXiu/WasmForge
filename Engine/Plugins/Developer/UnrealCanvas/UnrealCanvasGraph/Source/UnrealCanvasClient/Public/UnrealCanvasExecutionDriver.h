// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "HttpFwd.h"
#include "UnrealCanvasRunRequest.h"

/**
 * Running one generation on the server, with no canvas document anywhere in sight.
 *
 * FUnrealCanvasRunCoordinator does the same six steps and is the parity reference for all of them -- but
 * it does them *to a document*: it holds an FUnrealCanvasBoardDoc per run, writes the `_pendingExecutions`
 * claim into it, appends the persisted result as a version, and saves. That is correct for the Slate
 * editor, where the JSON canvas IS the document. It is exactly wrong for a Canvas characteristic,
 * where the document is a `.uasset` the Canvas framework owns and the result lands in an
 * FValueStore, not in a `versions[]` array this plugin has any business writing.
 *
 * So this is the transport half on its own: mint -> execute -> poll -> claim -> ack, reporting
 * progress and handing back a result document it mints itself. Everything document-shaped -- the
 * recovery marker, the version write-back, the save -- is the caller's, because in the Canvas world
 * those three things are one framework call and not three.
 *
 * **Intended convergence.** These are two callers of one lifecycle, not two lifecycles.
 * FUnrealCanvasRunCoordinator should end up as `this driver + the document write-back`, which is a
 * mechanical refactor once the Canvas path has proven the split is the right one; it is deliberately
 * NOT done first, because the coordinator's headless suite is the only thing standing behind the
 * wire contract right now and rewriting the thing you are checking against loses the check.
 *
 * What it deliberately keeps from the coordinator, because these are contract and not style:
 *
 *  - **The execution id is minted here.** `/api/services/execute` answers with an SSE stream UE
 *    cannot read, so the handle has to exist before the request rather than come back from it.
 *  - **The execute POST is cancelled the moment the poll confirms registration.** Cancelling it does
 *    not cancel the generation; not cancelling it holds one connection per running node until that
 *    node finishes, and the per-host limit would starve the poll everything else depends on.
 *  - **Ack is last, after the caller has taken the result.** A crash between "the server has the
 *    outputs" and "the caller recorded them" has to stay recoverable, and an acked execution is gone.
 *  - **Cancel does not ack.** The cancel races the provider; an execution that finished in the
 *    instant before it landed still holds its outputs, and the registry expires them anyway.
 *
 * Game thread only, like everything it calls.
 */

/** What a finished (or failed) execution left behind. Handed to the caller exactly once. */
struct UNREALCANVASCLIENT_API FUnrealCanvasExecutionOutcome
{
	/** True only when the execution succeeded AND its outputs were claimed off the server and routed
	 *  onto pins. A generation that ran but whose outputs never reached this struct is a failure here,
	 *  because the caller's only other reading of it would be "succeeded with nothing". */
	bool bSuccess = false;

	/** Why it stopped, fit to show a user. Empty on success. A cancel reports false with a
	 *  cancellation message rather than an error -- the caller usually wants to say different words. */
	FText Error;

	/** True when the stop was this client asking for it. Distinguished from a failure because a
	 *  cancelled node should not paint red. */
	bool bCancelled = false;

	FString ExecutionId;

	/** The result document for this run: `{id, timestamp, files[], thumbnail?, bodyPreview?,
	 *  metadata{...}}` -- the shape a canvas version records. Minted here from the execution's
	 *  outputs rather than handed down by the server (see ParseExecutionStream), and kept whole
	 *  because readers keep adding to `metadata` and a field-by-field copy would quietly drop
	 *  whatever a document learns to carry next. */
	TSharedPtr<FJsonObject> Result;

	/**
	 * `metadata._outputValues`, parsed: pin NAME -> the values on that pin.
	 *
	 * A value is a local absolute path for a media output and a literal for a text one; which it is,
	 * is decided by looking at it, exactly as the web does. Always an array here even though the
	 * common case is a single value, because a multi-output run (`frames`) genuinely carries several
	 * and a scalar-only reading would silently keep the first.
	 */
	TMap<FString, TArray<FString>> OutputValues;

	/** `metadata._contentHashes`, parsed: pin ID -> full sha256. Keyed by ID where OutputValues is
	 *  keyed by NAME -- an asymmetry that is a fact about the existing documents, not a choice. */
	TMap<FString, FString> ContentHashes;

	/** The first value on a pin, or empty. The shape most callers want. */
	FString FindOutput(const FString& PinName) const;

	/** Parse `metadata` out of a RESULT DOCUMENT into the two maps -- the read half of what
	 *  BuildFromOutputs writes, and the way a version already ON a canvas is read back. Static and pure
	 *  so the mapping is testable with no server. */
	static void ParseResultDocument(const TSharedPtr<FJsonObject>& Result, FUnrealCanvasExecutionOutcome& OutOutcome);

	/**
	 * Read a finished execution's SSE body into this outcome: the terminal event, its outputs mapped
	 * onto the request's pins, and the result document that records them.
	 *
	 * The body is what `/api/services/execute` and `/api/services/attach` both answer with, buffered
	 * whole -- which is the one case UE's HTTP client handles well, because an execution that is
	 * ALREADY terminal has its stream closed by the server on the first state it publishes. A stream
	 * still in flight would arrive here truncated, so this is only ever asked once the poll has said
	 * the execution is done.
	 *
	 * Returns false and fills `Error` for a stream carrying `error`, no terminal event, or outputs
	 * that route to no pin. Never partially succeeds: an outcome that reports success has values on
	 * it, because "succeeded with nothing" is the reading that costs a user their generation.
	 */
	static bool ParseExecutionStream(
		const FString& SseBody,
		const FUnrealCanvasRunRequest& Request,
		const FString& ExecutionId,
		FUnrealCanvasExecutionOutcome& OutOutcome);

	/**
	 * An execution's raw `outputs` object -- schema key (`image`, `mesh`, `video`) to value -- mapped
	 * onto node pins and minted into a result document.
	 *
	 * Separate from the stream parse so the mapping is testable without an SSE body around it, and
	 * because the two fail differently: a stream that will not parse is a transport fault, while
	 * outputs that route to no pin is a request whose OutputPins do not describe what its schema
	 * emits. Both end the run, and telling them apart is the difference between retrying and fixing.
	 */
	static bool BuildFromOutputs(
		const TSharedPtr<FJsonObject>& Outputs,
		const FUnrealCanvasRunRequest& Request,
		const FString& ExecutionId,
		FUnrealCanvasExecutionOutcome& OutOutcome);
};

/** Progress and completion. Both optional; OnDone fires exactly once when set. */
struct FUnrealCanvasExecutionCallbacks
{
	/** Unset Progress means indeterminate -- genuinely different from 0.0, which is a determinate bar
	 *  at the start. PollStatus is the provider's own word for the phase ("queued", "in_progress"). */
	TFunction<void(TOptional<float> Progress, const FString& PollStatus)> OnProgress;

	TFunction<void(const FUnrealCanvasExecutionOutcome& Outcome)> OnDone;
};

class UNREALCANVASCLIENT_API FUnrealCanvasExecutionDriver : public TSharedFromThis<FUnrealCanvasExecutionDriver>
{
public:
	/**
	 * Dispatch one request and drive it to a result.
	 *
	 * Takes FUnrealCanvasRunRequest because that struct is already exactly the wire shape -- schema id,
	 * params, inputs, the output-pin mapping, the fingerprint, and the two `To*Json` bodies. Its
	 * document coupling lives entirely in its static `Build`, which this never calls: a Canvas
	 * characteristic fills the same fields from its own schema instead. One wire shape, two builders.
	 *
	 * The returned driver keeps itself alive until it finishes, so a caller that does not want to
	 * cancel can drop it on the floor. Returns a driver already finished (OnDone fired) for a request
	 * that is not valid, so there is no path where a caller is left waiting on nothing.
	 */
	static TSharedRef<FUnrealCanvasExecutionDriver> Start(FUnrealCanvasRunRequest Request, FUnrealCanvasExecutionCallbacks Callbacks);

	/**
	 * Take back an execution this process did not start -- the reopen path.
	 *
	 * Start minus the two steps that only make sense once: the id is given rather than minted, and
	 * there is no execute POST because the generation is already running (or already finished). From
	 * the first poll onwards it is the same driver on the same lifecycle, which is the point: recovery
	 * is not a second implementation of persist-and-ack, it is the same one entered later.
	 *
	 * `Request` is only ever read for its persist body, so it needs the output-pin mapping and the
	 * ids -- not the params or the inputs, which the server already has and which a caller that was
	 * not the dispatcher generally cannot reproduce. That is why this does not check `IsValid()`: an
	 * adopted request legitimately carries no params, and refusing it would refuse every recovery.
	 *
	 * A **done** execution needs no special handling here. It stays in the list until someone acks it,
	 * so the very next poll sees it, persists, and acks on the ordinary path. A **failed** one is
	 * reported and acked the same way.
	 */
	static TSharedRef<FUnrealCanvasExecutionDriver> Attach(
		const FString& ExecutionId, FUnrealCanvasRunRequest Request, FUnrealCanvasExecutionCallbacks Callbacks);

	/**
	 * What the server is still holding for one canvas.
	 *
	 * Here rather than at the caller because the route and the parse are this module's, and a second
	 * client hand-rolling the body is how the two ends drift. `CanvasId` empty asks for everything.
	 *
	 * Note what an entry does NOT prove: the list is the server's, so it names executions started by
	 * any client on any canvas it was told about. Deciding which of them are *yours* is the caller's
	 * job and is the part with a rule -- see FUnrealCanvasRunCoordinator::Adopt and UnrealCanvasPendingExecutions.
	 */
	static void ListExecutions(
		const FString& CanvasId,
		TFunction<void(bool bOk, const TArray<struct FUnrealCanvasExecutionSummary>& Summaries, const FText& Error)> OnDone);

	/**
	 * Ask the server to stop, and stop waiting. Idempotent, and safe before the execution has
	 * registered -- `/api/services/cancel` is a no-op for an id it has never heard of, so an
	 * execution cancelled inside its first half-second costs one harmless request rather than a
	 * special case here. Fires OnDone with bCancelled.
	 */
	void Cancel();

	/** The client-minted id, and the only name this process and the server share for this run. */
	const FString& GetExecutionId() const { return ExecutionId; }

	bool IsFinished() const { return bFinished; }

	/** The request as dispatched. Persist is built from it, so it outlives the execute POST. */
	const FUnrealCanvasRunRequest& GetRequest() const { return Request; }

	/** How often the executions list is polled. Half a second is the web's own progress cadence for
	 *  a poll-transport schema, so a chip moves at the same rate in both clients. */
	static constexpr float PollIntervalSeconds = 0.5f;

	/** Polls to wait for a dispatched execution to appear before giving up on it. `post_execute`
	 *  registers before it streams anything, so one poll should be enough; this is slack for a slow
	 *  first request, not a retry budget. */
	static constexpr int32 RegistrationPolls = 20;

	/** How many drivers are in flight. For tests and the debug dump. */
	static int32 NumActive();

	/** Cancel everything. What closing a project (or shutting the module down) does. */
	static void CancelAll();

private:
	friend class FUnrealCanvasExecutionPump;

	FUnrealCanvasExecutionDriver() = default;

	/** One poll's account of this run. Called by the pump for the summary whose id matches, and with
	 *  null when the whole poll saw nothing for this driver. */
	void Observe(const struct FUnrealCanvasExecutionSummary* Summary);

	void BeginClaim();
	void Finish(bool bSuccess, const FText& Message, bool bCancelled);

	FUnrealCanvasRunRequest Request;
	FUnrealCanvasExecutionCallbacks Callbacks;
	FString ExecutionId;

	/** The execute POST, held only so it can be cancelled once the poll confirms registration. Its
	 *  body is never read. */
	FHttpRequestPtr ExecuteRequest;

	/** True once the execution has been seen in the list. Also the flag that says "I cancelled the
	 *  execute stream myself", which is why the stream's failure callback consults it: a cancelled UE
	 *  request reports Unreachable and nothing at that layer can tell it from a dropped one. */
	bool bSeen = false;

	/** True for a driver that took over an execution rather than starting one. Only changes what the
	 *  "never turned up in the list" failure is allowed to say: a dispatch that never registers is
	 *  this client's own POST having failed, an adoption that never registers is an execution the
	 *  server has finished expiring, and blaming the wrong end sends the reader to the wrong log. */
	bool bAdopted = false;

	/** True while the persist POST is in flight, so the poll leaves this run alone. */
	bool bClaiming = false;

	bool bFinished = false;

	int32 PollsWithoutSighting = 0;
};
