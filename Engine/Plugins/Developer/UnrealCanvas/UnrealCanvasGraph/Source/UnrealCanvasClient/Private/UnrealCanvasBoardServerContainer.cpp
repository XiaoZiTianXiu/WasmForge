// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardServerContainer.h"

#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasServerClient.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasBoardServerContainer"

FUnrealCanvasBoardServerContainer::FUnrealCanvasBoardServerContainer(FString InCanvasId, FString InDisplayName)
	: CanvasId(MoveTemp(InCanvasId))
	, DisplayName(MoveTemp(InDisplayName))
{
	if (DisplayName.IsEmpty())
	{
		DisplayName = CanvasId;
	}
}

void FUnrealCanvasBoardServerContainer::FetchAsync(
	const TSharedRef<FUnrealCanvasBoardServerContainer>& Container,
	TFunction<void(bool, const FText&)> OnDone)
{
	FUnrealCanvasServerClient::Get().FetchCanvasDocument(Container->CanvasId,
		[Container, OnDone = MoveTemp(OnDone)](bool bSuccess, const FString& Json, const FText& Error)
		{
			if (!bSuccess)
			{
				OnDone(false, Error);
				return;
			}

			Container->CachedJson = Json;
			Container->bFetched = true;

			UE_LOGF(LogUnrealCanvasClient, Verbose, "[UnrealCanvasClient] Fetched canvas '%ls' (%d bytes).",
				*Container->CanvasId, Json.Len());

			OnDone(true, FText::GetEmpty());
		});
}

bool FUnrealCanvasBoardServerContainer::ReadDocument(FString& OutJson, FText& OutError) const
{
	if (!bFetched)
	{
		// A programming error, not a server or user problem: something called Load before the fetch
		// landed. Saying so beats handing back an empty string that parses as a corrupt canvas.
		OutError = FText::Format(
			LOCTEXT("NotFetched", "Canvas '{0}' has not been fetched yet."),
			FText::FromString(CanvasId));
		return false;
	}

	OutJson = CachedJson;
	return true;
}

void FUnrealCanvasBoardServerContainer::WriteDocument(const FString& InJson, FOnWriteComplete OnDone)
{
	// Weak, not shared: a save that outlives the tab that started it should still land on the server
	// -- the bytes are already in the request -- but it must not resurrect a container nobody is
	// looking at just to update a cache no one will read.
	TWeakPtr<FUnrealCanvasBoardServerContainer> WeakSelf = AsShared();

	FUnrealCanvasServerClient::Get().PutJson(
		FString::Printf(TEXT("/api/canvas/%s"), *CanvasId),
		InJson,
		FOnUnrealCanvasResponse::CreateLambda(
			// Written holds a second copy of the document for the length of the round trip, which is
			// worth it: without it ReadDocument keeps answering with the pre-save bytes, and the next
			// thing to reload this container would quietly undo the save it just made. The response
			// body is a receipt (`{ok, bytes, created}`), not the document, so it cannot serve here --
			// and the route writes what it received verbatim, so these bytes ARE what is on disk.
			[WeakSelf, OnDone = MoveTemp(OnDone), Written = InJson](const FUnrealCanvasResponse& Response) mutable
			{
				if (!Response.bSuccess)
				{
					OnDone(false, Response.ErrorText);
					return;
				}

				if (const TSharedPtr<FUnrealCanvasBoardServerContainer> Self = WeakSelf.Pin())
				{
					UE_LOGF(LogUnrealCanvasClient, Verbose, "[UnrealCanvasClient] Saved canvas '%ls' (%d chars) to the server.",
						*Self->CanvasId, Written.Len());

					Self->CachedJson = MoveTemp(Written);
					Self->bFetched = true;
				}

				OnDone(true, FText::GetEmpty());
			}));
}

#undef LOCTEXT_NAMESPACE
