// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasNodeKindManifest.h"

/**
 * The one node-kind manifest this process uses.
 *
 * Everything that draws, validates or creates an Unreal Canvas node needs the manifest -- the graph schema
 * for pin colours and wiring rules, the palette for categories, the browser for "can this editor
 * model that canvas?". Each of those fetching its own copy would mean N round trips, N versions of
 * the truth in flight at once, and no single place to invalidate when the server restarts with a
 * different build. So there is exactly one, and it is fetched at most once.
 *
 * Callers that arrive while a fetch is in flight queue behind it rather than starting a second one.
 * That matters more than it looks: panels are constructed on tab open, and a user who opens three
 * Unreal Canvas tabs in a second should not produce three requests racing to write the same object.
 *
 * Not thread-safe by design -- everything here runs on the game thread, and the HTTP completion
 * delegate does too.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasManifestCache
{
public:
	static FUnrealCanvasManifestCache& Get();

	/** True once a fetch has succeeded. A failed fetch leaves this false and the manifest empty. */
	bool IsLoaded() const { return bLoaded; }

	/**
	 * The manifest. Empty (and `IsValid()` false) until a fetch succeeds, which is why callers that
	 * report on kinds must check IsLoaded() first: "0 unknown kinds" against an empty manifest is a
	 * lie, not an answer.
	 */
	const FUnrealCanvasNodeKindManifest& GetManifest() const { return Manifest; }

	/**
	 * Fetch the manifest if it is not already here, then run OnDone.
	 *
	 * OnDone runs immediately and synchronously when the manifest is already loaded. Callers must be
	 * safe against that -- in particular, do not assume a widget's Construct has finished.
	 */
	void EnsureLoaded(TFunction<void(bool bSuccess, const FText& Error)> OnDone);

	/** Drop the manifest so the next EnsureLoaded refetches. For "I pointed the editor at a different
	 *  server" and for tests; a live server does not change its manifest under us. */
	void Invalidate();

private:
	FUnrealCanvasNodeKindManifest Manifest;
	bool bLoaded = false;
	bool bFetchInFlight = false;

	/** Callers that arrived mid-fetch. Drained once, in arrival order, when the fetch settles. */
	TArray<TFunction<void(bool, const FText&)>> Waiters;

	/** Bumped by Invalidate(). A response from an older generation is answering a question about a
	 *  server we are no longer pointed at, so it is drained as a failure rather than installed. */
	uint32 Generation = 0;
};
