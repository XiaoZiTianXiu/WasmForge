// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"

class FUnrealCanvasBoardDoc;

/**
 * Coalesces canvas writes, so an interaction costs one save rather than one save per event.
 *
 * The direct alternative -- every edit calls FUnrealCanvasBoardDoc::Save -- is what the run coordinator
 * does, and it is right there because a finished generation is a rare, discrete event worth writing
 * immediately. Interactive editing is neither. Dragging five selected nodes calls the commit path
 * five times in one mouse-up, and a document of a few megabytes PUT five times over HTTP for one
 * gesture is not a saving to argue about. So edits schedule instead: the first one starts a short
 * timer, later ones inside the window fold into it, and the document is written once when the user
 * stops.
 *
 * Three properties are load-bearing and each cost a line:
 *
 * - **Strong reference to the document.** An edit the user made must land even if the tab that made
 *   it closes a moment later, and the debounce window is exactly long enough for that race to be
 *   real. The queue holds the document alive until its bytes are written.
 * - **One write in flight per canvas.** Overlapping PUTs of the same canvas can land out of order and
 *   leave the older document on disk. An edit that arrives while a write is in flight marks the entry
 *   and is written again after it completes, rather than being dispatched alongside it.
 * - **Failure is reported, not retried.** A save that fails leaves the document dirty (that is
 *   FUnrealCanvasBoardDoc's own contract) and fires OnWritten with the error. Retrying on a timer against
 *   an unreachable server turns one visible failure into an invisible loop, and the next edit
 *   reschedules anyway.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasBoardSaveQueue
{
public:
	/** Fires once per completed write, on the game thread, success or failure. */
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWritten, const FString& /*CanvasId*/, bool /*bSuccess*/, const FText& /*Error*/);

	/** Process-wide. Documents are shared between the graph view, the maximized view and the run
	 *  coordinator, so a per-view queue would be several queues racing over one file. */
	static FUnrealCanvasBoardSaveQueue& Get();

	/** Write this document back shortly. Repeated calls inside the window coalesce into one write. */
	void Schedule(const TSharedRef<FUnrealCanvasBoardDoc>& Doc);

	/** Dispatch everything pending now, ignoring the debounce. For shutdown and for tests. */
	void FlushPending();

	/** True while anything is waiting or in flight -- what a test or a close-confirm waits on. */
	bool IsBusy() const { return Pending.Num() > 0; }

	/**
	 * How many times this canvas has been dispatched to the server this session.
	 *
	 * Published on the debug channel, because coalescing is the entire reason this class exists and
	 * without a count it is not observable: five PUTs and one PUT leave the same document on disk, so
	 * every assertion a check could otherwise make passes either way. Counts dispatches rather than
	 * successes -- the question is how much traffic a gesture cost, and a failed write cost it too.
	 */
	int32 WriteCount(const FString& CanvasId) const { return Writes.FindRef(CanvasId); }

	/**
	 * Forget every count, so a check has a zero to measure from. `UnrealCanvas.Canvas.ResetWriteCount`.
	 *
	 * The counts are session-scoped and cumulative, which is right for the question they answer, and
	 * wrong for a gate run twice against one editor: the second run opens a canvas that already reads
	 * three writes and fails "opening cost no writes" for a reason that is entirely its own history.
	 * The alternative is restarting the editor per run -- about a minute -- which is the kind of tax
	 * that ends with the check not being run. Nothing in the product reads these counts.
	 */
	void ResetWriteCounts() { Writes.Reset(); }

	FOnWritten& OnWritten() { return WrittenEvent; }

	/** How long an edit waits for the next one before the document is written. */
	static constexpr double DebounceSeconds = 0.5;

private:
	FUnrealCanvasBoardSaveQueue() = default;
	~FUnrealCanvasBoardSaveQueue();

	struct FEntry
	{
		TSharedPtr<FUnrealCanvasBoardDoc> Doc;
		double DueAtSeconds = 0.0;
		bool bInFlight = false;

		/** Edited again while its bytes were in flight; write once more when that write lands. */
		bool bDirtyAgain = false;
	};

	bool Tick(float DeltaSeconds);
	void EnsureTicking();
	void Dispatch(const FString& CanvasId);

	/**
	 * Keyed by canvas id rather than by document pointer: the invariant worth enforcing is one writer
	 * per canvas, and FUnrealCanvasBoardDocCache already guarantees one open document per id, so the two
	 * agree. Keying on the pointer would let two documents for one canvas queue independently and
	 * overwrite each other, which is the failure this key makes unrepresentable.
	 */
	TMap<FString, FEntry> Pending;

	/** Dispatches per canvas id, for WriteCount. Grows with canvases edited, not with edits. */
	TMap<FString, int32> Writes;

	FTSTicker::FDelegateHandle TickHandle;
	FOnWritten WrittenEvent;
};
