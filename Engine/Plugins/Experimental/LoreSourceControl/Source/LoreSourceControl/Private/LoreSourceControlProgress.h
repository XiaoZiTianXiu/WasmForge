// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LoreSourceControlSchema.h"
#include "LoreSourceControlCommand.h"
#include "Misc/ScopedSlowTask.h"

class FScopedSourceControlProgress;

// Interface that can be implemented for clients that are interested in receiving progress information from the CLI.
class ILoreSourceControlProgressReceiver
{
public:
	virtual void ReceiveProgress(LoreSchema::FProgress Progress) = 0;

public:
	virtual ~ILoreSourceControlProgressReceiver() = default;
};

// Lore specific source control progress dialog, wrapping FScopedSourceControlProgress.
// For certain operations, this will display an actual progress dialog instead of the default FScopedSourceControlProgress dialog.
class FLoreScopedSourceControlProgress : public ILoreSourceControlProgressReceiver
{
public:
	FLoreScopedSourceControlProgress(const FLoreSourceControlCommand& InCommand);
	FLoreScopedSourceControlProgress(const FText& InMessage);
	virtual ~FLoreScopedSourceControlProgress();

	void Tick();

public:
	// From: ILoreSourceControlProgressReceiver
	virtual void ReceiveProgress(LoreSchema::FProgress Progress) override;

private:
	void Empty(TArray<TSharedPtr<FScopedSlowTask>>& InContainer);

private:
	/** The message to display */
	FText Message;

	/** The flattened ProgressInfo list received from the CLI */
	TArray<LoreSchema::FProgress> ReceivedProgressInfos;
	/** The accompanying FScopedSlowTasks to match the ProgressInfo list. */
	TArray<TSharedPtr<FScopedSlowTask>> Tasks;
	/** The optional root FScopedSlowTasks if there isn't one. */
	TSharedPtr<FScopedSlowTask> RootTask;

	/** Protects ReceivedProgressInfos */
	FCriticalSection ReceivedProgressInfosLock;

	/** Time (in seconds) this instance was created */
	double TimeCreated;

	/** Time threshold (in seconds) until a dialog should be shown */
	float TimeUntilDialogShown;

	/** What the current V2 Guid is */
	FString GuidV2;
};