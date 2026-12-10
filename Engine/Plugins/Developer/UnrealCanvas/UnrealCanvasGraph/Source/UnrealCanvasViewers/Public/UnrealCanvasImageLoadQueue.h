// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FSlateDynamicImageBrush;
class SWidget;

/**
 * A number the requester keeps current, and the queue reads when it picks what to run next.
 *
 * Shared rather than copied into the request, because the answer changes AFTER the request is made
 * and that is the entire point: a tile the user has just scrolled to should be decoded next, not
 * behind the two hundred that were queued while it was off screen. A request submitted at the back
 * of a saturated queue is re-ranked every time a slot frees.
 */
struct FUnrealCanvasImageLoadPriority
{
	int64 Value = 0;
};

using FUnrealCanvasImageLoadPriorityRef = TSharedRef<FUnrealCanvasImageLoadPriority>;

/** What the readout needs: how far through the current batch of decodes the editor is. */
struct FUnrealCanvasImageLoadStatus
{
	/** Requests in this batch that have finished -- decoded, failed, or cancelled. */
	int32 Done = 0;

	/** Requests admitted since the queue was last idle. Resets to zero when it drains. */
	int32 Total = 0;

	int32 InFlight = 0;
	int32 Pending = 0;

	bool IsBusy() const { return InFlight + Pending > 0; }
};

/**
 * Every still image the editor decodes, ordered by what the user is looking at and capped so a
 * canvas open cannot flood the thread pool.
 *
 * Before this existed, `SUnrealCanvasImagePreview::BeginLoad` fired one unbounded `Async(ThreadPool, …)`
 * per widget at construct time. On a forty-node canvas that is fine; on the 171-node canvases in
 * this corpus it is a hundred and seventy simultaneous 4K decodes in arbitrary order, and the tiles
 * under the user's cursor finish whenever they happen to finish. The web UI solved the same problem
 * from the other end (prime the containers in the viewport first, schedule the rest in
 * the background), and had to compute "what is in front of the user" explicitly because the DOM
 * does not tell it.
 *
 * Slate does tell it. A widget is painted only if it was arranged and not culled, and SGraphPanel
 * culls off-screen nodes out of `GetVisibleChildren` -- so "the frame this widget last painted on"
 * IS the visibility signal, for node bodies, face tiles, summary-grid cells and version strips
 * alike, with nothing to plumb and nothing to keep in sync. That is why the priority is a shared
 * number the requester stamps rather than a value passed in.
 *
 * Concurrency comes from `UnrealCanvas.ImageLoad.MaxConcurrent`. Game thread only, except for the decode
 * itself.
 */
class UNREALCANVASVIEWERS_API FUnrealCanvasImageLoadQueue
{
public:
	/** Process-wide instance. Tests build their own -- see `StartWork`. */
	static FUnrealCanvasImageLoadQueue& Get();

	FUnrealCanvasImageLoadQueue() = default;
	virtual ~FUnrealCanvasImageLoadQueue() = default;

	/** Game thread, once the decode has finished or failed. A null brush plus an empty error is a
	 *  request that was dropped because its owner died, and no caller ever sees it. */
	DECLARE_DELEGATE_TwoParams(FOnImageLoaded, TSharedPtr<FSlateDynamicImageBrush> /*Brush*/, const FString& /*Error*/);

	struct FRequest
	{
		/** The result file. The cheaper mip standing in for it is picked on the worker. */
		FString Path;

		/** Longest edge this will be drawn at; 0 is full resolution. */
		int32 MaxDim = 0;

		/** Brush-cache key, computed by the caller because it is also what the caller checked for a
		 *  hit before deciding to queue at all. */
		FName ResourceName;

		/** Dropped without running when this dies. A canvas the user closed mid-open must not keep
		 *  decoding into widgets that no longer exist. */
		TWeakPtr<SWidget> Owner;

		/** Bigger runs sooner. Read at dispatch, never at submit. */
		FUnrealCanvasImageLoadPriorityRef Priority = MakeShared<FUnrealCanvasImageLoadPriority>();

		FOnImageLoaded OnLoaded;
	};

	/**
	 * Admits a request and runs it as soon as a slot and its turn come up.
	 *
	 * Returns a ticket for `Cancel`. Never runs the completion inline, even for a request it can
	 * dispatch immediately: a caller that has not finished constructing itself must not be called
	 * back from inside its own constructor.
	 */
	uint64 Submit(FRequest&& Request);

	/** Forgets a request that has not started. One already in flight is left to finish -- its
	 *  completion is dropped instead, which is the same outcome for one wasted decode. */
	void Cancel(uint64 Ticket);

	FUnrealCanvasImageLoadStatus GetStatus() const;

	/** How many decodes may run at once. Reads `UnrealCanvas.ImageLoad.MaxConcurrent`; tests set it. */
	int32 GetMaxConcurrent() const;
	void SetMaxConcurrentForTest(int32 InMax) { MaxConcurrentOverride = InMax; }

protected:
	/**
	 * Kicks the decode for a request that has reached the front.
	 *
	 * Virtual purely so a test can run the queue with no disk and no thread pool: everything about
	 * this class that is worth asserting -- the order requests are dispatched in, the cap, what a
	 * cancellation does, what the counters say -- is scheduling, not pixels, and a test that had to
	 * decode real files to reach it would be measuring the image wrapper instead.
	 */
	virtual void StartWork(uint64 Ticket, const FRequest& Request);

	/** Reports work started by `StartWork` as finished, on the game thread. */
	void FinishWork(uint64 Ticket, TSharedPtr<FSlateDynamicImageBrush> Brush, const FString& Error);

private:
	/** Dispatches as many pending requests as the cap allows, best first. */
	void Pump();

	struct FEntry
	{
		uint64 Ticket = 0;
		FRequest Request;
	};

	TArray<FEntry> Pending;

	/** Requests handed to `StartWork` and not yet finished, held by ticket rather than counted: the
	 *  completion delegate has to survive dispatch, and absence from this map is exactly what makes a
	 *  cancelled in-flight decode land silently instead of being counted twice. */
	TMap<uint64, FRequest> InFlight;

	uint64 NextTicket = 0;

	/**
	 * Batch accounting for the readout.
	 *
	 * "Batch" is not a concept the callers have: it is simply everything admitted since the queue
	 * was last empty, which on a canvas open is exactly the canvas. Resetting on idle rather than
	 * accumulating forever is what makes `3 of 13` mean something.
	 */
	int32 BatchDone = 0;
	int32 BatchTotal = 0;

	int32 MaxConcurrentOverride = 0;
};
