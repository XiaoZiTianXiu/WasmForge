// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AgentPluginToolsetAsync.h"

#include "AgentPluginToolsetLog.h"

#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "UObject/WeakObjectPtr.h"

namespace UE::AgentPluginToolset::Private
{
	constexpr double MaximumAsyncShutdownWaitSeconds = 5.0;
	constexpr float MaximumCapabilityDiscoverySeconds = 60.0f;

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
		if (TimeoutHandle.IsValid())
		{
			FTSTicker::RemoveTicker(TimeoutHandle);
		}
		FTrackedAsyncWorkState& State = GetTrackedAsyncWorkState();
		FScopeLock Lock(&State.Lock);
		State.ActiveWork.RemoveAllSwap([](const TWeakPtr<FTrackedAsyncWork, ESPMode::ThreadSafe>& Work) { return !Work.IsValid(); }, EAllowShrinking::No);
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

	void ScheduleCapabilityDiscoveryTimeout(const TSharedRef<FTrackedAsyncWork, ESPMode::ThreadSafe>& Work, UAsyncFunctionResult& Result)
	{
		Work->SetTimeoutHandle(FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakWork = Work.ToWeakPtr(), WeakResult = TWeakObjectPtr<UAsyncFunctionResult>(&Result)](float)
		{
			const TSharedPtr<FTrackedAsyncWork, ESPMode::ThreadSafe> PinnedWork = WeakWork.Pin();
			if (!PinnedWork.IsValid())
			{
				return false;
			}
			PinnedWork->RequestCancellation();
			if (UAsyncFunctionResult* PinnedResult = WeakResult.Get(); PinnedResult && !PinnedResult->bIsComplete)
			{
				PinnedResult->SetError(FString::Printf(TEXT("Capability discovery timed out after %.0f seconds."), MaximumCapabilityDiscoverySeconds));
			}
			return false;
		}), MaximumCapabilityDiscoverySeconds));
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
				UE_LOGF(LogAgentPluginToolset, Fatal, "Agent plugin discovery did not stop within %.1f seconds.", MaximumAsyncShutdownWaitSeconds);
			}
			FPlatformProcess::SleepNoStats(0.001f);
		}
	}
}
