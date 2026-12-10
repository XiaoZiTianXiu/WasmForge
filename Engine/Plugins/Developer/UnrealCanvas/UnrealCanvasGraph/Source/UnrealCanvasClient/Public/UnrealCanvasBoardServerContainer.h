// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasBoardContainer.h"

/**
 * The server backend: a canvas fetched over HTTP rather than read off disk.
 *
 * This is the container the editor uses by default. The server owns the storage root and the
 * canvas index, so asking it for a document keeps this editor honest about who owns what -- and it
 * is the only backend that would still work if the server ever moved off this machine.
 *
 * Fetching is explicitly a separate, ASYNC step from IUnrealCanvasBoardContainer::ReadDocument. The
 * interface is synchronous because a file read is; an HTTP round trip is not, and blocking the game
 * thread on one would hitch the editor for as long as the server takes. So FetchAsync does the trip
 * and caches the body, and ReadDocument hands back what was cached. A container that was never
 * fetched fails loudly rather than silently returning an empty document.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasBoardServerContainer
	: public IUnrealCanvasBoardContainer
	, public TSharedFromThis<FUnrealCanvasBoardServerContainer>
{
public:
	FUnrealCanvasBoardServerContainer(FString InCanvasId, FString InDisplayName);

	/**
	 * GET /api/canvas/{id}, caching the body. OnDone fires on the game thread, exactly once.
	 *
	 * Takes a shared ref so the container cannot die while the request is in flight -- the tab that
	 * started the fetch may well be closed before it lands.
	 */
	static void FetchAsync(
		const TSharedRef<FUnrealCanvasBoardServerContainer>& Container,
		TFunction<void(bool bSuccess, const FText& Error)> OnDone);

	/** True once a fetch has succeeded and there are bytes to read. */
	bool IsFetched() const { return bFetched; }

	//~ Begin IUnrealCanvasBoardContainer
	virtual FString GetCanvasId() const override { return CanvasId; }
	virtual FString GetDisplayName() const override { return DisplayName; }
	virtual bool Exists() const override { return bFetched; }
	virtual bool ReadDocument(FString& OutJson, FText& OutError) const override;

	/**
	 * PUT /api/canvas/{id}. OnDone fires on the game thread, exactly once.
	 *
	 * The server does the atomic temp+rename, so the durability guarantee stays with the process that
	 * owns the storage root rather than being reimplemented on this side of the wire.
	 */
	virtual void WriteDocument(const FString& InJson, FOnWriteComplete OnDone) override;
	//~ End IUnrealCanvasBoardContainer

private:
	FString CanvasId;
	FString DisplayName;

	/** The document exactly as the server sent it. Never rebuilt from a parsed copy. */
	FString CachedJson;
	bool bFetched = false;
};
