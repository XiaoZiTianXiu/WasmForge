// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardDocCache.h"

#include "HAL/IConsoleManager.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardServerContainer.h"
#include "UnrealCanvasClientModule.h"

FUnrealCanvasBoardDocCache& FUnrealCanvasBoardDocCache::Get()
{
	static FUnrealCanvasBoardDocCache Instance;
	return Instance;
}

/**
 * Drop every cached child document, so the next tile or container run re-fetches.
 *
 * The cache is deliberately keep-for-the-session (see the header), which is right for a UI and wrong
 * for anything that changes a canvas from outside this editor -- a fixture written to disk, the web UI
 * editing the same project, a subgraph swapped under a container. Those documents are then stale for
 * the rest of the session with no gesture that reloads them, because `Refresh` in the browser re-reads
 * the canvas LIST and nothing else.
 *
 * It exists for the live gates first: a gate that rewrites its child fixture and then reads last run's
 * cached copy passes while testing nothing, which is the failure mode these gates are written to avoid.
 * It is equally the honest answer for a user whose web UI just changed a subgraph, so it is a plain
 * console command rather than anything test-only.
 */
static FAutoConsoleCommand GUnrealCanvasForgetCanvasesCommand(
	TEXT("UnrealCanvas.Canvas.Forget"),
	TEXT("Drop cached child canvas documents so they are re-fetched from the server on next use."),
	FConsoleCommandDelegate::CreateLambda([]
	{
		FUnrealCanvasBoardDocCache::Get().Clear();
		UE_LOGF(LogUnrealCanvasClient, Log, "Canvas document cache cleared");
	}));

TSharedPtr<FUnrealCanvasBoardDoc> FUnrealCanvasBoardDocCache::Find(const FString& CanvasId) const
{
	const TSharedPtr<FUnrealCanvasBoardDoc>* Found = Documents.Find(CanvasId);
	return Found ? *Found : nullptr;
}

void FUnrealCanvasBoardDocCache::Request(const FString& CanvasId, TFunction<void(TSharedPtr<FUnrealCanvasBoardDoc>)> OnReady)
{
	if (CanvasId.IsEmpty())
	{
		OnReady(nullptr);
		return;
	}

	if (const TSharedPtr<FUnrealCanvasBoardDoc>* Found = Documents.Find(CanvasId))
	{
		OnReady(*Found);
		return;
	}

	// Queue behind an in-flight fetch rather than starting a second one. A face with eight tiles
	// asks eight times for the same child canvas, in the same frame, before any of them lands.
	if (TArray<TFunction<void(TSharedPtr<FUnrealCanvasBoardDoc>)>>* Waiting = Pending.Find(CanvasId))
	{
		Waiting->Add(MoveTemp(OnReady));
		return;
	}
	Pending.Add(CanvasId).Add(MoveTemp(OnReady));

	const TSharedRef<FUnrealCanvasBoardServerContainer> Container =
		MakeShared<FUnrealCanvasBoardServerContainer>(CanvasId, FString());

	FUnrealCanvasBoardServerContainer::FetchAsync(Container,
		[this, CanvasId, Container](bool bSuccess, const FText& Error)
		{
			TSharedPtr<FUnrealCanvasBoardDoc> Doc;
			if (bSuccess)
			{
				Doc = MakeShared<FUnrealCanvasBoardDoc>(Container);
				FText LoadError;
				if (!Doc->Load(LoadError))
				{
					UE_LOGF(LogUnrealCanvasClient, Warning, "canvas %ls fetched but did not parse: %ls",
						*CanvasId, *LoadError.ToString());
					Doc.Reset();
				}
			}
			else
			{
				UE_LOGF(LogUnrealCanvasClient, Warning, "canvas %ls could not be fetched: %ls",
					*CanvasId, *Error.ToString());
			}

			// Cache only successes. A failure is usually the server not being up yet, and caching that
			// would make one bad moment permanent for the rest of the session.
			if (Doc.IsValid())
			{
				Documents.Add(CanvasId, Doc);
			}

			// Detached before firing: a callback may Request the same canvas again (a rebuild driven by
			// this very result), and it must see the cached document rather than join a queue that is
			// already being drained.
			TArray<TFunction<void(TSharedPtr<FUnrealCanvasBoardDoc>)>> Waiting;
			Pending.RemoveAndCopyValue(CanvasId, Waiting);
			for (const TFunction<void(TSharedPtr<FUnrealCanvasBoardDoc>)>& Callback : Waiting)
			{
				Callback(Doc);
			}
		});
}

void FUnrealCanvasBoardDocCache::Clear()
{
	Documents.Empty();
	// Pending is deliberately left alone: those fetches are still in flight and their callbacks will
	// fire regardless. Dropping the queue would strand every waiter without an answer.
}
