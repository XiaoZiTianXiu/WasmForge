// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasImageLoadQueue.h"

#include "Async/Async.h"
#include "HAL/IConsoleManager.h"
#include "UnrealCanvasImageBrushCache.h"
#include "UnrealCanvasImageDecode.h"
#include "UnrealCanvasResultCache.h"

namespace
{
	/**
	 * Four rather than "as many as the pool has".
	 *
	 * The pool is shared with everything else the editor does off-thread, and a still decode is not
	 * latency-critical in itself -- what matters is that the FIRST few finish quickly, which a
	 * smaller cap makes more true rather than less: at a cap of 170 every decode finishes at roughly
	 * the same late moment, and at 4 the four the user is looking at finish first.
	 */
	int32 GUnrealCanvasImageLoadMaxConcurrent = 4;

	FAutoConsoleVariableRef CVarUnrealCanvasImageLoadMaxConcurrent(
		TEXT("UnrealCanvas.ImageLoad.MaxConcurrent"),
		GUnrealCanvasImageLoadMaxConcurrent,
		TEXT("How many result images Unreal Canvas decodes at once. Lower means the visible tiles land sooner."),
		ECVF_Default);

	/**
	 * Slows each decode down so the progress readout can be looked at.
	 *
	 * Not a knob anyone would want, and it exists because of a real hole in what can be checked: the
	 * whole visible life of the readout is inside the canvas-open call, and the harness drives that
	 * call over the same game thread the editor would have to be free to answer on. So the one surface
	 * built to say "work is happening" is the one surface a check can never catch happening.
	 *
	 * Everything else was tried first. The state channel is written per paint and does observe the
	 * open, which is how the cap and the drain are gated -- but it cannot read the widget, so it cannot
	 * tell a correct readout from a missing one. Re-opening the same canvas decodes nothing (the brush
	 * cache answers), and a second canvas is a second blocking open. Sleeping on the worker is the
	 * cheapest honest way to make the interval wide enough to sample, and it costs nothing at 0.
	 */
	int32 GUnrealCanvasImageLoadDebugDelayMs = 0;

	FAutoConsoleVariableRef CVarUnrealCanvasImageLoadDebugDelay(
		TEXT("UnrealCanvas.ImageLoad.DebugDelayMs"),
		GUnrealCanvasImageLoadDebugDelayMs,
		TEXT("Debug: pause this many ms on the worker before each decode, so the progress readout stays up long enough to observe. 0 disables."),
		ECVF_Cheat);
}

FUnrealCanvasImageLoadQueue& FUnrealCanvasImageLoadQueue::Get()
{
	static FUnrealCanvasImageLoadQueue Instance;
	return Instance;
}

int32 FUnrealCanvasImageLoadQueue::GetMaxConcurrent() const
{
	return MaxConcurrentOverride > 0 ? MaxConcurrentOverride : FMath::Max(1, GUnrealCanvasImageLoadMaxConcurrent);
}

uint64 FUnrealCanvasImageLoadQueue::Submit(FRequest&& Request)
{
	// Idle means the last batch is over, and the next thing admitted starts a new one. Done before
	// the entry goes in so the first request of a canvas open reads as 0 of 1 rather than 0 of 141.
	if (Pending.Num() == 0 && InFlight.Num() == 0)
	{
		BatchDone = 0;
		BatchTotal = 0;
	}

	const uint64 Ticket = ++NextTicket;
	++BatchTotal;

	Pending.Add(FEntry{ Ticket, MoveTemp(Request) });
	Pump();

	return Ticket;
}

void FUnrealCanvasImageLoadQueue::Cancel(uint64 Ticket)
{
	const int32 Index = Pending.IndexOfByPredicate([Ticket](const FEntry& Entry) { return Entry.Ticket == Ticket; });
	if (Index != INDEX_NONE)
	{
		Pending.RemoveAt(Index);

		// Counted as done rather than taken off the total: the readout is a progress reading, and a
		// total that shrinks under it would run backwards.
		++BatchDone;
		return;
	}

	// In flight. Forgetting the ticket is what makes its completion a no-op; the decode is already on
	// a worker and interrupting it would cost more than letting it land unheard.
	if (InFlight.Remove(Ticket) > 0)
	{
		++BatchDone;
		Pump();
	}
}

FUnrealCanvasImageLoadStatus FUnrealCanvasImageLoadQueue::GetStatus() const
{
	FUnrealCanvasImageLoadStatus Status;
	Status.Done = BatchDone;
	Status.Total = BatchTotal;
	Status.InFlight = InFlight.Num();
	Status.Pending = Pending.Num();
	return Status;
}

void FUnrealCanvasImageLoadQueue::Pump()
{
	while (InFlight.Num() < GetMaxConcurrent() && Pending.Num() > 0)
	{
		// The best pending request, chosen now rather than when it was submitted -- see the priority
		// comment on the header. A linear scan because the ranking changes underneath any ordered
		// structure we might keep: a heap sorted at insert would hand out yesterday's answer.
		int32 BestIndex = INDEX_NONE;
		int64 BestPriority = MIN_int64;
		for (int32 Index = 0; Index < Pending.Num(); ++Index)
		{
			const FEntry& Entry = Pending[Index];

			// An owner that has died takes its request with it, dropped here rather than filtered up
			// front because dying is something a widget does at any moment, including while it is
			// sitting in this queue.
			if (!Entry.Request.Owner.IsValid())
			{
				Pending.RemoveAt(Index);
				--Index;
				++BatchDone;
				continue;
			}

			const int64 Priority = Entry.Request.Priority->Value;
			if (BestIndex == INDEX_NONE || Priority > BestPriority)
			{
				BestIndex = Index;
				BestPriority = Priority;
			}
		}

		if (BestIndex == INDEX_NONE)
		{
			break;
		}

		FEntry Entry = MoveTemp(Pending[BestIndex]);
		Pending.RemoveAt(BestIndex);

		const uint64 Ticket = Entry.Ticket;
		const FRequest& Request = InFlight.Add(Ticket, MoveTemp(Entry.Request));

		StartWork(Ticket, Request);
	}
}

void FUnrealCanvasImageLoadQueue::StartWork(uint64 Ticket, const FRequest& Request)
{
	const FString RequestedPath = Request.Path;
	const int32 RequestedMaxDim = Request.MaxDim;
	const FName ResourceName = Request.ResourceName;

	// `this` is the process-wide instance -- a function-local static that outlives every widget and
	// every canvas -- so capturing it raw is sound here in a way it would not be for a member of
	// something a document owns. A test subclass never reaches this code: it overrides StartWork.
	Async(EAsyncExecution::ThreadPool,
		[this, Ticket, RequestedPath, RequestedMaxDim, ResourceName]()
		{
			// Read on the worker so a check can turn it on partway through a batch and have the rest of
			// that batch honour it.
			if (const int32 DelayMs = GUnrealCanvasImageLoadDebugDelayMs; DelayMs > 0)
			{
				FPlatformProcess::Sleep(DelayMs / 1000.f);
			}

			// Picked on the worker, not at submit: it is a pair of stats, and doing it here is what
			// keeps the game thread out of the file system while a canvas is opening.
			const FString DisplayPath = FUnrealCanvasResultCache::FindDisplayFile(RequestedPath, RequestedMaxDim);

			FUnrealCanvasDecodedImage Decoded;
			FString Error;
			const bool bOk = UnrealCanvasImageDecode::DecodeFile(DisplayPath, RequestedMaxDim, Decoded, Error);

			AsyncTask(ENamedThreads::GameThread,
				[this, Ticket, ResourceName, bOk, Decoded = MoveTemp(Decoded), Error = MoveTemp(Error)]() mutable
				{
					// Uploaded before the ticket is checked, deliberately: the brush cache is keyed by
					// file and display size, so a decode whose requester has gone is still worth
					// keeping for the next widget that asks for the same picture.
					TSharedPtr<FSlateDynamicImageBrush> Brush;
					if (bOk)
					{
						Brush = FUnrealCanvasImageBrushCache::Get().Store(ResourceName, Decoded);
					}

					FinishWork(Ticket, Brush, Error);
				});
		});
}

void FUnrealCanvasImageLoadQueue::FinishWork(
	uint64 Ticket, TSharedPtr<FSlateDynamicImageBrush> Brush, const FString& Error)
{
	FRequest Request;
	if (!InFlight.RemoveAndCopyValue(Ticket, Request))
	{
		// Cancelled while in flight. Already counted, and its requester has said it no longer wants
		// the answer -- counting it again would push `done` past `total`.
		return;
	}

	++BatchDone;

	// Before the pump: the requester may submit its next file from inside this call (a version step
	// does exactly that), and it should join the same batch rather than start a new one.
	Request.OnLoaded.ExecuteIfBound(Brush, Error);

	Pump();
}
