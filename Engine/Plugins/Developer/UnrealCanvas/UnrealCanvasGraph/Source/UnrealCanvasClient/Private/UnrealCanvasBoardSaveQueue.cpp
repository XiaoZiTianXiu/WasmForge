// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardSaveQueue.h"

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasClientModule.h"

FUnrealCanvasBoardSaveQueue& FUnrealCanvasBoardSaveQueue::Get()
{
	static FUnrealCanvasBoardSaveQueue Instance;
	return Instance;
}

/** The zero point for `canvas.writes` on the debug channel -- see ResetWriteCounts in the header. */
static FAutoConsoleCommand GUnrealCanvasResetWriteCountsCommand(
	TEXT("UnrealCanvas.Canvas.ResetWriteCount"),
	TEXT("Forget how many times each canvas has been written this session (diagnostic counter only)."),
	FConsoleCommandDelegate::CreateLambda([]
	{
		FUnrealCanvasBoardSaveQueue::Get().ResetWriteCounts();
		UE_LOGF(LogUnrealCanvasClient, Log, "Canvas write counts reset");
	}));

FUnrealCanvasBoardSaveQueue::~FUnrealCanvasBoardSaveQueue()
{
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	}
}

void FUnrealCanvasBoardSaveQueue::Schedule(const TSharedRef<FUnrealCanvasBoardDoc>& Doc)
{
	const FString CanvasId = Doc->GetContainer().GetCanvasId();
	if (CanvasId.IsEmpty())
	{
		return;
	}

	FEntry& Entry = Pending.FindOrAdd(CanvasId);
	Entry.Doc = Doc;
	Entry.DueAtSeconds = FPlatformTime::Seconds() + DebounceSeconds;
	if (Entry.bInFlight)
	{
		Entry.bDirtyAgain = true;
	}

	EnsureTicking();
}

void FUnrealCanvasBoardSaveQueue::FlushPending()
{
	TArray<FString> Due;
	Due.Reserve(Pending.Num());
	for (const TPair<FString, FEntry>& Pair : Pending)
	{
		if (!Pair.Value.bInFlight)
		{
			Due.Add(Pair.Key);
		}
	}
	for (const FString& CanvasId : Due)
	{
		Dispatch(CanvasId);
	}
}

void FUnrealCanvasBoardSaveQueue::EnsureTicking()
{
	if (TickHandle.IsValid())
	{
		return;
	}

	// Registered only while there is something to do and removed the moment there isn't, so an idle
	// editor pays nothing for a queue nobody is using.
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FUnrealCanvasBoardSaveQueue::Tick),
		/*InDelay*/ 0.1f);
}

bool FUnrealCanvasBoardSaveQueue::Tick(float /*DeltaSeconds*/)
{
	const double Now = FPlatformTime::Seconds();

	TArray<FString> Due;
	for (const TPair<FString, FEntry>& Pair : Pending)
	{
		if (!Pair.Value.bInFlight && Pair.Value.DueAtSeconds <= Now)
		{
			Due.Add(Pair.Key);
		}
	}
	for (const FString& CanvasId : Due)
	{
		Dispatch(CanvasId);
	}

	if (Pending.Num() == 0)
	{
		TickHandle.Reset();
		return false;
	}
	return true;
}

void FUnrealCanvasBoardSaveQueue::Dispatch(const FString& CanvasId)
{
	FEntry* Entry = Pending.Find(CanvasId);
	if (!Entry || !Entry->Doc.IsValid())
	{
		Pending.Remove(CanvasId);
		return;
	}

	// The queue's own strong ref keeps this alive for the whole write; the completion re-finds the
	// entry by id rather than capturing it, because the map can rehash while the write is in flight.
	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Entry->Doc;
	Entry->bInFlight = true;
	Entry->bDirtyAgain = false;
	++Writes.FindOrAdd(CanvasId);

	Doc->Save([this, CanvasId](bool bSuccess, const FText& Error)
	{
		FEntry* Completed = Pending.Find(CanvasId);

		// Independent of the outcome, and that is not a retry: bDirtyAgain means edits arrived after
		// these bytes were serialised, so those edits have never been attempted at all. Dropping them
		// because an earlier write failed would lose work the user can see on screen. It terminates --
		// the second attempt clears the flag, so a failing server costs one extra write per edit, not a
		// loop.
		const bool bWriteAgain = Completed && Completed->bDirtyAgain;

		if (!bSuccess)
		{
			// Left dirty by FUnrealCanvasBoardDoc, so the next edit's save carries these changes too. Not
			// retrying on a timer is the deliberate half -- see the header.
			UE_LOGF(LogUnrealCanvasClient, Warning, "Canvas %ls failed to save: %ls", *CanvasId, *Error.ToString());
		}

		if (bWriteAgain)
		{
			Completed->bInFlight = false;
			Completed->DueAtSeconds = FPlatformTime::Seconds() + DebounceSeconds;
			EnsureTicking();
		}
		else
		{
			Pending.Remove(CanvasId);
		}

		WrittenEvent.Broadcast(CanvasId, bSuccess, Error);
	});
}
