// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunCoordinator.h"

#include "Dom/JsonValue.h"
#include "Interfaces/IHttpRequest.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardSaveQueue.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasExecutionDriver.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasPendingExecutions.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasServerClient.h"
#include "UnrealCanvasServiceRegistryCache.h"
#include "UnrealCanvasServiceRoutes.h"
#include "Misc/Guid.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasRunCoordinator"

FUnrealCanvasRunContext FUnrealCanvasRunContext::FromCaches()
{
	return FUnrealCanvasRunContext{
		FUnrealCanvasManifestCache::Get().GetManifest(),
		FUnrealCanvasServiceRegistryCache::Get().GetRegistry(),
		FUnrealCanvasResultCache::Get() };
}

// ─────────────────────────────────────────────────────────────────────────────
// FUnrealCanvasExecutionSummary
// ─────────────────────────────────────────────────────────────────────────────

bool FUnrealCanvasExecutionSummary::ParseList(
	const TSharedPtr<FJsonObject>& Root,
	TArray<FUnrealCanvasExecutionSummary>& OutSummaries,
	FText& OutError)
{
	OutSummaries.Reset();

	if (!Root.IsValid())
	{
		OutError = LOCTEXT("ListNotJson", "The executions list did not answer with a JSON object.");
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Executions = nullptr;
	if (!Root->TryGetArrayField(TEXT("executions"), Executions) || !Executions)
	{
		OutError = LOCTEXT("ListNoArray", "The executions list is missing its `executions` array.");
		return false;
	}

	OutSummaries.Reserve(Executions->Num());
	for (const TSharedPtr<FJsonValue>& Entry : *Executions)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Entry.IsValid() || !Entry->TryGetObject(Object) || !Object)
		{
			continue;
		}

		FUnrealCanvasExecutionSummary Summary;
		Summary.ExecutionId = UnrealCanvasJson::ReadString(*Object, TEXT("execution_id"));
		if (Summary.ExecutionId.IsEmpty())
		{
			// An entry with no id cannot be matched to a run, so it cannot be acted on either.
			// Skipped rather than failing the whole parse: one malformed row must not blind the
			// coordinator to every other execution in flight.
			continue;
		}

		Summary.CanvasId = UnrealCanvasJson::ReadString(*Object, TEXT("canvas_id"));
		Summary.NodeId = UnrealCanvasJson::ReadString(*Object, TEXT("node_id"));
		Summary.SchemaId = UnrealCanvasJson::ReadString(*Object, TEXT("schema_id"));
		Summary.Fingerprint = UnrealCanvasJson::ReadString(*Object, TEXT("fingerprint"));
		Summary.Status = UnrealCanvasJson::ReadString(*Object, TEXT("status"));
		Summary.PollStatus = UnrealCanvasJson::ReadString(*Object, TEXT("poll_status"));
		Summary.Message = UnrealCanvasJson::ReadString(*Object, TEXT("message"));

		if (const TOptional<double> Progress = UnrealCanvasJson::ReadNumber(*Object, TEXT("progress")); Progress.IsSet())
		{
			Summary.Progress = static_cast<float>(Progress.GetValue());
		}
		Summary.CreatedAtMs = UnrealCanvasJson::ReadNumber(*Object, TEXT("created_at_ms")).Get(0.0);

		OutSummaries.Add(MoveTemp(Summary));
	}

	return true;
}

FUnrealCanvasNodeRunState FUnrealCanvasExecutionSummary::ToRunState(double RunStartedAtMs) const
{
	FUnrealCanvasNodeRunState State;
	State.RunStartedAtMs = RunStartedAtMs;

	if (IsDone())
	{
		State.Status = EUnrealCanvasNodeStatus::Done;
	}
	else if (IsFailed())
	{
		State.Status = EUnrealCanvasNodeStatus::Error;
		State.ErrorMessage = Message;
	}
	else
	{
		State.Status = EUnrealCanvasNodeStatus::Running;
		State.Progress = Progress;
		State.StatusMessage = PollStatus;

		// This branch is reached by "running" AND by any status this build has never heard of, since a
		// tracked execution is running by the registry's own definition and there is nothing better to
		// draw for it. But an unknown status is the one fact worth reporting -- it says the two sides
		// disagree about the vocabulary -- so it is carried through verbatim while the known one is not.
		//
		// Note the three known statuses all leave RawStatus empty, and that is what keeps the state
		// channel speaking ONE vocabulary: the web's ("running"/"done"/"error"), never the route's
		// ("failed"). Done and failed never reach here, so this condition only has to exclude "running".
		if (!Status.IsEmpty() && Status != TEXT("running"))
		{
			State.RawStatus = Status;
		}
	}

	return State;
}

// ─────────────────────────────────────────────────────────────────────────────
// FUnrealCanvasRunCoordinator
// ─────────────────────────────────────────────────────────────────────────────

FUnrealCanvasRunCoordinator& FUnrealCanvasRunCoordinator::Get()
{
	static FUnrealCanvasRunCoordinator Coordinator;
	return Coordinator;
}

bool FUnrealCanvasRunCoordinator::Start(
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
	const FString& CanvasId,
	const FString& NodeId,
	const FUnrealCanvasRunContext& Context,
	const TArray<FString>& CanvasPath,
	const FUnrealCanvasExternalInputs& External,
	FText& OutError)
{
	const FUnrealCanvasRunKey Key{ CanvasId, NodeId };

	if (Runs.Contains(Key))
	{
		OutError = LOCTEXT("AlreadyRunning", "This node is already running.");
		return false;
	}

	// Refused up front rather than discovered at the end. A run on a document that cannot be saved
	// would generate, persist, and then have nowhere to record the version -- the artifact would be
	// on disk with nothing pointing at it, which is the same "half a round trip" the read-only load
	// exists to prevent. See FUnrealCanvasBoardDoc::CanSave.
	if (!Doc->CanSave())
	{
		OutError = FText::Format(
			LOCTEXT("DocReadOnlyFmt", "This canvas is open read-only, so a result could not be recorded on it: {0}"),
			Doc->GetLossyLoadReason());
		return false;
	}

	FUnrealCanvasRunRequest Request;
	if (!FUnrealCanvasRunRequest::Build(*Doc, CanvasId, NodeId, Context.Manifest, Context.Registry, Context.Cache, External, Request, OutError))
	{
		return false;
	}

	// Reported, not dropped. Build already refuses everything it can decide is wrong; an unroutable
	// pin is the case it cannot decide, so the choice of what to do about it belongs here -- and
	// dispatching anyway would produce a generation that quietly ignored an input the user wired.
	if (Request.UnmappedPins.Num() > 0)
	{
		OutError = UnrealCanvasRunRequestText::DescribeUnmappedPins(Request.UnmappedPins);
		return false;
	}

	// Logged, not refused. Unlike an unroutable pin this is a statement about the SCHEMA -- a
	// placeholder whose value nothing on this side produces -- so refusing would ground every node of
	// an affected model on a diagnosis the user can do nothing about, and a good many of these are
	// harmless (an unguarded `{{inputs.image}}` on a schema being run text-only). What it buys is that
	// the next provider error naming a field no Unreal Canvas code mentions has this line above it in the log.
	if (Request.UnsuppliedTemplateFields.Num() > 0)
	{
		UE_LOGF(LogUnrealCanvasClient, Warning,
			"[run] dispatching '%ls' with %d template field(s) the submit body reads and this request does not supply: %ls "
			"-- each renders as JSON null on the wire, so a provider error naming one of them is this, not a bad param",
			*Request.SchemaId,
			Request.UnsuppliedTemplateFields.Num(),
			*FString::Join(Request.UnsuppliedTemplateFields, TEXT(", ")));
	}

	FActiveRun Run;
	Run.Key = Key;
	Run.ExecutionId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
	Run.CanvasPath = CanvasPath;
	Run.Doc = Doc;
	Run.Request = MoveTemp(Request);
	Run.StartedAtMs = FUnrealCanvasNodeRunState::NowMs();

	const FString Body = FUnrealCanvasRunRequest::ToCompactString(Run.Request.ToExecuteJson(Run.ExecutionId));

	// The chip lights before the request goes out, and stays indeterminate until the first poll says
	// otherwise. The alternative -- waiting for the server to confirm -- is a Run button that does
	// nothing visible for as long as the round trip takes.
	FUnrealCanvasNodeRunState Starting;
	Starting.Status = EUnrealCanvasNodeStatus::Running;
	Starting.RunStartedAtMs = Run.StartedAtMs;
	FUnrealCanvasRunStateStore::Get().Set(Key, Starting, CanvasPath);

	Runs.Add(Key, MoveTemp(Run));

	// Stamp the claim before the request goes out, and get it onto disk.
	//
	// This is the only thing that survives the process, and it is what makes a generation finishing
	// during a restart recoverable rather than lost -- see UnrealCanvasPendingExecutions. Written AFTER
	// Build, deliberately: the marker is a param, and a marker written first would be a param the
	// fingerprint saw. It cannot actually reach a provider (Build forwards only declared spec keys)
	// but it would still differ per run, which is the property a fingerprint exists to not have.
	//
	// Scheduled rather than saved outright, because a chain dispatching five nodes on one canvas
	// should cost one PUT and not five, and the debounce window is half a second against a
	// generation measured in minutes.
	UnrealCanvasPendingExecutions::FEntry Marker;
	Marker.ExecutionId = Runs[Key].ExecutionId;
	Marker.Fingerprint = Runs[Key].Request.Fingerprint;
	// The generator that ran. Equal to the marker's node for everything this editor dispatches; the
	// web's can differ because it clones a subgraph per run. See UnrealCanvasPendingExecutions.
	Marker.InnerNodeId = NodeId;
	if (UnrealCanvasPendingExecutions::Record(*Doc, NodeId, Marker))
	{
		FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc);
	}

	// Remember that the claim is ours. Nothing in the document says who wrote an entry, and
	// ForgetDeadMarkers must never prune one it did not -- see the note on DispatchedIds.
	DispatchedIds.Add(Marker.ExecutionId);

	// PostStream, not PostJson: the response is an SSE stream that stays open for the whole
	// generation and this client cannot read one. The handle is kept so it can be dropped the moment
	// the poll proves the execution exists.
	Runs[Key].ExecuteRequest = FUnrealCanvasServerClient::Get().PostStream(
		UnrealCanvasRoutes::ExecutePath, Body, FOnUnrealCanvasResponse::CreateRaw(this, &FUnrealCanvasRunCoordinator::OnExecuteResponse, Key));

	EnsureTicker();

	UE_LOGF(LogUnrealCanvasClient, Log, "[run] dispatch %ls/%ls schema=%ls execution=%ls",
		*CanvasId, *NodeId, *Runs[Key].Request.SchemaId, *Runs[Key].ExecutionId);

	return true;
}

TMap<FUnrealCanvasRunKey, FString> FUnrealCanvasRunCoordinator::GetActiveExecutions() const
{
	TMap<FUnrealCanvasRunKey, FString> Out;
	Out.Reserve(Runs.Num());
	for (const TPair<FUnrealCanvasRunKey, FActiveRun>& Pair : Runs)
	{
		// Empty for the window between the execute POST and the first poll that confirms registration.
		// Reported as empty rather than skipped: "dispatched, not yet acknowledged" is a state worth
		// being able to see, and it is where a dispatch that never lands would sit.
		Out.Add(Pair.Key, Pair.Value.ExecutionId);
	}
	return Out;
}

void FUnrealCanvasRunCoordinator::Cancel(const FUnrealCanvasRunKey& Key)
{
	const FActiveRun* Run = Runs.Find(Key);
	if (!Run)
	{
		return;
	}

	// Idempotent server-side, and a no-op for an id it has never heard of -- so an execution that was
	// cancelled before it ever registered costs one harmless request rather than a special case here.
	FUnrealCanvasServerClient::Get().PostJson(UnrealCanvasRoutes::CancelPath, UnrealCanvasRoutes::ExecutionIdBody(Run->ExecutionId), FOnUnrealCanvasResponse());

	UE_LOGF(LogUnrealCanvasClient, Log, "[run] cancel %ls/%ls execution=%ls", *Key.CanvasId, *Key.NodeId, *Run->ExecutionId);

	// Drop the claim. The execution is still left unacked (see the header) so nothing is destroyed
	// server-side, but this editor must stop offering to finish it: a cancel that came back on the
	// next reopen as a version the user never wanted is not a recovery, it is the run refusing to
	// stop.
	ForgetMarker(*Run);

	FUnrealCanvasRunStateStore::Get().Clear(Key);
	Finish(Key, false, LOCTEXT("Cancelled", "Cancelled."));
}

void FUnrealCanvasRunCoordinator::CancelAll()
{
	TArray<FUnrealCanvasRunKey> Keys;
	Runs.GetKeys(Keys);
	for (const FUnrealCanvasRunKey& Key : Keys)
	{
		Cancel(Key);
	}
}

void FUnrealCanvasRunCoordinator::EnsureTicker()
{
	if (TickerHandle.IsValid())
	{
		return;
	}
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FUnrealCanvasRunCoordinator::Tick), PollIntervalSeconds);
}

bool FUnrealCanvasRunCoordinator::Tick(float /*DeltaTime*/)
{
	if (Runs.Num() == 0)
	{
		// Nothing left to poll. Dropped rather than left spinning at 2Hz for the rest of the session;
		// Start puts it back.
		TickerHandle.Reset();
		return false;
	}

	if (bPollInFlight)
	{
		return true;
	}

	// One request for every run in flight, unfiltered, matched locally by execution id. Filtering by
	// canvas would mean one request per canvas the moment a subgraph runs, and matching by id is
	// exact where matching by (canvas, node) is not -- the web UI could be running the same node.
	bPollInFlight = true;
	FUnrealCanvasServerClient::Get().PostJson(
		UnrealCanvasRoutes::ListPath, TEXT("{}"), FOnUnrealCanvasResponse::CreateRaw(this, &FUnrealCanvasRunCoordinator::OnPollResponse));

	return true;
}

void FUnrealCanvasRunCoordinator::OnPollResponse(const FUnrealCanvasResponse& Response)
{
	bPollInFlight = false;

	if (!Response.bSuccess)
	{
		// A failed poll is not a failed run. The server owns the generation, so a dropped request is
		// a lost update and nothing more -- the next tick asks again. Failing every run on one
		// unreachable poll would turn a momentary blip into a canvas of red chips.
		UE_LOGF(LogUnrealCanvasClient, Verbose, "[run] poll failed: %ls", *Response.ErrorText.ToString());
		return;
	}

	TArray<FUnrealCanvasExecutionSummary> Summaries;
	FText ParseError;
	if (!FUnrealCanvasExecutionSummary::ParseList(Response.Json, Summaries, ParseError))
	{
		UE_LOGF(LogUnrealCanvasClient, Warning, "[run] poll unreadable: %ls", *ParseError.ToString());
		return;
	}

	TMap<FString, const FUnrealCanvasExecutionSummary*> ById;
	ById.Reserve(Summaries.Num());
	for (const FUnrealCanvasExecutionSummary& Summary : Summaries)
	{
		ById.Add(Summary.ExecutionId, &Summary);
	}

	// Iterate a copy of the keys: Fail and Finish remove entries, which would invalidate an iterator
	// and any FActiveRun pointer held across them.
	TArray<FUnrealCanvasRunKey> Keys;
	Runs.GetKeys(Keys);

	for (const FUnrealCanvasRunKey& Key : Keys)
	{
		FActiveRun* Run = Runs.Find(Key);
		if (!Run || Run->bPersisting)
		{
			continue;
		}

		const FUnrealCanvasExecutionSummary* const* Found = ById.Find(Run->ExecutionId);
		if (!Found)
		{
			if (Run->bSeen)
			{
				// It was in the list and now it is not: acked by another client, expired, or the
				// server restarted. Persist would answer `execution-not-found`, so the outputs are
				// unreachable whichever it was.
				Fail(Key, LOCTEXT("ExecutionVanished",
					"The server stopped tracking this generation before its result could be saved."), false);
			}
			else if (++Run->PollsWithoutSighting >= RegistrationPolls)
			{
				Fail(Key, LOCTEXT("NeverRegistered",
					"The server never registered this generation. Check that the server is reachable."), false);
			}
			continue;
		}

		const FUnrealCanvasExecutionSummary& Summary = **Found;

		if (!Run->bSeen)
		{
			Run->bSeen = true;

			// Confirmed. The execute stream has nothing left to say -- cancelling it does not cancel
			// the generation (`post_execute` detaches the work), and holding it would cost one
			// connection per running node until the per-host limit starved this very poll.
			if (Run->ExecuteRequest.IsValid())
			{
				Run->ExecuteRequest->CancelRequest();
				Run->ExecuteRequest.Reset();
			}
		}

		FUnrealCanvasRunStateStore::Get().Set(Key, Summary.ToRunState(Run->StartedAtMs), Run->CanvasPath);

		if (Summary.IsFailed())
		{
			const FText Error = Summary.Message.IsEmpty()
				? LOCTEXT("FailedNoMessage", "The generation failed.")
				: FText::FromString(Summary.Message);
			// Ack: the execution holds no outputs, so nothing is thrown away by dropping it, and
			// leaving it would make it reappear on every reopen.
			Fail(Key, Error, true);
		}
		else if (Summary.IsDone())
		{
			BeginPersist(Key);
		}
	}
}

void FUnrealCanvasRunCoordinator::OnExecuteResponse(const FUnrealCanvasResponse& Response, FUnrealCanvasRunKey Key)
{
	FActiveRun* Run = Runs.Find(Key);
	if (!Run)
	{
		return;
	}

	Run->ExecuteRequest.Reset();

	// `bSeen` is the "I cancelled this myself" flag as much as the "it is registered" one: a
	// cancelled UE request reports Unreachable and nothing at that layer can tell a deliberate
	// cancel from a dropped connection, so the caller has to remember (see PostStream).
	if (Response.bSuccess || Run->bSeen)
	{
		return;
	}

	// The dispatch itself failed and no execution was ever registered, so the poll will wait out its
	// registration budget for something that is never coming. Fail now, with the server's own reason
	// rather than the generic timeout.
	Fail(Key, Response.ErrorText, false);
}

void FUnrealCanvasRunCoordinator::BeginPersist(const FUnrealCanvasRunKey& Key)
{
	FActiveRun* Run = Runs.Find(Key);
	if (!Run)
	{
		return;
	}

	Run->bPersisting = true;

	// Attach, not persist -- see the note on UnrealCanvasRoutes. The outputs only ever come down an
	// execution's SSE stream, and this run dropped that stream when the poll took over; attach replays
	// it. An execution the poll has just called done goes terminal-and-closed immediately, so this
	// reads as one short buffered body rather than an open connection.
	FUnrealCanvasServerClient::Get().PostStream(
		UnrealCanvasRoutes::AttachPath, UnrealCanvasRoutes::ExecutionIdBody(Run->ExecutionId),
		FOnUnrealCanvasResponse::CreateRaw(this, &FUnrealCanvasRunCoordinator::OnPersistResponse, Key));
}

void FUnrealCanvasRunCoordinator::OnPersistResponse(const FUnrealCanvasResponse& Response, FUnrealCanvasRunKey Key)
{
	FActiveRun* Run = Runs.Find(Key);
	if (!Run)
	{
		return;
	}

	if (!Response.bSuccess)
	{
		Fail(Key, Response.ErrorText.IsEmpty()
			? LOCTEXT("ClaimFailed", "The result could not be collected.")
			: Response.ErrorText, false);
		return;
	}

	FUnrealCanvasExecutionOutcome Outcome;
	if (!FUnrealCanvasExecutionOutcome::ParseExecutionStream(Response.Body, Run->Request, Run->ExecutionId, Outcome))
	{
		Fail(Key, Outcome.Error, false);
		return;
	}

	const TSharedPtr<FJsonObject> Result = Outcome.Result;

	if (!Run->Doc.IsValid())
	{
		Fail(Key, LOCTEXT("DocGone", "The canvas was closed before the result could be recorded."), false);
		return;
	}

	// Everything from here fails WITHOUT acking. The blobs and the index entry are already on disk
	// and the execution still holds its outputs, so a run that dies at the write-back is one a retry
	// -- or the web UI -- can still claim. Acking would be the one action that makes it unrecoverable.
	FText WriteError;
	if (!AppendResultVersion(*Run->Doc, Key.NodeId, Result, WriteError))
	{
		Fail(Key, WriteError, false);
		return;
	}

	// The claim goes away in the SAME write that records the result, not after the ack.
	//
	// The marker has to outlive every state in which someone could still need to claim this
	// execution, and it stops being one of those the instant the version is durably on the node --
	// which is this save, not the ack that follows it. Doing it here rather than in the callback is
	// what makes the pair atomic: if the save fails, the marker was never written away and the
	// execution is still claimable, and if it succeeds there is no window in which disk holds both
	// the version AND a live claim, which is the window that would let a reopen append the same
	// result twice.
	UnrealCanvasPendingExecutions::Clear(*Run->Doc, Key.NodeId, Run->ExecutionId);
	DispatchedIds.Remove(Run->ExecutionId);

	// The save goes back to the server over HTTP, so the ack and the run's own completion move into
	// its callback. `Run` must not be reached across that boundary: the map can lose this entry to a
	// cancel or a closed canvas while the document is in flight.
	Run->Doc->Save([this, Key](bool bSuccess, const FText& Error)
	{
		if (!bSuccess)
		{
			Fail(Key, Error, /*bAckExecution*/ false);
			return;
		}

		FActiveRun* SavedRun = Runs.Find(Key);
		if (!SavedRun)
		{
			// Cancelled, or the canvas closed, while the document was being written. The version did
			// land, so nothing is lost -- but this run is no longer anybody's to finish, and nothing
			// acks: an unacked execution is one the web UI or a reopen can still claim.
			UE_LOGF(LogUnrealCanvasClient, Log, "[run] saved %ls/%ls after the run stopped being tracked",
				*Key.CanvasId, *Key.NodeId);
			return;
		}

		const FString ExecutionId = SavedRun->ExecutionId;

		UE_LOGF(LogUnrealCanvasClient, Log, "[run] persisted %ls/%ls execution=%ls", *Key.CanvasId, *Key.NodeId, *ExecutionId);

		// Last, and only now. The document knows about the result, so the server's copy of the outputs
		// has nothing left to protect.
		Ack(ExecutionId);

		Finish(Key, true, FText::GetEmpty());
	});
}

void FUnrealCanvasRunCoordinator::Ack(const FString& ExecutionId)
{
	FUnrealCanvasServerClient::Get().PostJson(UnrealCanvasRoutes::AckPath, UnrealCanvasRoutes::ExecutionIdBody(ExecutionId), FOnUnrealCanvasResponse());
}

void FUnrealCanvasRunCoordinator::ForgetDeadMarkers(
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
	const TArray<FUnrealCanvasExecutionSummary>& Summaries)
{
	if (!Doc->CanSave())
	{
		return;
	}

	// Nothing this process dispatched is outstanding, so there is nothing here it is entitled to
	// judge. Checked first because it is the common case by far -- an editor that has not run
	// anything since it opened -- and it makes the walk below free on every canvas open.
	if (DispatchedIds.IsEmpty())
	{
		return;
	}

	TSet<FString> Live;
	Live.Reserve(Summaries.Num() + Runs.Num());
	for (const FUnrealCanvasExecutionSummary& Summary : Summaries)
	{
		Live.Add(Summary.ExecutionId);
	}

	// A run this coordinator is still tracking is alive whatever the list says. It is absent from the
	// list for a real and ordinary reason: between the execute POST and the first poll that confirms
	// registration, the server has not heard of it yet (`bSeen`, RegistrationPolls). Adopting a
	// second canvas in that window would otherwise drop the claim of a generation currently running.
	for (const TPair<FUnrealCanvasRunKey, FActiveRun>& Pair : Runs)
	{
		Live.Add(Pair.Value.ExecutionId);
	}

	const TArray<FString> Cleared = SweepDeadMarkers(*Doc, DispatchedIds, Live);
	if (Cleared.IsEmpty())
	{
		return;
	}

	// Exactly what was cleared, and nothing else. Not `Intersect(Live)`, which would also forget ids
	// whose claims sit on OTHER canvases -- unswept, because this list is for this canvas only -- and
	// so make them permanently unsweepable the moment any canvas is opened.
	for (const FString& Id : Cleared)
	{
		DispatchedIds.Remove(Id);
	}

	FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc);
}

TArray<FString> FUnrealCanvasRunCoordinator::SweepDeadMarkers(
	FUnrealCanvasBoardDoc& Doc,
	const TSet<FString>& OwnedIds,
	const TSet<FString>& LiveIds)
{
	TArray<FString> Cleared;

	for (const TSharedPtr<FJsonObject>& NodeJson : UnrealCanvasJson::ReadObjectArray(Doc.GetRoot(), TEXT("nodes")))
	{
		const FString NodeId = UnrealCanvasJson::ReadString(NodeJson, TEXT("id"));
		if (NodeId.IsEmpty())
		{
			continue;
		}

		// A copy, so clearing entries cannot disturb the walk.
		for (const UnrealCanvasPendingExecutions::FEntry& Entry : UnrealCanvasPendingExecutions::Read(NodeJson))
		{
			// Ours, and the server does not have it. Both halves are required: an id we did not mint
			// is not ours to drop no matter what the list says, and one the list still names is alive.
			if (!OwnedIds.Contains(Entry.ExecutionId) || LiveIds.Contains(Entry.ExecutionId))
			{
				continue;
			}

			if (UnrealCanvasPendingExecutions::Clear(Doc, NodeId, Entry.ExecutionId))
			{
				Cleared.Add(Entry.ExecutionId);

				UE_LOGF(LogUnrealCanvasClient, Log, "[run] dropped a dead claim on %ls execution=%ls",
					*NodeId, *Entry.ExecutionId);
			}
		}
	}

	return Cleared;
}

void FUnrealCanvasRunCoordinator::ForgetMarker(const FActiveRun& Run)
{
	if (!Run.Doc.IsValid())
	{
		return;
	}

	if (UnrealCanvasPendingExecutions::Clear(*Run.Doc, Run.Key.NodeId, Run.ExecutionId))
	{
		FUnrealCanvasBoardSaveQueue::Get().Schedule(Run.Doc.ToSharedRef());
	}

	// Unconditional, not gated on the Clear above: an adopted run never put its id here and a cleared
	// one has no claim left to sweep, so either way this process is done tracking it.
	DispatchedIds.Remove(Run.ExecutionId);
}

void FUnrealCanvasRunCoordinator::Fail(const FUnrealCanvasRunKey& Key, const FText& Error, bool bAckExecution)
{
	FActiveRun* Run = Runs.Find(Key);
	if (!Run)
	{
		return;
	}

	UE_LOGF(LogUnrealCanvasClient, Warning, "[run] failed %ls/%ls: %ls", *Key.CanvasId, *Key.NodeId, *Error.ToString());

	FUnrealCanvasNodeRunState State;
	State.Status = EUnrealCanvasNodeStatus::Error;
	State.ErrorMessage = Error.ToString();
	State.RunStartedAtMs = Run->StartedAtMs;
	FUnrealCanvasRunStateStore::Get().Set(Key, State, Run->CanvasPath);

	if (bAckExecution)
	{
		Ack(Run->ExecutionId);

		// Acked means gone from the server, so the claim now names nothing. The two travel together:
		// every path that keeps the execution alive keeps the marker, and this is the one path that
		// does not.
		ForgetMarker(*Run);
	}

	Finish(Key, false, Error);
}

void FUnrealCanvasRunCoordinator::Finish(const FUnrealCanvasRunKey& Key, bool bSuccess, const FText& Message)
{
	if (FActiveRun* Run = Runs.Find(Key))
	{
		if (Run->ExecuteRequest.IsValid())
		{
			Run->ExecuteRequest->CancelRequest();
			Run->ExecuteRequest.Reset();
		}
		Runs.Remove(Key);
	}

	if (bSuccess)
	{
		// Cleared rather than left saying "done": the node now has a version, and the document is the
		// right answer to "what did this node produce". A live Done entry would shadow it for the rest
		// of the session, including after the user picks a different version from the strip.
		FUnrealCanvasRunStateStore::Get().Clear(Key);
	}

	FinishedEvent.Broadcast(Key, bSuccess, Message);
}

// ─────────────────────────────────────────────────────────────────────────────
// Write-back
// ─────────────────────────────────────────────────────────────────────────────

bool FUnrealCanvasRunCoordinator::AppendResultVersion(
	FUnrealCanvasBoardDoc& Doc,
	const FString& NodeId,
	const TSharedPtr<FJsonObject>& Result,
	FText& OutError)
{
	if (!Result.IsValid())
	{
		OutError = LOCTEXT("NoResultDoc", "There was no result document to record.");
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		OutError = FText::Format(
			LOCTEXT("NodeGoneFmt", "Node {0} is no longer on this canvas, so its result has nowhere to go."),
			FText::FromString(NodeId));
		return false;
	}

	// A copy, so the caller's document is not aliased into the canvas -- the version outlives the
	// response it came from.
	const TSharedRef<FJsonObject> Version = MakeShared<FJsonObject>(*Result);
	Version->SetStringField(TEXT("type"), TEXT("result"));

	TArray<TSharedPtr<FJsonValue>> Versions;
	const TArray<TSharedPtr<FJsonValue>>* Existing = nullptr;
	if (Node->TryGetArrayField(TEXT("versions"), Existing) && Existing)
	{
		Versions = *Existing;
	}
	Versions.Add(MakeShared<FJsonValueObject>(Version));

	Node->SetArrayField(TEXT("versions"), Versions);
	Node->SetNumberField(TEXT("activeVersionIndex"), Versions.Num() - 1);

	// Clear what a previous run left behind. A node whose document still says `error` would stay red
	// under a result it just produced successfully, because the live state is cleared on completion
	// and the document is what every reader falls back to. The corpus shows these fields do get
	// stranded: three of 2897 nodes carry a `progress` and two a `statusMessage` from runs that
	// ended without clearing them.
	if (UnrealCanvasJson::ReadString(Node, TEXT("status")) != TEXT("idle"))
	{
		Node->SetStringField(TEXT("status"), TEXT("idle"));
	}
	Node->RemoveField(TEXT("errorMessage"));
	Node->RemoveField(TEXT("progress"));
	Node->RemoveField(TEXT("statusMessage"));

	Doc.MarkDirty();
	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// Recovery
// ─────────────────────────────────────────────────────────────────────────────

void FUnrealCanvasRunCoordinator::Adopt(
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
	const FString& CanvasId,
	const FUnrealCanvasRunContext& Context,
	const TArray<FString>& CanvasPath,
	TFunction<void(int32 NumAdopted)> OnDone)
{
	FPendingAdopt Pending;
	Pending.Doc = Doc;
	Pending.CanvasId = CanvasId;
	Pending.CanvasPath = CanvasPath;
	Pending.Manifest = &Context.Manifest;
	Pending.Registry = &Context.Registry;
	Pending.Cache = &Context.Cache;
	Pending.OnDone = MoveTemp(OnDone);
	PendingAdopt = MoveTemp(Pending);

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("canvas_id"), CanvasId);

	FUnrealCanvasServerClient::Get().PostJson(
		UnrealCanvasRoutes::ListPath,
		FUnrealCanvasRunRequest::ToCompactString(Body),
		FOnUnrealCanvasResponse::CreateRaw(this, &FUnrealCanvasRunCoordinator::OnAdoptResponse));
}

void FUnrealCanvasRunCoordinator::OnAdoptResponse(const FUnrealCanvasResponse& Response)
{
	if (!PendingAdopt.IsSet())
	{
		return;
	}

	const FPendingAdopt Pending = MoveTemp(PendingAdopt.GetValue());
	PendingAdopt.Reset();

	int32 Adopted = 0;

	TArray<FUnrealCanvasExecutionSummary> Summaries;
	FText ParseError;
	if (Response.bSuccess && FUnrealCanvasExecutionSummary::ParseList(Response.Json, Summaries, ParseError) && Pending.Doc.IsValid())
	{
		for (const FUnrealCanvasExecutionSummary& Summary : Summaries)
		{
			if (Summary.NodeId.IsEmpty())
			{
				continue;
			}

			const FUnrealCanvasRunKey Key{ Pending.CanvasId, Summary.NodeId };
			const TSharedPtr<FJsonObject> NodeJson = Pending.Doc->FindNodeById(Summary.NodeId);
			if (Runs.Contains(Key) || !NodeJson.IsValid())
			{
				continue;
			}

			// A **terminal** execution is claimed only when this node's own marker names it.
			//
			// Without that proof it has to be left alone: a `done` entry belongs to whoever started
			// it, and adopting one on sight would persist another client's outputs onto this node
			// with this node's current params, with no way to tell from the list whether the web UI
			// is one poll away from claiming it properly. With the marker there is no ambiguity --
			// this editor wrote that id onto that node at dispatch, before the process that dispatched
			// it died -- and claiming it is the difference between recovering a paid generation that
			// finished during a restart and silently dropping it. A **running** execution needs no
			// marker: whoever ends up holding it persists the same outputs onto the same node.
			if (Summary.IsTerminal()
				&& (!Pending.Doc->CanSave()
					|| !UnrealCanvasPendingExecutions::Find(UnrealCanvasPendingExecutions::Read(NodeJson), Summary.ExecutionId)))
			{
				continue;
			}

			FActiveRun Run;
			Run.Key = Key;
			Run.ExecutionId = Summary.ExecutionId;
			Run.CanvasPath = Pending.CanvasPath;
			Run.Doc = Pending.Doc;
			Run.bSeen = true;
			Run.StartedAtMs = Summary.CreatedAtMs > 0.0 ? Summary.CreatedAtMs : FUnrealCanvasNodeRunState::NowMs();

			// Rebuild the request for its persist mapping. The output-pin mapping comes from the node
			// and is safe to rebuild at any time; the params are only kept when the fingerprint proves
			// the node has not been edited since dispatch, because recording edited params as
			// `_executionParams` would make the version claim settings it was never generated with.
			FUnrealCanvasRunRequest Rebuilt;
			FText BuildError;
			const bool bBuilt = FUnrealCanvasRunRequest::Build(
				*Pending.Doc, Pending.CanvasId, Summary.NodeId,
				*Pending.Manifest, *Pending.Registry, *Pending.Cache,
				// A re-adopted run has no parent chain above it any more, so whatever a container wired
				// into this canvas is gone with it. The fingerprint then fails to match and the fallback
				// below keeps the persist mapping without claiming params -- which is the same answer an
				// edited node gets, and the honest one.
				FUnrealCanvasExternalInputs::None(), Rebuilt, BuildError);

			if (bBuilt && !Summary.Fingerprint.IsEmpty() && Rebuilt.Fingerprint == Summary.Fingerprint)
			{
				Run.Request = MoveTemp(Rebuilt);
			}
			else
			{
				Run.Request = FUnrealCanvasRunRequest();
				Run.Request.CanvasId = Pending.CanvasId;
				Run.Request.NodeId = Summary.NodeId;
				Run.Request.SchemaId = Summary.SchemaId;
				Run.Request.OutputPins = FUnrealCanvasRunRequest::MapOutputPins(Pending.Doc->FindNodeById(Summary.NodeId));
			}

			FUnrealCanvasRunStateStore::Get().Set(Key, Summary.ToRunState(Run.StartedAtMs), Pending.CanvasPath);
			Runs.Add(Key, MoveTemp(Run));
			++Adopted;

			UE_LOGF(LogUnrealCanvasClient, Log, "[run] adopted %ls/%ls execution=%ls status=%ls",
				*Pending.CanvasId, *Summary.NodeId, *Summary.ExecutionId, *Summary.Status);

			// A claimed terminal execution is finished here and now rather than waited for. The poll
			// would reach the same two branches on its next tick, but only for as long as it keeps
			// running -- and a persist that has already completed has nothing left to report, so a run
			// added and never driven would sit on the node as a chip that never resolves.
			if (Summary.IsFailed())
			{
				Fail(Key, Summary.Message.IsEmpty()
					? LOCTEXT("AdoptedFailedNoMessage", "The generation failed while this canvas was closed.")
					: FText::FromString(Summary.Message), true);
			}
			else if (Summary.IsDone())
			{
				BeginPersist(Key);
			}
		}

		ForgetDeadMarkers(Pending.Doc.ToSharedRef(), Summaries);
	}
	else if (!Response.bSuccess)
	{
		UE_LOGF(LogUnrealCanvasClient, Verbose, "[run] adopt could not read the executions list: %ls",
			*Response.ErrorText.ToString());
	}

	if (Adopted > 0)
	{
		EnsureTicker();
	}

	if (Pending.OnDone)
	{
		Pending.OnDone(Adopted);
	}
}

#undef LOCTEXT_NAMESPACE
