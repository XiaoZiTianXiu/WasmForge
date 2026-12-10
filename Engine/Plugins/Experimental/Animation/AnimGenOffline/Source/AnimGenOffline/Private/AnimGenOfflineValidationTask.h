// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Async.h"
#include "Async/Future.h"
#include "Containers/UnrealString.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

#include <atomic>

namespace UE::AnimGenOffline
{
	// Workers own their input snapshots and observe cancellation without retaining their UI owner.
	template<typename ResultType>
	class TAnimGenOfflineValidationTask
	{
	public:
		~TAnimGenOfflineValidationTask()
		{
			Cancel();
		}

		template<typename WorkType>
		void Start(WorkType&& Work, const TCHAR* DebugName = TEXT("AnimGenOffline_ValidationWorker"))
		{
			check(!Future.IsValid() || Future.IsReady());
			const TSharedRef<FState, ESPMode::ThreadSafe> TaskState = MakeShared<FState, ESPMode::ThreadSafe>();
			TaskState->Name = DebugName;
			State = TaskState;
			TRACE_BOOKMARK(TEXT("AnimGenOffline Validation queued Task=%p Name=%s"), &TaskState.Get(), *TaskState->Name);
			Future = Async(EAsyncExecution::ThreadPool, [TaskState, TaskWork = Forward<WorkType>(Work)]()
			{
				TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*TaskState->Name);
				TRACE_BOOKMARK(TEXT("AnimGenOffline Validation started Task=%p Name=%s"), &TaskState.Get(), *TaskState->Name);
				ResultType Result = TaskWork(TaskState->bCanceled);
				TRACE_BOOKMARK(TEXT("AnimGenOffline Validation returned Task=%p Name=%s Canceled=%d"),
					&TaskState.Get(), *TaskState->Name, TaskState->bCanceled.load(std::memory_order_relaxed));
				TaskState->bComplete.store(true, std::memory_order_release);
				return Result;
			});
		}

		void Cancel()
		{
			if (State)
			{
				if (!State->bCanceled.load(std::memory_order_relaxed) && !State->bComplete.load(std::memory_order_acquire))
				{
					TRACE_BOOKMARK(TEXT("AnimGenOffline Validation cancel requested Task=%p Name=%s"), State.Get(), *State->Name);
				}
				State->bCanceled.store(true, std::memory_order_relaxed);
			}
		}

		bool IsValid() const
		{
			return Future.IsValid();
		}

		bool IsReady() const
		{
			return Future.IsReady();
		}

		bool IsComplete() const
		{
			return !State || State->bComplete.load(std::memory_order_acquire);
		}

		ResultType GetResult()
		{
			return Future.Get();
		}

	private:
		struct FState
		{
			FString Name;
			std::atomic<bool> bCanceled = false;
			std::atomic<bool> bComplete = false;
		};

		TSharedPtr<FState, ESPMode::ThreadSafe> State;
		TFuture<ResultType> Future;
	};
}
