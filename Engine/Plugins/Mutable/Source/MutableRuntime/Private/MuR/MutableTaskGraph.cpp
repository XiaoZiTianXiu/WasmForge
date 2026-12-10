// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/MutableTaskGraph.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "Misc/ScopeExit.h"
#include "Misc/Timeout.h"
#include "MuR/MutableRuntimeModule.h"
#include "MuR/MutableTrace.h"


constexpr LowLevelTasks::ETaskPriority TASKGRAPH_PRIORITY = LowLevelTasks::ETaskPriority::BackgroundHigh;

static TAutoConsoleVariable<float> CVarGameThreadTaskMaxTime(
	TEXT("mutable.GameThreadTaskMaxTime"),
	0.5f / 1000.0f, // 0.5ms
	TEXT("Max time Mutable can execute Game Thread Task each tick. A single task may take longer than the specified time."),
	ECVF_Scalability);


FMutableTaskGraph::~FMutableTaskGraph()
{
	// Pending tasks are not waited for here, the owner must let them finish first, ticking the task graph.
	ensureMsgf(GetRemainingWork() == 0, TEXT("Mutable task graph destroyed with pending tasks."));
}


UE::Tasks::FTask FMutableTaskGraph::AddGameThreadTask(const TCHAR* DebugName, TUniqueFunction<void()>&& TaskBody, const TArray<UE::Tasks::FTask>& Prerequisites)
{
	return GameThreadPipe.Launch(DebugName, MoveTemp(TaskBody), Prerequisites);
}


UE::Tasks::FTask FMutableTaskGraph::AddMutableThreadTask(const TCHAR* DebugName, TUniqueFunction<void()>&& TaskBody, const TArray<UE::Tasks::FTask>& InPrerequisites)
{
	FScopeLock Lock(&CriticalSectionLastGenerationTask);
	
	TArray<UE::Tasks::FTask, TInlineAllocator<1>> Prerequisites = LastGenerationTask.IsValid() 
		? TArray<UE::Tasks::FTask, TInlineAllocator<1>>{ LastGenerationTask } 
		: TArray<UE::Tasks::FTask, TInlineAllocator<1>>{};

	Prerequisites.Append(InPrerequisites);
	
	LastGenerationTask = UE::Tasks::Launch(DebugName, Forward<TUniqueFunction<void()>>(TaskBody), Prerequisites, TASKGRAPH_PRIORITY);
	return LastGenerationTask;
}


UE::Tasks::FTask FMutableTaskGraph::AddImageStreamingTask(const TCHAR* DebugName, TUniqueFunction<void()>&& TaskBody, const TArray<UE::Tasks::FTask>& InPrerequisites)
{
	FScopeLock Lock(&CriticalSectionLastImageStreaming);
	
	TArray<UE::Tasks::FTask, TInlineAllocator<1>> Prerequisites = LastImageStreamingTask.IsValid() 
		? TArray<UE::Tasks::FTask, TInlineAllocator<1>>{ LastImageStreamingTask } 
		: TArray<UE::Tasks::FTask, TInlineAllocator<1>>{};

	Prerequisites.Append(InPrerequisites);
  
	LastImageStreamingTask = UE::Tasks::Launch(DebugName, Forward<TUniqueFunction<void()>>(TaskBody), Prerequisites, TASKGRAPH_PRIORITY);
	return LastImageStreamingTask;
}


UE::Tasks::FTask FMutableTaskGraph::AddMeshStreamingTask(const TCHAR* DebugName, TUniqueFunction<void()>&& TaskBody, const TArray<UE::Tasks::FTask>& InPrerequisites)
{
	FScopeLock Lock(&CriticalSectionLastMeshStreamingTask);
	
	TArray<UE::Tasks::FTask, TInlineAllocator<1>> Prerequisites = LastMeshStreamingTask.IsValid() 
		? TArray<UE::Tasks::FTask, TInlineAllocator<1>>{ LastMeshStreamingTask } 
		: TArray<UE::Tasks::FTask, TInlineAllocator<1>>{};

	Prerequisites.Append(InPrerequisites);
	
	LastMeshStreamingTask = UE::Tasks::Launch(DebugName, Forward<TUniqueFunction<void()>>(TaskBody), Prerequisites, TASKGRAPH_PRIORITY);
	return LastMeshStreamingTask;
}


bool FMutableTaskGraph::IsInsideGameThreadPipe() const
{
	return PumpingThreadId.load(std::memory_order_relaxed) == FPlatformTLS::GetCurrentThreadId();
}


void FMutableTaskGraph::Tick()
{
	MUTABLE_CPUPROFILER_SCOPE(FMutableTaskGraph::Tick);
	check(IsInGameThread());

	// FManualPipe is single consumer, a recursive pump would self-deadlock.
	UE_CLOGF(IsInsideGameThreadPipe(), LogMutableCore, Fatal, "The Mutable Game Thread pipe cannot be pumped from inside one of its tasks.");

	PumpingThreadId.store(FPlatformTLS::GetCurrentThreadId(), std::memory_order_relaxed);
	ON_SCOPE_EXIT { PumpingThreadId.store(0, std::memory_order_relaxed); };

	// The budget is only checked between tasks, so a task that runs longer than it overshoots it.
	GameThreadPipe.Pump(UE::FTimeout(CVarGameThreadTaskMaxTime.GetValueOnGameThread()));
}


void FMutableTaskGraph::DrainOnShutdown()
{
	MUTABLE_CPUPROFILER_SCOPE(FMutableTaskGraph::DrainOnShutdown);
	check(IsInGameThread());

	// Only the Game Thread tasks need this thread, the other tasks run in the workers.
	while (GetRemainingWork() > 0)
	{
		Tick();
		FPlatformProcess::YieldThread();
	}
}


int32 FMutableTaskGraph::GetRemainingWork() const
{
	// The last tasks are replaced from other threads, e.g. the mip updates add image streaming tasks from worker threads.
	int32 RemainingWork = 0;

	{
		FScopeLock Lock(&CriticalSectionLastGenerationTask);
		RemainingWork += !LastGenerationTask.IsCompleted();
	}

	{
		FScopeLock Lock(&CriticalSectionLastImageStreaming);
		RemainingWork += !LastImageStreamingTask.IsCompleted();
	}

	{
		FScopeLock Lock(&CriticalSectionLastMeshStreamingTask);
		RemainingWork += !LastMeshStreamingTask.IsCompleted();
	}

	// Read last: a task can add Game Thread tasks and then complete.
	RemainingWork += GameThreadPipe.HasWork();

	return RemainingWork;
}

