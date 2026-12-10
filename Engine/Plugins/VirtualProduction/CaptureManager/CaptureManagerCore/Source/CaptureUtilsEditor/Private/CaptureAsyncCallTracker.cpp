// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureAsyncCallTracker.h"

#include "HAL/PlatformProcess.h"
#include "Misc/DateTime.h"
#include "Misc/ScopeLock.h"

DEFINE_LOG_CATEGORY_STATIC(LogCaptureAsyncCalls, Log, All);

bool FCaptureAsyncCallTracker::Add(const void* InKey, FString InName, TFunction<void()> InCancel)
{
	FScopeLock ScopeLock(&Lock);
	if (bClosed)
	{
		return false;
	}

	Calls.Add(InKey, FCall{ MoveTemp(InName), MoveTemp(InCancel) });
	return true;
}

void FCaptureAsyncCallTracker::Remove(const void* InKey)
{
	FScopeLock ScopeLock(&Lock);
	Calls.Remove(InKey);
}

int32 FCaptureAsyncCallTracker::Num() const
{
	FScopeLock ScopeLock(&Lock);
	return Calls.Num();
}

bool FCaptureAsyncCallTracker::Contains(const void* InKey) const
{
	FScopeLock ScopeLock(&Lock);
	return Calls.Contains(InKey);
}

void FCaptureAsyncCallTracker::CancelAllAndWait(FTimespan InLogInterval)
{
	{
		FScopeLock ScopeLock(&Lock);
		bClosed = true;
	}

	FDateTime NextLog = FDateTime::UtcNow();
	while (true)
	{
		TArray<FString> Running;
		TArray<TFunction<void()>> Cancels;
		{
			FScopeLock ScopeLock(&Lock);
			for (const TPair<const void*, FCall>& Call : Calls)
			{
				Running.Add(Call.Value.Name);
				Cancels.Add(Call.Value.Cancel);
			}
		}

		if (Running.IsEmpty())
		{
			return;
		}

		// Outside the lock: a call may finish, and remove itself, while it is being canceled. Asked again on every
		// pass, as nothing ticks during the exit to retry a request that came before the call could act on it.
		for (const TFunction<void()>& Cancel : Cancels)
		{
			Cancel();
		}

		if (FDateTime::UtcNow() >= NextLog)
		{
			UE_LOGF(LogCaptureAsyncCalls, Display, "Waiting for %d canceled call(s) to stop: %ls", Running.Num(), *FString::Join(Running, TEXT(", ")));
			NextLog = FDateTime::UtcNow() + InLogInterval;
		}

		FPlatformProcess::Sleep(0.05f);
	}
}
