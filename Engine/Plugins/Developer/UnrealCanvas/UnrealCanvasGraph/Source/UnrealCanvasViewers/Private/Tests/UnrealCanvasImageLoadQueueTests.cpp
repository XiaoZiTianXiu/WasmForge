// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasImageLoadQueue.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Widgets/SBoxPanel.h"

/**
 * The scheduling contract of the still-image queue, with no disk and no thread pool.
 *
 * Everything worth asserting about this class is scheduling: the order requests are dispatched in,
 * the cap, what a cancellation does to a request that has and has not started, and what the counters
 * say while it happens. None of that involves a pixel, and a test that decoded real files to reach it
 * would be measuring the image wrapper -- slowly, and with the actual subject buried under it. So
 * `StartWork` is overridden to record instead of decode, which is the reason it is virtual.
 *
 * The property this exists to protect is the one that is invisible in a running editor: a tile that
 * finishes late looks exactly like a tile that finished on time, so an ordering regression here shows
 * up only as "the canvas felt slow to open" months later, on someone else's machine.
 */
namespace UnrealCanvasImageLoadQueueTest
{
	/** The queue with its worker replaced by a ledger the test drives by hand. */
	class FTestQueue : public FUnrealCanvasImageLoadQueue
	{
	public:
		/** Tickets in the order they were dispatched. The whole point of the priority rule. */
		TArray<uint64> Dispatched;

		/** Completes a ticket the way a decode would, on the caller's thread. */
		void Complete(uint64 Ticket, const FString& Error = FString())
		{
			FinishWork(Ticket, nullptr, Error);
		}

	protected:
		virtual void StartWork(uint64 Ticket, const FRequest& Request) override
		{
			Dispatched.Add(Ticket);
		}
	};

	/** Something for a request to be owned by. Any widget will do -- the queue only ever asks whether
	 *  it is still alive. */
	TSharedRef<SWidget> MakeOwner()
	{
		return SNew(SHorizontalBox);
	}

	/** Submits with a caller-held priority so the test can change it afterwards, which is the case the
	 *  whole design turns on. */
	uint64 Submit(
		FTestQueue& Queue,
		const TSharedRef<SWidget>& Owner,
		const FUnrealCanvasImageLoadPriorityRef& Priority,
		int32* Completions = nullptr)
	{
		FUnrealCanvasImageLoadQueue::FRequest Request;
		Request.Path = TEXT("D:/fixture-test/does-not-exist/image.png");
		Request.MaxDim = 256;
		Request.ResourceName = FName(TEXT("UnrealCanvas.Test.Image"));
		Request.Owner = Owner;
		Request.Priority = Priority;
		if (Completions)
		{
			Request.OnLoaded = FUnrealCanvasImageLoadQueue::FOnImageLoaded::CreateLambda(
				[Completions](TSharedPtr<FSlateDynamicImageBrush>, const FString&) { ++*Completions; });
		}
		return Queue.Submit(MoveTemp(Request));
	}

	FUnrealCanvasImageLoadPriorityRef MakePriority(int64 Value)
	{
		const FUnrealCanvasImageLoadPriorityRef Priority = MakeShared<FUnrealCanvasImageLoadPriority>();
		Priority->Value = Value;
		return Priority;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasImageLoadQueueCapTest, "UnrealCanvas.ImageLoadQueue.Cap", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageLoadQueueCapTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasImageLoadQueueTest;

	FTestQueue Queue;
	Queue.SetMaxConcurrentForTest(2);

	const TSharedRef<SWidget> Owner = MakeOwner();
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Submit(Queue, Owner, MakePriority(0));
	}

	// ── The cap holds at submit ────────────────────────────────────────────────
	// This is the bug the class was written for: `SUnrealCanvasImagePreview` used to fire one unbounded
	// `Async(ThreadPool, …)` per widget at construct, so a 171-node canvas started 171 decodes in one
	// frame. Admitting six and running two is the entire fix.
	TestEqual(TEXT("two decodes are running"), Queue.Dispatched.Num(), 2);

	FUnrealCanvasImageLoadStatus Status = Queue.GetStatus();
	TestEqual(TEXT("four are waiting"), Status.Pending, 4);
	TestEqual(TEXT("the batch counts all six"), Status.Total, 6);
	TestEqual(TEXT("none has finished"), Status.Done, 0);
	TestTrue(TEXT("the queue is busy"), Status.IsBusy());

	// ── A slot frees exactly one ───────────────────────────────────────────────
	Queue.Complete(Queue.Dispatched[0]);
	TestEqual(TEXT("one more started"), Queue.Dispatched.Num(), 3);

	Status = Queue.GetStatus();
	TestEqual(TEXT("one has finished"), Status.Done, 1);
	TestEqual(TEXT("still two in flight"), Status.InFlight, 2);

	// ── Draining resets the batch ──────────────────────────────────────────────
	// Without this, `done / total` on the second canvas a user opens would read as a continuation of
	// the first, and the number would only ever grow. "Batch" is not a concept any caller has -- it is
	// simply everything admitted since the queue was last empty.
	// Walked by index rather than by "while busy, finish the newest": the array grows as each
	// completion pumps another request in behind it, and finishing the newest twice is a no-op that
	// spins forever.
	for (int32 Index = 0; Index < Queue.Dispatched.Num(); ++Index)
	{
		Queue.Complete(Queue.Dispatched[Index]);
	}
	TestEqual(TEXT("all six dispatched eventually"), Queue.Dispatched.Num(), 6);
	TestFalse(TEXT("the queue went idle"), Queue.GetStatus().IsBusy());

	Submit(Queue, Owner, MakePriority(0));
	Status = Queue.GetStatus();
	TestEqual(TEXT("the next canvas starts its own batch"), Status.Total, 1);
	TestEqual(TEXT("with nothing carried over"), Status.Done, 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasImageLoadQueuePriorityTest, "UnrealCanvas.ImageLoadQueue.Priority", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageLoadQueuePriorityTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasImageLoadQueueTest;

	FTestQueue Queue;
	Queue.SetMaxConcurrentForTest(1);

	const TSharedRef<SWidget> Owner = MakeOwner();

	// Three tiles queued at the same priority, which is what a canvas open looks like: nothing has
	// painted yet, so nothing is more urgent than anything else.
	const FUnrealCanvasImageLoadPriorityRef First = MakePriority(0);
	const FUnrealCanvasImageLoadPriorityRef Second = MakePriority(0);
	const FUnrealCanvasImageLoadPriorityRef Third = MakePriority(0);

	const uint64 TicketA = Submit(Queue, Owner, First);
	const uint64 TicketB = Submit(Queue, Owner, Second);
	const uint64 TicketC = Submit(Queue, Owner, Third);

	TestEqual(TEXT("the first submitted runs first"), Queue.Dispatched.Num(), 1);
	TestEqual(TEXT("and it is A"), Queue.Dispatched[0], TicketA);

	// ── The user scrolls, and C is now the tile under their cursor ─────────────
	// Raised AFTER submission, which is the whole reason the priority is a shared number rather than a
	// value copied into the request. In the editor this is `SUnrealCanvasImagePreview::OnPaint` stamping
	// `GFrameCounter`: a tile that just painted outranks two hundred that were queued while off screen.
	// A queue that ranked at submit would decode in scroll history order forever.
	Third->Value = 100;

	Queue.Complete(TicketA);

	TestEqual(TEXT("two have run"), Queue.Dispatched.Num(), 2);
	TestEqual(TEXT("the re-ranked request jumped the queue"), Queue.Dispatched[1], TicketC);

	Queue.Complete(TicketC);
	TestEqual(TEXT("and B follows last"), Queue.Dispatched.Last(), TicketB);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasImageLoadQueueCancelTest, "UnrealCanvas.ImageLoadQueue.Cancel", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageLoadQueueCancelTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasImageLoadQueueTest;

	FTestQueue Queue;
	Queue.SetMaxConcurrentForTest(1);

	const TSharedRef<SWidget> Owner = MakeOwner();
	int32 Completions = 0;

	const uint64 Running = Submit(Queue, Owner, MakePriority(0), &Completions);
	const uint64 Waiting = Submit(Queue, Owner, MakePriority(0), &Completions);

	// ── Cancelling something that has not started ──────────────────────────────
	// It never runs, and it still counts as done. Counted rather than removed from the total because
	// the readout is a progress reading: a total that shrank under it would run backwards, which reads
	// as work being added.
	Queue.Cancel(Waiting);

	FUnrealCanvasImageLoadStatus Status = Queue.GetStatus();
	TestEqual(TEXT("nothing is waiting any more"), Status.Pending, 0);
	TestEqual(TEXT("the cancellation counts as done"), Status.Done, 1);
	TestEqual(TEXT("the total is unchanged"), Status.Total, 2);
	TestEqual(TEXT("and it never ran"), Queue.Dispatched.Num(), 1);

	// ── Cancelling something already in flight ─────────────────────────────────
	// The decode is on a worker and interrupting it costs more than letting it land unheard, so the
	// completion is dropped instead. This is what stops a widget that has been pointed at a new file
	// from being handed the old one's picture.
	Queue.Cancel(Running);
	Status = Queue.GetStatus();
	TestEqual(TEXT("both are accounted for"), Status.Done, 2);
	TestFalse(TEXT("the queue is idle"), Status.IsBusy());

	Queue.Complete(Running);
	TestEqual(TEXT("the cancelled completion was not delivered"), Completions, 0);
	TestEqual(TEXT("and it was not counted twice"), Queue.GetStatus().Done, 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasImageLoadQueueOwnerTest, "UnrealCanvas.ImageLoadQueue.DeadOwner", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageLoadQueueOwnerTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasImageLoadQueueTest;

	FTestQueue Queue;
	Queue.SetMaxConcurrentForTest(1);

	const TSharedRef<SWidget> Survivor = MakeOwner();
	TSharedPtr<SWidget> Doomed = MakeOwner();

	int32 Completions = 0;
	const uint64 Blocker = Submit(Queue, Survivor, MakePriority(0), &Completions);
	Submit(Queue, Doomed.ToSharedRef(), MakePriority(50), &Completions);
	const uint64 Last = Submit(Queue, Survivor, MakePriority(0), &Completions);

	// The canvas closes while its tiles are still queued. This is the common case, not an edge one: a
	// user who opens a canvas and immediately steps into a subgraph leaves a queue full of requests
	// whose widgets are gone, and decoding them would be work spent on nothing.
	Doomed.Reset();

	Queue.Complete(Blocker);

	TestEqual(TEXT("the dead owner's request never ran"), Queue.Dispatched.Num(), 2);
	TestEqual(TEXT("the surviving one did"), Queue.Dispatched[1], Last);

	const FUnrealCanvasImageLoadStatus Status = Queue.GetStatus();
	TestEqual(TEXT("the dropped request still counts as done"), Status.Done, 2);
	TestEqual(TEXT("the total is untouched"), Status.Total, 3);
	TestEqual(TEXT("only the completed one was delivered"), Completions, 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
