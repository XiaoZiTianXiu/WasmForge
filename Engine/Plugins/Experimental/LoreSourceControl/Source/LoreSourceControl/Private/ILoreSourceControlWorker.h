// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class ILoreSourceControlWorker
{
public:
	/**
	 * Name describing the work that this worker does. Used for factory method hookup.
	 */
	virtual FName GetName() const = 0;

	/**
	 * Function that is called before Execute().
	 * This is always executed on the main thread.
	 */
	virtual void PreExecute(class FLoreSourceControlCommand& InCommand) = 0;

	/**
	 * Function that actually does the work. Can be executed on another thread.
	 */
	virtual bool Execute(class FLoreSourceControlCommand& InCommand) = 0;

	/**
	 * Function that is called after Execute().
	 * This is always executed on the main thread.
	 * Can be used to updates the state of any items after completion (if necessary).
	 * 
	 * @returns true if states were updated
	 */
	virtual bool PostExecute(class FLoreSourceControlCommand& InCommand) = 0;

	/**
	 * Whether the operation can be performed in parallel.
	 */
	virtual bool CanExecuteInParallel() const { return bCanExecuteInParallel; }

	/**
	 * Whether the operation can be performed on multiple repositories simultaneously.
	 */
	virtual bool CanAutoMultiplexAll() const { return bCanAutoMultiplexAll; }

	/**
	 * Whether the operation can partially succeed.
	 */
	virtual bool CanPartiallySucceed() const { return bCanPartiallySucceed; }

public:
	virtual ~ILoreSourceControlWorker() = default;

protected:
	bool bCanExecuteInParallel = false;
	bool bCanAutoMultiplexAll = false;
	bool bCanPartiallySucceed = false;
};

typedef TSharedRef<ILoreSourceControlWorker, ESPMode::ThreadSafe> FLoreSourceControlWorkerRef;
