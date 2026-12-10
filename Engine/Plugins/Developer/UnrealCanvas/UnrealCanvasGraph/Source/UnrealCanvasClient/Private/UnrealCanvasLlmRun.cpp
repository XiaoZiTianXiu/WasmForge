// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasLlmRun.h"

#include "Interfaces/IHttpRequest.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasLlmTransport.h"
#include "UnrealCanvasNodeRunState.h"
#include "UnrealCanvasRunCoordinator.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasLlmRun"

FUnrealCanvasLlmRun& FUnrealCanvasLlmRun::Get()
{
	static FUnrealCanvasLlmRun Instance;
	return Instance;
}

// ─────────────────────────────────────────────────────────────────────────────
// Dispatch
// ─────────────────────────────────────────────────────────────────────────────

bool FUnrealCanvasLlmRun::Start(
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

	// Refused up front for the same reason the coordinator refuses it: a call whose answer has nowhere
	// to be recorded is a call worth not paying for.
	if (!Doc->CanSave())
	{
		OutError = FText::Format(
			LOCTEXT("DocReadOnlyFmt", "This canvas is open read-only, so a result could not be recorded on it: {0}"),
			Doc->GetLossyLoadReason());
		return false;
	}

	FUnrealCanvasLlmRequest Request;
	if (!FUnrealCanvasLlmRequest::Build(*Doc, CanvasId, NodeId, Context.Cache, External, Request, OutError))
	{
		return false;
	}

	if (Request.UnmappedPins.Num() > 0)
	{
		OutError = UnrealCanvasRunRequestText::DescribeUnmappedPins(Request.UnmappedPins);
		return false;
	}

	// Encoded before anything is dispatched or any state is written, because an image that cannot be
	// encoded is a refusal and not a degradation. See UnrealCanvasLlmTransport::EncodeImages.
	TArray<FUnrealCanvasVisionImage> Encoded;
	if (!UnrealCanvasLlmTransport::EncodeImages(Request, Encoded, OutError))
	{
		return false;
	}

	TSharedRef<FActiveRun> Run = MakeShared<FActiveRun>();
	Run->Key = Key;
	Run->CanvasPath = CanvasPath;
	Run->Doc = Doc;
	Run->Request = MoveTemp(Request);
	Run->Encoded = MoveTemp(Encoded);
	Run->StartedAtMs = FUnrealCanvasNodeRunState::NowMs();

	// The chip lights before the credentials are resolved, and stays indeterminate for the whole call:
	// there is no progress channel here, and there is nothing honest to put on a bar. The alternative
	// is a Run button that does nothing visible until the answer arrives.
	FUnrealCanvasNodeRunState Starting;
	Starting.Status = EUnrealCanvasNodeStatus::Running;
	Starting.RunStartedAtMs = Run->StartedAtMs;
	FUnrealCanvasRunStateStore::Get().Set(Key, Starting, CanvasPath);

	Runs.Add(Key, Run);

	UE_LOGF(LogUnrealCanvasClient, Log, "[llm] dispatch %ls/%ls model=%ls images=%d",
		*CanvasId, *NodeId, *Run->Request.Model, Run->Request.Images.Num());

	// May answer inline (a key in UE settings, the normal case) or on a later tick (the server
	// fallback). Either way the run is already tracked, so a Cancel arriving in between finds it.
	UnrealCanvasLlmTransport::Send(Run->Request, Run->Encoded,
		[this, Key](const UnrealCanvasLlmTransport::FReply& Reply)
		{
			TSharedRef<FActiveRun>* Found = Runs.Find(Key);
			if (!Found)
			{
				// Cancelled, or the canvas closed. Nothing to report -- Cancel already reported.
				return;
			}

			(*Found)->Http.Reset();

			if ((*Found)->bCancelled)
			{
				// A cancelled UE request reports the same connection failure a dropped one does, so the
				// flag is the only thing that can tell them apart -- and "you stopped it" must not read
				// as "it broke".
				return;
			}

			if (!Reply.bSuccess)
			{
				Fail(Key, Reply.Error);
				return;
			}

			Persist(*Found, Reply.Text);
		},
		[this, Key](FHttpRequestPtr Issued)
		{
			// Held so a Cancel can stop it. Null until here, which is the window in which a cancel has
			// nothing to stop -- and does not need to, because the completion handler above finds no run.
			if (TSharedRef<FActiveRun>* Found = Runs.Find(Key))
			{
				(*Found)->Http = Issued;
			}
		});

	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// Write-back
// ─────────────────────────────────────────────────────────────────────────────

void FUnrealCanvasLlmRun::Persist(const TSharedRef<FActiveRun>& Run, const FString& Text)
{
	const FUnrealCanvasRunKey Key = Run->Key;

	if (!Run->Doc.IsValid())
	{
		Fail(Key, LOCTEXT("DocGone", "The canvas was closed before the answer could be recorded."));
		return;
	}

	// Nothing to persist to a server and no blob to write: the answer IS the result. There is no
	// `/api/services/persist` step and no ack, because no execution was ever registered -- see the
	// header on why that is honest rather than a shortcut.
	FText WriteError;
	if (!FUnrealCanvasRunCoordinator::AppendResultVersion(*Run->Doc, Key.NodeId, Run->Request.BuildResultVersion(Text), WriteError))
	{
		Fail(Key, WriteError);
		return;
	}

	// Saved outright rather than debounced through FUnrealCanvasBoardSaveQueue: this is a paid answer that
	// exists nowhere else, and unlike a generation there is no server-side copy a reopen could reclaim.
	Run->Doc->Save([this, Key](bool bSuccess, const FText& Error)
	{
		if (!bSuccess)
		{
			Fail(Key, Error);
			return;
		}

		if (!Runs.Contains(Key))
		{
			// Cancelled or closed mid-save. The version did land, so nothing is lost, and this run is no
			// longer anybody's to finish.
			UE_LOGF(LogUnrealCanvasClient, Log, "[llm] saved %ls/%ls after the run stopped being tracked",
				*Key.CanvasId, *Key.NodeId);
			return;
		}

		UE_LOGF(LogUnrealCanvasClient, Log, "[llm] recorded %ls/%ls", *Key.CanvasId, *Key.NodeId);
		Finish(Key, true, FText::GetEmpty());
	});
}

// ─────────────────────────────────────────────────────────────────────────────
// Ending a run
// ─────────────────────────────────────────────────────────────────────────────

void FUnrealCanvasLlmRun::Cancel(const FUnrealCanvasRunKey& Key)
{
	TSharedRef<FActiveRun>* Found = Runs.Find(Key);
	if (!Found)
	{
		return;
	}

	// Set before the request is cancelled, so the completion callback that cancelling triggers can tell
	// it apart from a dropped connection.
	(*Found)->bCancelled = true;

	UE_LOGF(LogUnrealCanvasClient, Log, "[llm] cancelled %ls/%ls", *Key.CanvasId, *Key.NodeId);

	// Reported as a stop, not an error: the chip clears rather than turning red, which matches every
	// other cancel in the editor.
	FUnrealCanvasRunStateStore::Get().Clear(Key);
	Finish(Key, false, LOCTEXT("Cancelled", "Stopped."));
}

void FUnrealCanvasLlmRun::CancelAll()
{
	TArray<FUnrealCanvasRunKey> Keys;
	Runs.GetKeys(Keys);
	for (const FUnrealCanvasRunKey& Key : Keys)
	{
		Cancel(Key);
	}
}

void FUnrealCanvasLlmRun::Fail(const FUnrealCanvasRunKey& Key, const FText& Error)
{
	TSharedRef<FActiveRun>* Found = Runs.Find(Key);
	if (!Found)
	{
		return;
	}

	UE_LOGF(LogUnrealCanvasClient, Warning, "[llm] failed %ls/%ls: %ls", *Key.CanvasId, *Key.NodeId, *Error.ToString());

	FUnrealCanvasNodeRunState State;
	State.Status = EUnrealCanvasNodeStatus::Error;
	State.ErrorMessage = Error.ToString();
	State.RunStartedAtMs = (*Found)->StartedAtMs;
	FUnrealCanvasRunStateStore::Get().Set(Key, State, (*Found)->CanvasPath);

	Finish(Key, false, Error);
}

void FUnrealCanvasLlmRun::Finish(const FUnrealCanvasRunKey& Key, bool bSuccess, const FText& Message)
{
	if (TSharedRef<FActiveRun>* Found = Runs.Find(Key))
	{
		if ((*Found)->Http.IsValid())
		{
			(*Found)->Http->CancelRequest();
			(*Found)->Http.Reset();
		}
		Runs.Remove(Key);
	}

	if (bSuccess)
	{
		// Cleared rather than left saying Done, exactly as the coordinator does: the node now has a
		// version, and the document is the right answer to what this node produced.
		FUnrealCanvasRunStateStore::Get().Clear(Key);
	}

	FinishedEvent.Broadcast(Key, bSuccess, Message);
}

#undef LOCTEXT_NAMESPACE
