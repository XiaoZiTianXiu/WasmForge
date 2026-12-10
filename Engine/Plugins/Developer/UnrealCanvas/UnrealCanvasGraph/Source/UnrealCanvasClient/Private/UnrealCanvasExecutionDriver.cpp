// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasExecutionDriver.h"

#include "Dom/JsonValue.h"
#include "Interfaces/IHttpRequest.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasRunCoordinator.h"
#include "UnrealCanvasServerClient.h"
#include "UnrealCanvasServiceRoutes.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasExecutionDriver"

// ─────────────────────────────────────────────────────────────────────────────
// FUnrealCanvasExecutionOutcome
// ─────────────────────────────────────────────────────────────────────────────

FString FUnrealCanvasExecutionOutcome::FindOutput(const FString& PinName) const
{
	const TArray<FString>* Values = OutputValues.Find(PinName);
	return (Values && Values->Num() > 0) ? (*Values)[0] : FString();
}

namespace UnrealCanvasExecutionOutcomePrivate
{
	/**
	 * One JSON value onto the end of a pin's values.
	 *
	 * A pin carries one value or several; the several case is a real multi-output run (`frames`),
	 * not a quirk, so both shapes land in the same array rather than one of them being flattened
	 * away. Shared by the two readers -- a stored result document and a live execution's outputs --
	 * because they describe the same thing in the same shape and only differ in where it came from.
	 */
	void AppendValues(const TSharedPtr<FJsonValue>& Value, TArray<FString>& OutValues)
	{
		if (!Value.IsValid())
		{
			return;
		}

		const TArray<TSharedPtr<FJsonValue>>* AsArray = nullptr;
		if (Value->TryGetArray(AsArray) && AsArray)
		{
			for (const TSharedPtr<FJsonValue>& Element : *AsArray)
			{
				FString Text;
				if (Element.IsValid() && Element->TryGetString(Text))
				{
					OutValues.Add(MoveTemp(Text));
				}
			}
			return;
		}

		FString Text;
		if (Value->TryGetString(Text))
		{
			OutValues.Add(MoveTemp(Text));
		}
	}

	/** The `data:` payload of the terminal (`done` / `error`) event in an SSE body, and which it was.
	 *  Scanned rather than assumed-single: a stream that was mid-flight when the client attached
	 *  replays progress events ahead of the terminal one, and the last word is the one that counts. */
	bool FindTerminalEvent(const FString& SseBody, FString& OutEventName, FString& OutPayload)
	{
		TArray<FString> Lines;
		SseBody.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);

		FString EventName;
		bool bFound = false;

		for (const FString& Raw : Lines)
		{
			const FString Line = Raw.TrimStartAndEnd();

			if (Line.StartsWith(TEXT("event:")))
			{
				EventName = Line.RightChop(6).TrimStartAndEnd();
				continue;
			}
			if (!Line.StartsWith(TEXT("data:")))
			{
				continue;
			}

			// One `data:` line per event, because every payload the server emits is a
			// `serde_json::Value::to_string()` -- compact, and with no newline to fold onto a second
			// line. A multi-line payload would need the SSE concatenation rule; none exists to need it.
			if (EventName == TEXT("done") || EventName == TEXT("error"))
			{
				OutEventName = EventName;
				OutPayload = Line.RightChop(5).TrimStartAndEnd();
				bFound = true;
			}
		}

		return bFound;
	}
}

bool FUnrealCanvasExecutionOutcome::BuildFromOutputs(
	const TSharedPtr<FJsonObject>& Outputs,
	const FUnrealCanvasRunRequest& Request,
	const FString& ExecutionId,
	FUnrealCanvasExecutionOutcome& OutOutcome)
{
	using namespace UnrealCanvasExecutionOutcomePrivate;

	OutOutcome.OutputValues.Reset();
	OutOutcome.ContentHashes.Reset();

	if (!Outputs.IsValid())
	{
		OutOutcome.Error = LOCTEXT("NoOutputs", "The generation finished but reported no outputs.");
		return false;
	}

	// Schema key -> pin name. The mapping is the request's, because only the node knows what it calls
	// the pin it wants `image` to land on; SingleOutputPins registers every media key against the one
	// result pin, so a schema whose key nobody predicted still routes.
	TSet<FString> Claimed;
	for (const FUnrealCanvasRunOutputPin& Pin : Request.OutputPins)
	{
		const TSharedPtr<FJsonValue> Value = Outputs->TryGetField(Pin.Key);
		if (!Value.IsValid())
		{
			continue;
		}
		Claimed.Add(Pin.Key);
		AppendValues(Value, OutOutcome.OutputValues.FindOrAdd(Pin.PinName));
	}

	// A key the request did not ask for is carried under its own name rather than dropped. The value
	// is on disk and paid for either way, and a node that shows it under an unexpected pin name is a
	// visibly wrong answer -- where dropping it is an invisible one.
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Outputs->Values)
	{
		if (Claimed.Contains(*Pair.Key))
		{
			continue;
		}
		UE_LOGF(LogUnrealCanvasClient, Warning,
			"[outcome] execution %ls returned `%ls`, which this node's pins do not name; "
			"keeping it under that key", *ExecutionId, *Pair.Key);
		AppendValues(Pair.Value, OutOutcome.OutputValues.FindOrAdd(*Pair.Key));
	}

	// Empty values are the same nothing as no outputs at all: a pin present with an empty array is a
	// run that produced no result, however it got that way.
	int32 Total = 0;
	for (const TPair<FString, TArray<FString>>& Pair : OutOutcome.OutputValues)
	{
		Total += Pair.Value.Num();
	}
	if (Total == 0)
	{
		OutOutcome.Error = LOCTEXT("EmptyOutputs", "The generation finished but produced no values.");
		return false;
	}

	// ── The result document ──────────────────────────────────────────────────
	// Minted here because nothing on the server mints one: `outputs` is the whole of what an
	// execution hands back, and the `{id, timestamp, files[], metadata{}}` shape a canvas version
	// records is a client-side construction. Field-for-field what the web writes, so a version this
	// produces and a version the web produces read identically.

	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("id"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower));
	Result->SetNumberField(TEXT("timestamp"), static_cast<double>(FDateTime::UtcNow().ToUnixTimestamp()) * 1000.0);

	TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Files;
	TSet<FString> SeenFiles;

	for (const TPair<FString, TArray<FString>>& Pair : OutOutcome.OutputValues)
	{
		TArray<TSharedPtr<FJsonValue>> AsJson;
		for (const FString& Value : Pair.Value)
		{
			AsJson.Add(MakeShared<FJsonValueString>(Value));

			// `files` is the media half only, deduped. Which values are media is decided by the same
			// test every other reader makes -- the FILE_TYPES registry recognising the extension -- so
			// a text output's literal never lands in a list of paths.
			if (UnrealCanvasFileTypes::KindFromPath(Value) != EUnrealCanvasMediaKind::Unknown && !SeenFiles.Contains(Value))
			{
				SeenFiles.Add(Value);
				Files.Add(MakeShared<FJsonValueString>(Value));
			}
		}

		// A single value stays a scalar, matching what the web writes for the ordinary one-output
		// case; only a genuine multi-output pin becomes an array. ParseResultDocument reads both.
		Values->SetField(Pair.Key, Pair.Value.Num() == 1
			? MakeShared<FJsonValueString>(Pair.Value[0])
			: StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueArray>(AsJson)));
	}

	Result->SetArrayField(TEXT("files"), Files);

	TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
	Metadata->SetObjectField(TEXT("_outputValues"), Values);
	Metadata->SetStringField(TEXT("executionId"), ExecutionId);

	// What the node was actually run with, so the version stays reproducible after the node is edited.
	if (Request.Params.IsValid())
	{
		Metadata->SetObjectField(TEXT("_executionParams"), Request.Params);
	}

	Result->SetObjectField(TEXT("metadata"), Metadata);
	OutOutcome.Result = Result;

	return true;
}

bool FUnrealCanvasExecutionOutcome::ParseExecutionStream(
	const FString& SseBody,
	const FUnrealCanvasRunRequest& Request,
	const FString& ExecutionId,
	FUnrealCanvasExecutionOutcome& OutOutcome)
{
	using namespace UnrealCanvasExecutionOutcomePrivate;

	FString EventName;
	FString Payload;
	if (!FindTerminalEvent(SseBody, EventName, Payload))
	{
		// Reached by a stream that was cut before it went terminal, which the client cannot tell from
		// one that never will be. The caller must NOT ack on this: the execution may still be holding
		// its outputs, and acking is the one action that makes them unrecoverable.
		OutOutcome.Error = LOCTEXT("NoTerminalEvent",
			"The server did not say how the generation ended. Its result may still be waiting there.");
		return false;
	}

	TSharedPtr<FJsonObject> Object;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Payload);
	if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
	{
		OutOutcome.Error = LOCTEXT("BadTerminalEvent", "The server's reply about the finished generation could not be read.");
		return false;
	}

	if (EventName == TEXT("error"))
	{
		const FString Message = Object->HasField(TEXT("message")) ? Object->GetStringField(TEXT("message")) : FString();
		OutOutcome.Error = Message.IsEmpty()
			? LOCTEXT("GenerationFailedLate", "The generation failed.")
			: FText::FromString(Message);
		return false;
	}

	const TSharedPtr<FJsonObject>* Outputs = nullptr;
	if (!Object->TryGetObjectField(TEXT("outputs"), Outputs) || !Outputs)
	{
		OutOutcome.Error = LOCTEXT("DoneWithoutOutputs", "The generation reported success but described no outputs.");
		return false;
	}

	return BuildFromOutputs(*Outputs, Request, ExecutionId, OutOutcome);
}

void FUnrealCanvasExecutionOutcome::ParseResultDocument(const TSharedPtr<FJsonObject>& Result, FUnrealCanvasExecutionOutcome& OutOutcome)
{
	using namespace UnrealCanvasExecutionOutcomePrivate;

	OutOutcome.OutputValues.Reset();
	OutOutcome.ContentHashes.Reset();

	const TSharedPtr<FJsonObject>* Metadata = nullptr;
	if (!Result.IsValid() || !Result->TryGetObjectField(TEXT("metadata"), Metadata) || !Metadata)
	{
		return;
	}

	const TSharedPtr<FJsonObject>* Values = nullptr;
	if ((*Metadata)->TryGetObjectField(TEXT("_outputValues"), Values) && Values)
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Values)->Values)
		{
			AppendValues(Pair.Value, OutOutcome.OutputValues.FindOrAdd(*Pair.Key));
		}
	}

	const TSharedPtr<FJsonObject>* Hashes = nullptr;
	if ((*Metadata)->TryGetObjectField(TEXT("_contentHashes"), Hashes) && Hashes)
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Hashes)->Values)
		{
			FString Hash;
			if (Pair.Value.IsValid() && Pair.Value->TryGetString(Hash))
			{
				OutOutcome.ContentHashes.Add(*Pair.Key, MoveTemp(Hash));
			}
		}
	}
}

// ─────────────────────────────────────────────────────────────────────────────
// FUnrealCanvasExecutionPump
// ─────────────────────────────────────────────────────────────────────────────

/**
 * One `/api/services/executions/list` request for every driver in flight, matched locally by
 * execution id.
 *
 * Per-driver polling would be the obvious shape and is the wrong one: a chain running six nodes
 * would open six identical requests every half second against a server whose per-host connection
 * budget is already carrying the generations themselves. Matching by id is also exact where matching
 * by (canvas, node) is not -- the web UI could be running the same node at the same time.
 */
class FUnrealCanvasExecutionPump
{
public:
	static FUnrealCanvasExecutionPump& Get()
	{
		static FUnrealCanvasExecutionPump Instance;
		return Instance;
	}

	void Add(const TSharedRef<FUnrealCanvasExecutionDriver>& Driver)
	{
		Drivers.Add(Driver);
		EnsureTicker();
	}

	void Remove(const FUnrealCanvasExecutionDriver* Driver)
	{
		Drivers.RemoveAll([Driver](const TSharedPtr<FUnrealCanvasExecutionDriver>& Held) { return Held.Get() == Driver; });
	}

	int32 Num() const { return Drivers.Num(); }

	/** A copy, because a driver finishing inside Observe removes itself from the live array. */
	TArray<TSharedPtr<FUnrealCanvasExecutionDriver>> Snapshot() const { return Drivers; }

private:
	void EnsureTicker()
	{
		if (TickerHandle.IsValid())
		{
			return;
		}

		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FUnrealCanvasExecutionPump::Tick),
			FUnrealCanvasExecutionDriver::PollIntervalSeconds);
	}

	bool Tick(float /*DeltaTime*/)
	{
		if (Drivers.Num() == 0)
		{
			// Idle costs nothing: the ticker goes away and Add puts it back.
			TickerHandle.Reset();
			return false;
		}

		if (bPollInFlight)
		{
			return true;
		}

		bPollInFlight = true;
		FUnrealCanvasServerClient::Get().PostJson(
			UnrealCanvasRoutes::ListPath, TEXT("{}"), FOnUnrealCanvasResponse::CreateRaw(this, &FUnrealCanvasExecutionPump::OnPollResponse));

		return true;
	}

	void OnPollResponse(const FUnrealCanvasResponse& Response)
	{
		bPollInFlight = false;

		// A failed poll is not a failed run. The server owns the generation, so a dropped request is a
		// lost update and nothing more; the next tick asks again.
		if (!Response.bSuccess)
		{
			return;
		}

		TArray<FUnrealCanvasExecutionSummary> Summaries;
		FText ParseError;
		if (!FUnrealCanvasExecutionSummary::ParseList(Response.Json, Summaries, ParseError))
		{
			UE_LOGF(LogUnrealCanvasClient, Verbose, "[driver] unreadable executions list: %ls", *ParseError.ToString());
			return;
		}

		for (const TSharedPtr<FUnrealCanvasExecutionDriver>& Driver : Snapshot())
		{
			if (!Driver.IsValid() || Driver->IsFinished())
			{
				continue;
			}

			const FUnrealCanvasExecutionSummary* Match = Summaries.FindByPredicate(
				[&Driver](const FUnrealCanvasExecutionSummary& Summary) { return Summary.ExecutionId == Driver->GetExecutionId(); });

			Driver->Observe(Match);
		}
	}

	TArray<TSharedPtr<FUnrealCanvasExecutionDriver>> Drivers;
	FTSTicker::FDelegateHandle TickerHandle;

	/** One list request at a time. Without this a slow server turns a 0.5s ticker into a queue of
	 *  identical requests that all land at once. */
	bool bPollInFlight = false;
};

// ─────────────────────────────────────────────────────────────────────────────
// FUnrealCanvasExecutionDriver
// ─────────────────────────────────────────────────────────────────────────────

int32 FUnrealCanvasExecutionDriver::NumActive()
{
	return FUnrealCanvasExecutionPump::Get().Num();
}

void FUnrealCanvasExecutionDriver::CancelAll()
{
	for (const TSharedPtr<FUnrealCanvasExecutionDriver>& Driver : FUnrealCanvasExecutionPump::Get().Snapshot())
	{
		if (Driver.IsValid())
		{
			Driver->Cancel();
		}
	}
}

TSharedRef<FUnrealCanvasExecutionDriver> FUnrealCanvasExecutionDriver::Start(FUnrealCanvasRunRequest Request, FUnrealCanvasExecutionCallbacks Callbacks)
{
	TSharedRef<FUnrealCanvasExecutionDriver> Driver = MakeShareable(new FUnrealCanvasExecutionDriver());
	Driver->Request = MoveTemp(Request);
	Driver->Callbacks = MoveTemp(Callbacks);

	if (!Driver->Request.IsValid())
	{
		// Finished before it started, rather than tracked forever: a caller waiting on OnDone must
		// never be left waiting on a run that was never dispatched.
		Driver->Finish(false, LOCTEXT("BadRequest", "Nothing to dispatch: the request names no schema."), false);
		return Driver;
	}

	Driver->ExecutionId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);

	// Registered before the POST: the reply can arrive inside PostStream on a synchronous failure,
	// and a driver that is not tracked yet would finish into an empty pump.
	FUnrealCanvasExecutionPump::Get().Add(Driver);

	const FString Body = FUnrealCanvasRunRequest::ToCompactString(Driver->Request.ToExecuteJson(Driver->ExecutionId));

	UE_LOGF(LogUnrealCanvasClient, Log, "[driver] execute %ls/%ls schema=%ls execution=%ls",
		*Driver->Request.CanvasId, *Driver->Request.NodeId, *Driver->Request.SchemaId, *Driver->ExecutionId);

	TWeakPtr<FUnrealCanvasExecutionDriver> WeakDriver = Driver;
	Driver->ExecuteRequest = FUnrealCanvasServerClient::Get().PostStream(
		UnrealCanvasRoutes::ExecutePath, Body, FOnUnrealCanvasResponse::CreateLambda([WeakDriver](const FUnrealCanvasResponse& Response)
	{
		TSharedPtr<FUnrealCanvasExecutionDriver> Pinned = WeakDriver.Pin();
		if (!Pinned.IsValid() || Pinned->bFinished)
		{
			return;
		}

		// We cancel this stream ourselves the moment the poll confirms registration, and a cancelled
		// UE request reports Unreachable -- indistinguishable at that layer from a dropped one. bSeen
		// is the memory of having done it.
		if (Response.bSuccess || Pinned->bSeen)
		{
			return;
		}

		Pinned->Finish(false, Response.ErrorText, false);
	}));

	return Driver;
}

TSharedRef<FUnrealCanvasExecutionDriver> FUnrealCanvasExecutionDriver::Attach(
	const FString& ExecutionId, FUnrealCanvasRunRequest Request, FUnrealCanvasExecutionCallbacks Callbacks)
{
	TSharedRef<FUnrealCanvasExecutionDriver> Driver = MakeShareable(new FUnrealCanvasExecutionDriver());
	Driver->Request = MoveTemp(Request);
	Driver->Callbacks = MoveTemp(Callbacks);
	Driver->ExecutionId = ExecutionId;
	Driver->bAdopted = true;

	if (ExecutionId.IsEmpty())
	{
		Driver->Finish(false, LOCTEXT("NoExecutionId", "Nothing to take over: the claim names no execution."), false);
		return Driver;
	}

	UE_LOGF(LogUnrealCanvasClient, Log, "[driver] attach %ls/%ls schema=%ls execution=%ls",
		*Driver->Request.CanvasId, *Driver->Request.NodeId, *Driver->Request.SchemaId, *Driver->ExecutionId);

	FUnrealCanvasExecutionPump::Get().Add(Driver);

	return Driver;
}

void FUnrealCanvasExecutionDriver::ListExecutions(
	const FString& CanvasId,
	TFunction<void(bool bOk, const TArray<FUnrealCanvasExecutionSummary>& Summaries, const FText& Error)> OnDone)
{
	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	if (!CanvasId.IsEmpty())
	{
		Body->SetStringField(TEXT("canvas_id"), CanvasId);
	}

	FUnrealCanvasServerClient::Get().PostJson(
		UnrealCanvasRoutes::ListPath,
		FUnrealCanvasRunRequest::ToCompactString(Body),
		FOnUnrealCanvasResponse::CreateLambda([OnDone = MoveTemp(OnDone)](const FUnrealCanvasResponse& Response)
	{
		if (!OnDone)
		{
			return;
		}

		if (!Response.bSuccess)
		{
			OnDone(false, {}, Response.ErrorText);
			return;
		}

		TArray<FUnrealCanvasExecutionSummary> Summaries;
		FText ParseError;
		if (!FUnrealCanvasExecutionSummary::ParseList(Response.Json, Summaries, ParseError))
		{
			OnDone(false, {}, ParseError);
			return;
		}

		OnDone(true, Summaries, FText::GetEmpty());
	}));
}

void FUnrealCanvasExecutionDriver::Observe(const FUnrealCanvasExecutionSummary* Summary)
{
	if (bFinished || bClaiming)
	{
		return;
	}

	if (Summary == nullptr)
	{
		if (bSeen)
		{
			// Seen once and now gone. Nothing this client did can explain that -- persist holds the
			// run with bClaiming and ack only happens after Finish -- so it is the server having
			// dropped the entry, and waiting longer would be waiting forever.
			Finish(false, LOCTEXT("Vanished", "The server stopped tracking this generation."), false);
			return;
		}

		if (++PollsWithoutSighting >= RegistrationPolls)
		{
			Finish(false, bAdopted
				? LOCTEXT("AdoptedGone", "The server is no longer holding this generation.")
				: LOCTEXT("NeverRegistered", "The server never registered this generation."), false);
		}
		return;
	}

	if (!bSeen)
	{
		bSeen = true;

		// The execute stream has nothing left to say and holding it costs one connection for the
		// length of the generation. Cancelling it does not cancel the run: `post_execute` detaches
		// the work and treats a departed subscriber as "client went away".
		if (ExecuteRequest.IsValid())
		{
			ExecuteRequest->CancelRequest();
			ExecuteRequest.Reset();
		}
	}

	if (Callbacks.OnProgress)
	{
		Callbacks.OnProgress(Summary->Progress, Summary->PollStatus);
	}

	if (Summary->IsFailed())
	{
		const FText Message = Summary->Message.IsEmpty()
			? LOCTEXT("GenerationFailed", "The generation failed.")
			: FText::FromString(Summary->Message);

		// The execution itself failed, so there is nothing on the server worth protecting; ack so the
		// registry is not left holding a dead entry.
		FUnrealCanvasServerClient::Get().PostJson(UnrealCanvasRoutes::AckPath, UnrealCanvasRoutes::ExecutionIdBody(ExecutionId), FOnUnrealCanvasResponse());
		Finish(false, Message, false);
		return;
	}

	if (Summary->IsDone())
	{
		BeginClaim();
	}
}

void FUnrealCanvasExecutionDriver::BeginClaim()
{
	bClaiming = true;

	// Attach, not persist. The outputs came down the execute stream this driver cancelled the moment
	// the poll confirmed registration -- and attach is how a client that dropped that stream gets them
	// back. For an execution the poll has just called done, `execution_sse` publishes one terminal
	// event and closes, so this is a short buffered request rather than the open-ended one the header
	// on PostStream warns about.
	TWeakPtr<FUnrealCanvasExecutionDriver> WeakDriver = AsShared();
	FUnrealCanvasServerClient::Get().PostStream(UnrealCanvasRoutes::AttachPath, UnrealCanvasRoutes::ExecutionIdBody(ExecutionId),
		FOnUnrealCanvasResponse::CreateLambda([WeakDriver](const FUnrealCanvasResponse& Response)
	{
		TSharedPtr<FUnrealCanvasExecutionDriver> Pinned = WeakDriver.Pin();
		if (!Pinned.IsValid() || Pinned->bFinished)
		{
			return;
		}

		Pinned->bClaiming = false;

		FUnrealCanvasExecutionOutcome Outcome;
		Outcome.ExecutionId = Pinned->ExecutionId;

		// A stream that will not yield outputs is the same class of failure as no reply at all: the
		// outputs are still on the server and this deliberately does NOT ack, so a retry can claim them.
		if (!Response.bSuccess)
		{
			Pinned->Finish(false, Response.ErrorText, false);
			return;
		}
		if (!FUnrealCanvasExecutionOutcome::ParseExecutionStream(
				Response.Body, Pinned->Request, Pinned->ExecutionId, Outcome))
		{
			Pinned->Finish(false, Outcome.Error, false);
			return;
		}

		Outcome.bSuccess = true;

		UE_LOGF(LogUnrealCanvasClient, Log, "[driver] claimed %ls/%ls execution=%ls outputs=%d",
			*Pinned->Request.CanvasId, *Pinned->Request.NodeId, *Pinned->ExecutionId, Outcome.OutputValues.Num());

		// Hand the caller the result BEFORE acking. A crash between "the server has the outputs" and
		// "the caller recorded them" has to stay recoverable, and an acked execution is gone.
		const FString AckId = Pinned->ExecutionId;
		FUnrealCanvasExecutionCallbacks Callbacks = MoveTemp(Pinned->Callbacks);
		Pinned->bFinished = true;
		FUnrealCanvasExecutionPump::Get().Remove(Pinned.Get());

		if (Callbacks.OnDone)
		{
			Callbacks.OnDone(Outcome);
		}

		FUnrealCanvasServerClient::Get().PostJson(UnrealCanvasRoutes::AckPath, UnrealCanvasRoutes::ExecutionIdBody(AckId), FOnUnrealCanvasResponse());
	}));
}

void FUnrealCanvasExecutionDriver::Cancel()
{
	if (bFinished)
	{
		return;
	}

	// Idempotent server-side, and a no-op for an id it has never heard of -- so an execution
	// cancelled before it ever registered costs one harmless request rather than a special case.
	FUnrealCanvasServerClient::Get().PostJson(UnrealCanvasRoutes::CancelPath, UnrealCanvasRoutes::ExecutionIdBody(ExecutionId), FOnUnrealCanvasResponse());

	UE_LOGF(LogUnrealCanvasClient, Log, "[driver] cancel %ls/%ls execution=%ls",
		*Request.CanvasId, *Request.NodeId, *ExecutionId);

	// Deliberately no ack: the cancel races the provider, and an execution that finished in the
	// instant before the request landed still holds its outputs. Leaving it unacked destroys nothing
	// and the registry expires it.
	Finish(false, LOCTEXT("Cancelled", "Cancelled."), true);
}

void FUnrealCanvasExecutionDriver::Finish(bool bSuccess, const FText& Message, bool bCancelled)
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;

	// The pump usually holds the last reference, so dropping out of it below would destroy this
	// object underneath the rest of the method. Pinned for the duration.
	TSharedRef<FUnrealCanvasExecutionDriver> Self = AsShared();

	if (ExecuteRequest.IsValid())
	{
		ExecuteRequest->CancelRequest();
		ExecuteRequest.Reset();
	}

	FUnrealCanvasExecutionOutcome Outcome;
	Outcome.bSuccess = bSuccess;
	Outcome.bCancelled = bCancelled;
	Outcome.Error = Message;
	Outcome.ExecutionId = ExecutionId;

	// Moved out first: the callback may start the next run, and a driver that is still in the pump
	// while its own completion runs is a driver that can be polled mid-teardown.
	FUnrealCanvasExecutionCallbacks Fired = MoveTemp(Callbacks);
	FUnrealCanvasExecutionPump::Get().Remove(this);

	if (Fired.OnDone)
	{
		Fired.OnDone(Outcome);
	}
}

#undef LOCTEXT_NAMESPACE
