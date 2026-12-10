// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Where a canvas document's bytes live.
 *
 * Today a canvas is a JSON file under {storageRoot}/canvases, shared byte-for-byte with the
 * web UI -- that shared file is what makes round-trip coexistence possible. Canvases are expected to
 * become .uasset-backed later. Everything above this interface (the document model, the graph
 * editor, the run coordinator) deals in documents and never in file paths, so that change lands as
 * a second implementation of this interface instead of a refactor.
 *
 * Implementations must make WriteDocument atomic. A torn write loses the user's whole canvas; a power cut
 * once zeroed every open canvas JSON.
 */
class IUnrealCanvasBoardContainer
{
public:
	/** Reports a write's outcome. Fires exactly once, on the game thread. */
	using FOnWriteComplete = TFunction<void(bool bSuccess, const FText& Error)>;

	virtual ~IUnrealCanvasBoardContainer() = default;

	/** Stable identity of this canvas as the server knows it; also the {canvas} key in the result index. */
	virtual FString GetCanvasId() const = 0;

	/** Human-readable name, for tab titles and pickers. */
	virtual FString GetDisplayName() const = 0;

	/** True when the backing store currently holds a document. */
	virtual bool Exists() const = 0;

	/** Reads the whole document. Returns false and fills OutError on failure. */
	virtual bool ReadDocument(FString& OutJson, FText& OutError) const = 0;

	/**
	 * Replaces the whole document atomically, reporting the outcome through OnDone.
	 *
	 * Asynchronous because one implementation cannot be anything else: the server container PUTs the
	 * document to the server, and a canvas runs to megabytes, so a blocking write would freeze the
	 * editor for the length of an HTTP round trip on every save. A backend that finishes immediately
	 * (the file container, test doubles) invokes OnDone inline before returning -- so a caller that
	 * only ever sees local files still behaves synchronously, and one that does not is already
	 * written to cope.
	 *
	 * What this shape rules out is the tempting alternative: returning success at dispatch and
	 * discovering the failure later. FUnrealCanvasRunCoordinator acks a generation only once the document
	 * records it, because an unacked execution is one a retry can still claim -- optimistic success
	 * would ack a run whose write-back then failed, and that result is gone for good.
	 */
	virtual void WriteDocument(const FString& InJson, FOnWriteComplete OnDone) = 0;
};
