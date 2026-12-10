// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Mutex.h"
#include "Containers/MpscQueue.h"
#include "CoreTypes.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Timeout.h"
#include "Tasks/Task.h"
#include "Tasks/TaskPrivate.h"
#include "Templates/UnrealTemplate.h"

#include <atomic>

namespace UE::Tasks
{
	namespace Private
	{
		template<typename TaskBodyType>
		class TManualPipeExecutableTask;
	}

	/**
	 * A queue of tasks that accumulates ready-to-run work and runs nothing until the
	 * pipe owner explicitly calls PumpUntilIdle / Pump.
	 *
	 * Tasks routed via FManualPipe::Launch never go through the worker scheduler.
	 * When their prerequisites are satisfied, they are enqueued in the pipe; they
	 * execute only when Pump / PumpUntilIdle runs them on the calling thread.
	 *
	 * Use cases:
	 *   - A subsystem that wants its tasks to run at a specific point in its loop,
	 *     not whenever workers happen to pick them up.
	 *   - Pumping work that must run on a specific thread (whichever thread owns
	 *     the FManualPipe and calls Pump).
	 *   - Isolating work from the global scheduler so reentrant pumps elsewhere
	 *     can't accidentally execute it.
	 *
	 * Lifetime: an FManualPipe must outlive every task launched into it. Destroying a
	 * pipe with in-flight tasks (waiting on prereqs or already enqueued) is a checked
	 * runtime error.
	 *
	 * Threading: the producer side (Launch + worker prereq completion) is multi-thread.
	 * Pumping is single-consumer; concurrent or recursive Pump is a checked runtime
	 * error in non-shipping builds. In shipping the pumps are serialized via an
	 * internal mutex so a violation degrades to a blocking wait rather than a queue
	 * corruption.
	 *
	 * Hazards: do NOT call Task::Wait() on a pipe-routed task from a thread that does
	 * not pump this pipe. The wait will block waiting for the task, which can only run
	 * when the pipe is pumped, deadlocking if the pumper is the same thread.
	 */
	class FManualPipe
	{
	public:
		UE_NONCOPYABLE(FManualPipe);

		explicit FManualPipe(const TCHAR* InDebugName)
			: DebugName(InDebugName)
		{
		}

		~FManualPipe()
		{
			checkf(!HasWork(), TEXT("FManualPipe '%s' destroyed with %llu in-flight task(s)"),
				DebugName, TaskCount.load(std::memory_order_relaxed));
		}

		/**
		 * Launch a task into this pipe. The task does not execute until (a) its
		 * prerequisites are satisfied, AND (b) some thread calls Pump or PumpUntilIdle.
		 */
		template<typename TaskBodyType>
		TTask<TInvokeResult_T<TaskBodyType>> Launch
		(
			const TCHAR* InDebugName,
			TaskBodyType&& TaskBody,
			ETaskPriority Priority = ETaskPriority::Default,
			EExtendedTaskPriority ExtendedPriority = EExtendedTaskPriority::None,
			ETaskFlags Flags = ETaskFlags::None
		)
		{
			using FResult = TInvokeResult_T<TaskBodyType>;
			using FManualTask = Private::TManualPipeExecutableTask<std::decay_t<TaskBodyType>>;

			FManualTask* Task = FManualTask::Create(*this, InDebugName, Forward<TaskBodyType>(TaskBody),
				Priority, ExtendedPriority, Flags);
			TaskCount.fetch_add(1, std::memory_order_acq_rel);
			Task->TryLaunch(sizeof(*Task));
			return TTask<FResult>{ Task };
		}

		template<typename TaskBodyType, typename PrerequisitesCollectionType>
		TTask<TInvokeResult_T<TaskBodyType>> Launch
		(
			const TCHAR* InDebugName,
			TaskBodyType&& TaskBody,
			PrerequisitesCollectionType&& Prerequisites,
			ETaskPriority Priority = ETaskPriority::Default,
			EExtendedTaskPriority ExtendedPriority = EExtendedTaskPriority::None,
			ETaskFlags Flags = ETaskFlags::None
		)
		{
			using FResult = TInvokeResult_T<TaskBodyType>;
			using FManualTask = Private::TManualPipeExecutableTask<std::decay_t<TaskBodyType>>;

			FManualTask* Task = FManualTask::Create(*this, InDebugName, Forward<TaskBodyType>(TaskBody),
				Priority, ExtendedPriority, Flags);
			TaskCount.fetch_add(1, std::memory_order_acq_rel);
			Task->AddPrerequisites(Forward<PrerequisitesCollectionType>(Prerequisites));
			Task->TryLaunch(sizeof(*Task));
			return TTask<FResult>{ Task };
		}

		/** Drain all currently-enqueued tasks. Returns the count executed. */
		CORE_API uint64 PumpUntilIdle();

		/** Drain at most MaxTasks. Pass a negative value for "unlimited". Returns the count executed. */
		CORE_API uint64 Pump(int32 MaxTasks);

		/**
		 * Drain tasks until the given timeout expires. The check happens between tasks —
		 * a task that is already running is not interrupted, so an individual task body
		 * that runs longer than the timeout will overshoot it. Returns the count executed.
		 */
		CORE_API uint64 Pump(UE::FTimeout Timeout);

		/** True when the pipe's ready queue is empty. Note: tasks may still be in
		 *  flight on their prerequisites; only when they reach "ready" do they appear
		 *  here.
		 */
		bool IsIdle() const
		{
			return ReadyQueue.IsEmpty();
		}

		/** True when there are tasks in flight: still waiting on prereqs, sitting in
		 *  the ready queue, or being closed (between execution and final destruction).
		 */
		bool HasWork() const
		{
			return TaskCount.load(std::memory_order_relaxed) != 0;
		}

		const TCHAR* GetDebugName() const
		{
			return DebugName;
		}

	private:
		template<typename TaskBodyType> friend class Private::TManualPipeExecutableTask;

		// Called by a TManualPipeExecutableTask's Schedule override when its prerequisites
		// are satisfied. Single-shot per task.
		void Enqueue(Private::FTaskBase* Task)
		{
			ReadyQueue.Enqueue(Task);
		}

		// Shared body for the three public Pump overloads. Acquires the single-consumer
		// PumpLock, drains tasks while both budgets are unspent, releases the lock on exit.
		CORE_API uint64 PumpImpl(uint64 MaxTasks, UE::FTimeout Timeout);

		TMpscQueue<Private::FTaskBase*> ReadyQueue;
		// In-flight task count.
		std::atomic<uint64> TaskCount{ 0 };
		// Enforces the single-consumer pump contract.
		UE::FMutex PumpLock;
		const TCHAR* const DebugName;
	};

	namespace Private
	{
		// Manual-pipe-routed concrete task. Mirrors TExecutableTask's allocation behavior.
		// Overrides Schedule to enqueue into the pipe instead of scheduling on workers.
		// In-flight accounting (FManualPipe::TaskCount) is decremented pump-side, not by
		// this class, because TManualPipeExecutableTask doesn't touch the pipe again after
		// OnReady fires.
		template<typename TaskBodyType>
		class alignas(PLATFORM_CACHE_LINE_SIZE) TManualPipeExecutableTask final : public TExecutableTaskBase<TaskBodyType>
		{
		public:
			TManualPipeExecutableTask(FManualPipe& InPipe, const TCHAR* InDebugName, TaskBodyType&& TaskBody, ETaskPriority InPriority, EExtendedTaskPriority InExtendedPriority, ETaskFlags Flags)
				: TExecutableTaskBase<TaskBodyType>(InDebugName, MoveTemp(TaskBody), InPriority, InExtendedPriority, Flags)
				, Pipe(&InPipe)
			{
			}

			static TManualPipeExecutableTask* Create(FManualPipe& InPipe, const TCHAR* InDebugName, TaskBodyType&& TaskBody, ETaskPriority InPriority, EExtendedTaskPriority InExtendedPriority, ETaskFlags Flags)
			{
				return new TManualPipeExecutableTask(InPipe, InDebugName, MoveTemp(TaskBody), InPriority, InExtendedPriority, Flags);
			}

			static void* operator new(size_t Size)
			{
				if (Size <= SmallTaskSize)
				{
					return SmallTaskAllocator.Allocate();
				}
				else
				{
					TASKGRAPH_VERBOSE_EVENT_SCOPE(TManualPipeExecutableTask::LargeAlloc);
					return FMemory::Malloc(sizeof(TManualPipeExecutableTask), alignof(TManualPipeExecutableTask));
				}
			}

			static void operator delete(void* Ptr, size_t Size)
			{
				if (Size <= SmallTaskSize)
				{
					SmallTaskAllocator.Free(Ptr);
				}
				else
				{
					FMemory::Free(Ptr);
				}
			}

		private:
			virtual void Schedule(bool& /*bWakeUpWorker*/) override
			{
				// Route to the manual pipe instead of scheduling on workers. The pump
				// owner will execute this task when it next calls Pump / PumpUntilIdle.
				Pipe->Enqueue(this);
			}

			FManualPipe* Pipe;
		};
	}
}
