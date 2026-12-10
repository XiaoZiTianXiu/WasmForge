// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HttpFwd.h"
#include "UnrealCanvasLlmRequest.h"
#include "UnrealCanvasRunStateStore.h"

class FUnrealCanvasBoardDoc;
struct FUnrealCanvasRunContext;

/**
 * Running `llm` nodes ON A CANVAS DOCUMENT: the one dispatch route that does not go through
 * the server.
 *
 * The call itself lives in UnrealCanvasLlmTransport, which has no document -- because there are two hosts
 * for it and only this one owns a canvas JSON. This class is the document half: build the request
 * from a node, record the answer as a `versions[]` entry, save. UUnrealCanvasBoardGenerator is the other
 * host and writes to an FValueStore instead.
 *
 * FUnrealCanvasRunCoordinator is the other route on this side, and this deliberately does not become part
 * of it. A service run's whole shape is the server's execution lifecycle -- mint an id, POST a stream
 * nobody can read, poll a registry, attach for the outputs, ack -- and every field of its FActiveRun
 * exists to serve one of those steps. A Claude call has none of them: one buffered HTTP request
 * answers with the whole result. Threading it through the coordinator would mean making the execution
 * id, the poll, the claim and the ack all conditional, which is five branches through the code that
 * runs every real generation, to spare one small class.
 *
 * What it does share is its *interface*, on purpose: the same `Start` signature, the same
 * `Cancel`/`IsRunning`, the same `OnRunFinished` shape, the same FUnrealCanvasRunStateStore writes. That is
 * what lets the two call sites that choose between them -- FUnrealCanvasRunLauncher and FUnrealCanvasRunChain --
 * choose with one predicate (FUnrealCanvasLlmRequest::Handles) rather than know anything about either
 * route, and it is why an `llm` node inside a chain queues, runs, reports and cancels like any other
 * step.
 *
 * The lifecycle of one run:
 *
 *  1. **Build** the request from the document (FUnrealCanvasLlmRequest::Build). A refusal here is a refusal
 *     to dispatch -- an unresolved prompt pin is a generation that answers the wrong question.
 *  2. **Encode** the images (UnrealCanvasLlmTransport::EncodeImages). An image that cannot be encoded fails
 *     the run rather than being dropped, for the same reason step 1 refuses.
 *  3. **Send** (UnrealCanvasLlmTransport::Send) -- credentials, the POST, and the first text block. May
 *     complete on a later tick, because resolving a key can need the server.
 *  4. **Record** a version on the node (FUnrealCanvasRunCoordinator::AppendResultVersion) and save.
 *
 * There is nothing to ack and no `_pendingExecutions` claim, because there is no server-side
 * execution to recover: an editor restart mid-call loses the call. That is a real difference from a
 * generation and the honest one -- a claim naming an execution nobody is tracking would be a promise
 * this route cannot keep.
 *
 * Game thread only, like everything it calls.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasLlmRun
{
public:
	/** Process-wide, like the coordinator it sits beside. */
	static FUnrealCanvasLlmRun& Get();

	/**
	 * Dispatch one `llm` node.
	 *
	 * Signature-identical to FUnrealCanvasRunCoordinator::Start so a call site can pick a route without
	 * reshaping its arguments. `Context` is used for its result cache only -- there is no schema and
	 * no service registry on this path -- and it is taken whole anyway, because a caller that had to
	 * know which third of the context this route reads would be a caller that knows about the route.
	 *
	 * Returns false with a reason fit to show a user, and having changed nothing.
	 */
	bool Start(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FString& CanvasId,
		const FString& NodeId,
		const FUnrealCanvasRunContext& Context,
		const TArray<FString>& CanvasPath,
		const FUnrealCanvasExternalInputs& External,
		FText& OutError);

	/** Stop a call in flight. Unlike a generation there is nothing left running anywhere afterwards:
	 *  the provider may still finish and bill it, but no result is coming back to anyone. */
	void Cancel(const FUnrealCanvasRunKey& Key);

	/** Cancel everything. What closing a project does. */
	void CancelAll();

	bool IsRunning(const FUnrealCanvasRunKey& Key) const { return Runs.Contains(Key); }

	/** How many calls are in flight. For the debug dump and for tests. */
	int32 NumActive() const { return Runs.Num(); }

	/** Fired once per run when it stops, for any reason. Same signature as the coordinator's, so a
	 *  subscriber can bind one handler to both. */
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnRunFinished, const FUnrealCanvasRunKey& /*Key*/, bool /*bSuccess*/, const FText& /*Message*/);
	FOnRunFinished& OnRunFinished() { return FinishedEvent; }

private:
	FUnrealCanvasLlmRun() = default;

	struct FActiveRun
	{
		FUnrealCanvasRunKey Key;
		TArray<FString> CanvasPath;
		TSharedPtr<FUnrealCanvasBoardDoc> Doc;

		FUnrealCanvasLlmRequest Request;

		/** Positional against `Request.Images`; an entry may be invalid, which ToMessagesJson skips.
		 *  Positions are held rather than compacted so `Image 3` stays the third image. */
		TArray<FUnrealCanvasVisionImage> Encoded;

		double StartedAtMs = 0.0;

		/** Held so a Cancel can stop it. Null while credentials are still resolving. */
		FHttpRequestPtr Http;

		/** Set by Cancel. The HTTP callback consults it because a cancelled UE request reports the same
		 *  Unreachable failure a dropped connection does, and the two mean opposite things to the user. */
		bool bCancelled = false;
	};

	/** Shared so an async callback can hold its run without holding the map. A TMap of values would
	 *  rehash under the second concurrent dispatch and leave the first callback pointing at freed
	 *  storage -- and two LLM nodes running at once is the ordinary case in a chain. */
	TMap<FUnrealCanvasRunKey, TSharedRef<FActiveRun>> Runs;

	/** Record the reply as a version and save. Everything here is about the document and nothing about
	 *  HTTP, which is the line this class sits on: UnrealCanvasLlmTransport owns the other side of it. */
	void Persist(const TSharedRef<FActiveRun>& Run, const FString& Text);

	void Fail(const FUnrealCanvasRunKey& Key, const FText& Error);
	void Finish(const FUnrealCanvasRunKey& Key, bool bSuccess, const FText& Message);

	FOnRunFinished FinishedEvent;
};
