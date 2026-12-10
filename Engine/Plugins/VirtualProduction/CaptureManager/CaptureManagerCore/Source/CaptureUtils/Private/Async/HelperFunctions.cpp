// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/HelperFunctions.h"

#include "Async/Async.h"
#include "Async/Future.h"
#include "Async/TaskGraphInterfaces.h"
#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/Event.h"
#include "HAL/ThreadingBase.h"
#include "Misc/ScopeLock.h"
#include "Misc/Timespan.h"
#include "Templates/SharedPointer.h"

namespace UE::CaptureManager
{

void CallOnGameThread(TFunction<void()> InFunction)
{
	if (IsInGameThread())
	{
		InFunction();
		return;
	}

	TPromise<void> Promise;
	TFuture<void> Future = Promise.GetFuture();

	AsyncTask(ENamedThreads::GameThread, [&Promise, &InFunction]
		{
			InFunction();
			Promise.SetValue();
		});

	Future.Wait();
}

bool TryCallOnGameThread(TFunction<void()> InFunction, TFunction<bool()> InShouldGiveUp)
{
	if (IsInGameThread())
	{
		InFunction();
		return true;
	}

	// Shared with the game-thread task, which can outlive this call when it is given up on.
	struct FState
	{
		FCriticalSection Lock;
		bool bStarted = false;
		bool bGivenUp = false;
		FSharedEventRef Done;
		TFunction<void()> Function;
		TFunction<bool()> ShouldGiveUp;
	};

	TSharedRef<FState> State = MakeShared<FState>();
	State->Function = MoveTemp(InFunction);

	// IsEngineExitRequested() reads a plain bool, which the engine also polls from other threads.
	State->ShouldGiveUp = InShouldGiveUp ? MoveTemp(InShouldGiveUp) : TFunction<bool()>([]() { return IsEngineExitRequested(); });

	AsyncTask(ENamedThreads::GameThread, [State]()
		{
			{
				FScopeLock ScopeLock(&State->Lock);
				if (State->bGivenUp)
				{
					return;
				}

				// Checked here too: the waiting thread only checks between waits.
				if (State->ShouldGiveUp())
				{
					State->bGivenUp = true;
					State->Done->Trigger();
					return;
				}

				State->bStarted = true;
			}

			State->Function();
			State->Done->Trigger();
		});

	while (!State->Done->Wait(FTimespan::FromMilliseconds(50)))
	{
		// Under the lock, as on the game thread, so the two never call ShouldGiveUp at the same time.
		FScopeLock ScopeLock(&State->Lock);
		if (!State->bStarted && State->ShouldGiveUp())
		{
			State->bGivenUp = true;
			return false;
		}
	}

	FScopeLock ScopeLock(&State->Lock);
	return State->bStarted;
}

}