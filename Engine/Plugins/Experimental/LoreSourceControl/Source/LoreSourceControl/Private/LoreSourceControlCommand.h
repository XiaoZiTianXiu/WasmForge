// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISourceControlProvider.h"
#include "Misc/IQueuedWork.h"

class ILoreSourceControlProgressReceiver;

/**
 * Used to execute Lore commands multi-threaded.
 */
class FLoreSourceControlCommand : public IQueuedWork
{
public:

	FLoreSourceControlCommand(const TSharedRef<class ISourceControlOperation, ESPMode::ThreadSafe>& InOperation, const TSharedRef<class ILoreSourceControlWorker, ESPMode::ThreadSafe>& InWorker, const TArray<FString>& InFiles);

	/**
	 * This is where the real thread work is done. All work that is done for
	 * this queued object should be done from within the call to this function.
	 */
	void DoWork();

	/**
	 * Tells the queued work that it is being abandoned so that it can do
	 * per object clean up as needed. This will only be called if it is being
	 * abandoned before completion. NOTE: This requires the object to delete
	 * itself using whatever heap it was allocated in.
	 */
	virtual void Abandon() override;

	/**
	 * This method is also used to tell the object to cleanup but not before
	 * the object has finished it's work.
	 */
	virtual void DoThreadedWork() override;

	/** Save any results and call any registered callbacks. */
	ECommandResult::Type ReturnResults();

public:
	/** Operation we want to perform - contains outward-facing parameters & results */
	TSharedRef<class ISourceControlOperation, ESPMode::ThreadSafe> Operation;

	/** The object that will actually do the work */
	TSharedRef<class ILoreSourceControlWorker, ESPMode::ThreadSafe> Worker;

	/** Delegate to notify when this operation completes */
	FSourceControlOperationComplete OperationCompleteDelegate;

	/** ProgressDialog to pipe progress information to */
	TSharedPtr<ILoreSourceControlProgressReceiver> ProgressReceiver;

	/** If true, this command has been processed by the source control thread */
	volatile int32 bExecuteProcessed;

	/** If true, the source control command was cancelled */
	bool bCommandCancelled;

	/** If true, the source control command succeeded */
	bool bCommandSuccessful;

	/** If true, the source control command encountered conflicts that need to be resolved using the conflict dialog */
	bool bConflictResolution;

	/** If true, this command will automatically return its results in Tick() */
	bool bAutoReturnResults;

	/** If true, this command will be automatically cleaned up in Tick() */
	bool bAutoDelete;

	/** If true, the remote is not available */
	bool bRemoteNotAvailable;

	/** If true, the remote is not authorized */
	bool bRemoteNotAuthorized;

	/** Whether we are running multi-treaded or not */
	EConcurrency::Type Concurrency;

	/** Files to perform this operation on */
	TArray<FString> Files;

	/** Info message storage */
	TArray<FString> InfoMessages;

	/** Warning message storage */
	TArray<FString> WarningMessages;

	/** Potential error message storage */
	TArray<FString> ErrorMessages;

	/** Additional arbitrary information attached to the command */
	TArray<FString> Tags;

	/** Time this command was created */
	FDateTime UtcTimeCreated;
};
