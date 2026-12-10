// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tasks/Task.h"
#include "Tasks/ManualPipe.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/CriticalSection.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"

#include <atomic>

#define UE_API MUTABLERUNTIME_API


/**
 * Schedules the Mutable work of the Customizable Object System.
 *
 * Nothing may block waiting for its tasks, on any thread: Game Thread tasks only run when Tick pumps them, so a blocked
 * Game Thread would never complete work that depends on them. Consumers continue in tasks that have the work as a
 * prerequisite, or poll it from a tick. The owner must keep calling Tick while GetRemainingWork is not zero, and call
 * DrainOnShutdown before destroying it.
 */
class FMutableTaskGraph
{
public:
	UE_API ~FMutableTaskGraph();

	UE_API UE::Tasks::FTask AddGameThreadTask(const TCHAR* DebugName, TUniqueFunction<void()>&& TaskBody, const TArray<UE::Tasks::FTask>& Prerequisites = {});

	UE_API UE::Tasks::FTask AddMutableThreadTask(const TCHAR* DebugName, TUniqueFunction<void()>&& TaskBody, const TArray<UE::Tasks::FTask>& Prerequisites = {});
	
	UE_API UE::Tasks::FTask AddImageStreamingTask(const TCHAR* DebugName, TUniqueFunction<void()>&& TaskBody, const TArray<UE::Tasks::FTask>& Prerequisites = {});

	UE_API UE::Tasks::FTask AddMeshStreamingTask(const TCHAR* DebugName, TUniqueFunction<void()>&& TaskBody, const TArray<UE::Tasks::FTask>& Prerequisites = {});
	
	/** Returns true if the calling thread is executing a task of the Game Thread pipe. */
	UE_API bool IsInsideGameThreadPipe() const;

	UE_API void Tick();
	
	/** Returns the number of remaining tasks. */
	UE_API int32 GetRemainingWork() const;

	/**
	 * Runs the Game Thread tasks until no work is left. For the owner's shutdown only: Game Thread only, and nothing may add
	 * tasks anymore. Anything else the tasks wait on must complete without engine ticks, e.g. pending loads.
	 */
	UE_API void DrainOnShutdown();

	/** Launch a task in the Game Thread pipe. It only runs when Tick pumps it, so nothing may wait on it. */
	template<typename TaskBodyType, typename PrerequisitesCollectionType>
	UE_REWRITE UE::Tasks::FTask GameThreadLaunch(
			const TCHAR* DebugName,
			TaskBodyType&& Body,
			PrerequisitesCollectionType&& Prerequisites,
			UE::Tasks::ETaskPriority Priority = UE::Tasks::ETaskPriority::Default,
			UE::Tasks::EExtendedTaskPriority ExtendedPriority = UE::Tasks::EExtendedTaskPriority::None,
			UE::Tasks::ETaskFlags Flags = UE::Tasks::ETaskFlags::None
	)
	{
		return GameThreadPipe.Launch(DebugName, Forward<TaskBodyType>(Body), Forward<PrerequisitesCollectionType>(Prerequisites), Priority, ExtendedPriority, Flags);
	}


	template<typename TaskBodyType>
	UE_REWRITE UE::Tasks::FTask GameThreadLaunch(
			const TCHAR* DebugName,
			TaskBodyType&& Body,
			UE::Tasks::ETaskPriority Priority = UE::Tasks::ETaskPriority::Default,
			UE::Tasks::EExtendedTaskPriority ExtendedPriority = UE::Tasks::EExtendedTaskPriority::None,
			UE::Tasks::ETaskFlags Flags = UE::Tasks::ETaskFlags::None
	)
	{
		return GameThreadPipe.Launch(DebugName, Forward<TaskBodyType>(Body), Priority, ExtendedPriority, Flags);
	}

private:
	/** Game Thread tasks that need to be executed. Pumped from Tick, never picked up by the scheduler workers. */
	UE::Tasks::FManualPipe GameThreadPipe { TEXT("MutableGameThreadTasks") };

	/** Id of the thread pumping GameThreadPipe in Tick, 0 if none. */
	std::atomic<uint32> PumpingThreadId { 0 };

	mutable FCriticalSection CriticalSectionLastGenerationTask;
	mutable FCriticalSection CriticalSectionLastImageStreaming;
	mutable FCriticalSection CriticalSectionLastMeshStreamingTask;

	UE::Tasks::FTask LastGenerationTask;
	UE::Tasks::FTask LastImageStreamingTask;
	UE::Tasks::FTask LastMeshStreamingTask;
};

#undef UE_API

