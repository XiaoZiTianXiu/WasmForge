// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "Misc/Timespan.h"
#include "Templates/Function.h"

/**
 * The asynchronous calls still running, so they can be canceled and waited for before the editor exits: the exit
 * destroys every UObject, including the ones a running worker still uses.
 */
class FCaptureAsyncCallTracker
{
public:
	/**
	 * Records a running call under InKey. InCancel must only ask the call to stop, and may be called more than once.
	 * Returns false, recording nothing, once CancelAllAndWait has begun. Any thread.
	 */
	bool Add(const void* InKey, FString InName, TFunction<void()> InCancel);

	/** Forgets the call recorded under InKey, if any. Any thread. */
	void Remove(const void* InKey);

	/** Number of calls recorded. Any thread. */
	int32 Num() const;

	/** Whether a call is recorded under InKey. Any thread. */
	bool Contains(const void* InKey) const;

	/**
	 * Refuses further calls, and cancels every recorded one, again on each poll, until each has been removed, logging
	 * the ones still running every InLogInterval. The calls must be removed without the calling thread: one removed
	 * by a continuation on the calling thread is waited for forever.
	 */
	void CancelAllAndWait(FTimespan InLogInterval = FTimespan::FromSeconds(5.0));

private:
	struct FCall
	{
		FString Name;
		TFunction<void()> Cancel;
	};

	mutable FCriticalSection Lock;
	TMap<const void*, FCall> Calls;
	bool bClosed = false;
};
