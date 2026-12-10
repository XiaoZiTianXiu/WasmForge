// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileSystemToolsetAsync.h"

#include "Async/TaskGraphInterfaces.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Misc/ScopeLock.h"

DEFINE_LOG_CATEGORY_STATIC(LogFileSystemToolset, Log, All);

namespace UE::FileSystemToolset::Private
{
	constexpr double MaximumAsyncShutdownWaitSeconds = 30.0;

	struct FTrackedAsyncWorkState
	{
		FCriticalSection Lock;
		TArray<TWeakPtr<FTrackedAsyncWork, ESPMode::ThreadSafe>> ActiveWork;
		bool bAcceptingWork = false;
	};

	FTrackedAsyncWorkState& GetTrackedAsyncWorkState()
	{
		static FTrackedAsyncWorkState State;
		return State;
	}

	FTrackedAsyncWork::~FTrackedAsyncWork()
	{
		{
			FScopeLock Lock(&TickerLock);
			if (TickerHandle.IsValid())
			{
				FTSTicker::RemoveTicker(TickerHandle);
				TickerHandle.Reset();
			}
		}
		FTrackedAsyncWorkState& State = GetTrackedAsyncWorkState();
		FScopeLock Lock(&State.Lock);
		State.ActiveWork.RemoveAllSwap([](const TWeakPtr<FTrackedAsyncWork, ESPMode::ThreadSafe>& Work) { return !Work.IsValid(); }, EAllowShrinking::No);
	}

	void FTrackedAsyncWork::RequestCancellation()
	{
		bCancellationRequested.store(true);
		FScopeLock Lock(&TickerLock);
		if (TickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(TickerHandle);
			TickerHandle.Reset();
		}
	}

	void FTrackedAsyncWork::ClearTickerHandle()
	{
		FScopeLock Lock(&TickerLock);
		TickerHandle.Reset();
	}

	void FTrackedAsyncWork::SetTickerHandle(FTSTicker::FDelegateHandle InTickerHandle)
	{
		FScopeLock Lock(&TickerLock);
		if (TickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(TickerHandle);
		}
		TickerHandle = InTickerHandle;
	}

	TSharedPtr<FTrackedAsyncWork, ESPMode::ThreadSafe> BeginTrackedAsyncWork()
	{
		FTrackedAsyncWorkState& State = GetTrackedAsyncWorkState();
		FScopeLock Lock(&State.Lock);
		if (!State.bAcceptingWork)
		{
			return nullptr;
		}
		TSharedPtr<FTrackedAsyncWork, ESPMode::ThreadSafe> Work = MakeShared<FTrackedAsyncWork, ESPMode::ThreadSafe>();
		State.ActiveWork.Add(Work);
		return Work;
	}

	void InitializeTrackedAsyncWork()
	{
		FTrackedAsyncWorkState& State = GetTrackedAsyncWorkState();
		FScopeLock Lock(&State.Lock);
		check(State.ActiveWork.IsEmpty());
		State.bAcceptingWork = true;
	}

	void ShutdownTrackedAsyncWork()
	{
		FTrackedAsyncWorkState& State = GetTrackedAsyncWorkState();
		TArray<TSharedPtr<FTrackedAsyncWork, ESPMode::ThreadSafe>> ActiveWork;
		{
			FScopeLock Lock(&State.Lock);
			State.bAcceptingWork = false;
			for (const TWeakPtr<FTrackedAsyncWork, ESPMode::ThreadSafe>& WeakWork : State.ActiveWork)
			{
				if (const TSharedPtr<FTrackedAsyncWork, ESPMode::ThreadSafe> Work = WeakWork.Pin())
				{
					ActiveWork.Add(Work);
				}
			}
		}
		for (const TSharedPtr<FTrackedAsyncWork, ESPMode::ThreadSafe>& Work : ActiveWork)
		{
			Work->RequestCancellation();
		}
		ActiveWork.Reset();
		const double DeadlineSeconds = FPlatformTime::Seconds() + MaximumAsyncShutdownWaitSeconds;
		for (;;)
		{
			{
				FScopeLock Lock(&State.Lock);
				if (State.ActiveWork.IsEmpty())
				{
					return;
				}
			}
			if (IsInGameThread())
			{
				FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			}
			if (FPlatformTime::Seconds() >= DeadlineSeconds)
			{
				UE_LOGF(LogFileSystemToolset, Fatal, "File system work did not stop within %.1f seconds.", MaximumAsyncShutdownWaitSeconds);
			}
			FPlatformProcess::SleepNoStats(0.001f);
		}
	}
}
