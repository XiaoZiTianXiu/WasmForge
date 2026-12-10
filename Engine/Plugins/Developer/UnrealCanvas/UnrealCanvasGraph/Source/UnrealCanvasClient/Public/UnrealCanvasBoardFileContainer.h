// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasBoardContainer.h"

/**
 * The JSON-file backend: the canvas file the web UI reads and writes.
 *
 * Writes go to a sibling temp file and are then moved over the target, so an interrupted save leaves
 * the previous document intact rather than a truncated one.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasBoardFileContainer : public IUnrealCanvasBoardContainer
{
public:
	/** InCanvasId is the server-side canvas id; InAbsolutePath is the .json on disk. */
	FUnrealCanvasBoardFileContainer(FString InCanvasId, FString InAbsolutePath);

	//~ Begin IUnrealCanvasBoardContainer
	virtual FString GetCanvasId() const override { return CanvasId; }
	virtual FString GetDisplayName() const override;
	virtual bool Exists() const override;
	virtual bool ReadDocument(FString& OutJson, FText& OutError) const override;

	/** Completes inline: a temp-write plus a rename finishes before this returns. */
	virtual void WriteDocument(const FString& InJson, FOnWriteComplete OnDone) override;
	//~ End IUnrealCanvasBoardContainer

	const FString& GetAbsolutePath() const { return AbsolutePath; }

private:
	FString CanvasId;
	FString AbsolutePath;
};
