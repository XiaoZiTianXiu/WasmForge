// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassProcessingQueue.h"
#include "Algo/Compare.h"
#include "Containers/BitArray.h"
#include "Containers/Queue.h"
#include "HAL/IConsoleManager.h"
#include "MassProcessingTypes.h"
#include "MassProcessor.h"
#include "MassTypeManager.h"
#include "MassCommandBuffer.h"
#include "MassExecutionContext.h"
#include "MassProcessingContext.h"
#include "Logging/MessageLog.h"
#include "MassArchetypeData.h"
#include "Misc/ScopeLock.h"
#include "MassEntityQuery.h"

#define LOCTEXT_NAMESPACE "MassProcessingQueue"

#define MASS_PROCESSING_QUEUE_LOGGING 0
#define REUSE_CHUNK_QUEUE_ENTRIES 1

namespace UE::Mass::Tweakables
{
	// Defined in MassProcessingQueueTypes.cpp; startup-only (ECVF_ReadOnly).
	extern bool bForceInlineProcessorExecution;

	// These change how the async runner treats main thread critical path processors
	bool bCriticalPathHighPriority = true;
	bool bCriticalPathMainThreadOnly = false;

	FAutoConsoleVariableRef ProcessingQueueCVars[] = {
		{TEXT("mass.ProcessingQueue.CriticalPathHighPriority"), bCriticalPathHighPriority,
			TEXT("When true, main-thread critical-path processors that run async are run at high priority.")},
		{TEXT("mass.ProcessingQueue.CriticalPathMainThreadOnly"), bCriticalPathMainThreadOnly,
			TEXT("When true, main-thread critical-path processors only run on the main thread even if they could run async. ")},
	};
}

#if MASS_CONCURRENCY_STATS
#include "ProfilingDebugging/CountersTrace.h"

static std::atomic<int32> GActiveMassProcessorCount{0};
static std::atomic<int32> GGlobalMassConcurrencyHWM{0};

TRACE_DECLARE_ATOMIC_INT_COUNTER(MassProcessing_ActiveProcessors,  TEXT("Mass Active Processors"));
TRACE_DECLARE_ATOMIC_INT_COUNTER(MassProcessing_ExecutionHWM,      TEXT("Mass Execution Concurrency HWM"));
TRACE_DECLARE_ATOMIC_INT_COUNTER(MassProcessing_GlobalHWM,         TEXT("Mass Global Concurrency HWM"));
#endif

namespace UE::Mass
{
	//----------------------------------------------------------------------//
	//  FProcessingQueueAsyncCleanup
	//----------------------------------------------------------------------//
	struct FProcessingQueueAsyncCleanup
	{
		FProcessingQueueAsyncCleanup(FMassExecutionContext&& InExecutionContext,
			FMassEntityManager& InEntityManager,
			TFunction<void()> InOnDoneNotification,
			TFunction<void()> InOnPreCommandFlushNotification)
			: ExecutionContext(MoveTemp(InExecutionContext))
			, OnDoneNotification(MoveTemp(InOnDoneNotification))
			, OnPreCommandFlushNotification(MoveTemp(InOnPreCommandFlushNotification))
			, ProcessingScope(InEntityManager.NewProcessingScope())
		{}

		FMassExecutionContext ExecutionContext;
		TFunction<void()> OnDoneNotification;
		TFunction<void()> OnPreCommandFlushNotification;
		FMassEntityManager::FScopedProcessing ProcessingScope;
	};

	//----------------------------------------------------------------------//
	//  FProcessingQueue
	//----------------------------------------------------------------------//
	void FProcessingQueue::AddProcessor(TNotNull<UMassProcessor*> InProcessor)
	{
		Processors.AppendProcessor(*InProcessor);
		bProcessorListDirty = true;
	}

	void FProcessingQueue::AddProcessors(FMassRuntimePipeline& InPipeline)
	{
		Processors.AppendProcessors(InPipeline.GetMutableProcessors());
		bProcessorListDirty = true;
	}

	void FProcessingQueue::AddProcessors(TConstArrayView<UMassProcessor*> InProcessors)
	{
		for (UMassProcessor* Proc : InProcessors)
		{
			Processors.AppendProcessor(*Proc);
		}
		bProcessorListDirty = true;
	}

	void FProcessingQueue::SetProcessors(TConstArrayView<UMassProcessor*> InProcessors)
	{
		if (!bProcessorListDirty && Algo::Compare(Processors.GetProcessorsView(), InProcessors))
		{
			return;
		}

		Processors.Reset();
		AddProcessors(InProcessors);
		InitQueue();
	}

	void FProcessingQueue::Execute(FProcessingContext&& ProcessingContext, TFunction<void()> OnDoneNotification, ENamedThreads::Type CurrentThread, TFunction<void()> OnPreCommandFlushNotification)
	{
		Execute_GetEventRef(MoveTemp(ProcessingContext), OnDoneNotification, CurrentThread, OnPreCommandFlushNotification, /*bBlockMainThread=*/true);
	}

	namespace Private
	{
		/**
		 * The event a run-to-completion execution returns: valid, so callers keep the "work requested" path, and already complete,
		 * so anything chained onto it resolves the moment the call returns. A no-op task dispatched to a worker would also be valid,
		 * but it completes only once a worker wakes and runs it - long enough for a same-frame waiter to observe an unresolved event.
		 */
		FGraphEventRef MakeCompletedEvent()
		{
			FGraphEventRef CompletedEvent = FGraphEvent::CreateGraphEvent();
			CompletedEvent->DispatchSubsequents();
			return CompletedEvent;
		}
	}

	FGraphEventRef FProcessingQueue::Execute_GetEventRef(FProcessingContext&& ProcessingContext, TFunction<void()> OnDoneNotification, ENamedThreads::Type CurrentThread
		, TFunction<void()> OnPreCommandFlushNotification, bool bBlockMainThread)
	{
		bMainThreadBlocking = bBlockMainThread;
		TRACE_CPUPROFILER_EVENT_SCOPE_STR("Mass FProcessingQueue::Execute");

		if (bProcessorListDirty)
		{
			InitQueue();
		}

		FMassExecutionContext ExecutionContext = MoveTemp(ProcessingContext).GetExecutionContext();
		FMassEntityManager& EntityManager = ExecutionContext.GetEntityManagerChecked();

		MainThreadProcessorCount = 0;
		MainThreadCriticalProcessorCount = 0;
		RemainingProcessorIndices.Reset();
		RemainingMainThreadProcessorIndices.Reset();
		RemainingMainThreadCriticalProcessorIndices.Reset();

		int32 QueueIndex = 0;

		for (FQueuedProcessor& QueuedProcessor : ProcessorQueue)
		{
			QueuedProcessor.PrepareForExecute();
#if MASS_DO_PARALLEL
			if (QueuedProcessor.bRequiresGameThread)
			{
				MainThreadProcessorCount++;
				RemainingMainThreadProcessorIndices.Add(QueueIndex++);
			}
			else if (QueuedProcessor.bIsMainThreadCritical)
			{
				MainThreadCriticalProcessorCount++;
				RemainingMainThreadCriticalProcessorIndices.Add(QueueIndex++);
			}
			else
			{
				RemainingProcessorIndices.Add(QueueIndex++);
			}
#else
			MainThreadProcessorCount++;
			RemainingMainThreadProcessorIndices.Add(QueueIndex++);
#endif
		}

		PendingMainThreadProcessorCount.store(MainThreadProcessorCount);
		PendingMainThreadCriticalProcessorCount.store(MainThreadCriticalProcessorCount);
		PendingProcessorCount.store(ProcessorQueue.Num());
		CompletedProcessorCount.store(0);
#if MASS_CONCURRENCY_STATS
		ActiveProcessorCount.store(0, std::memory_order_relaxed);
		ExecutionConcurrencyHWM.store(0, std::memory_order_relaxed);
#endif

#if MASS_DO_PARALLEL
		if (bMainThreadBlocking)
		{
			{
				FMassEntityManager::FScopedProcessing ProcessingScope = EntityManager.NewProcessingScope();

				UE::Tasks::FTask QueueRunner = UE::Tasks::Launch(TEXT("MassProcessingQueue Runner Task"),
					[this, &ExecutionContext]()
					{
						TRACE_CPUPROFILER_EVENT_SCOPE_TEXT("MassProcessingQueue Async Runner Task");
						Run(ExecutionContext);
					},
					LowLevelTasks::ETaskPriority::Normal);

				if (MainThreadProcessorCount > 0)
				{
					UE::Tasks::FTask MainThreadRunner = UE::Tasks::Launch(TEXT("Mass Main Thread Processing Task"),
						[this, &ExecutionContext]()
						{
							TRACE_CPUPROFILER_EVENT_SCOPE_TEXT("MassProcessingQueue Main-Thread Runner Task");
							RunMainThread(ExecutionContext);
						},
						UE::Tasks::ETaskPriority::Normal,
						UE::Tasks::EExtendedTaskPriority::Inline);

					MainThreadRunner.Wait();
				}

				QueueRunner.Wait();

				check(CompletedProcessorCount.load() == ProcessorQueue.Num());
			}

			FinalizeAsyncCleanup(ExecutionContext, OnDoneNotification, OnPreCommandFlushNotification);
			return Private::MakeCompletedEvent();
		}
		else
		{
			TSharedPtr<FProcessingQueueAsyncCleanup> State = MakeShared<FProcessingQueueAsyncCleanup>(
				MoveTemp(ExecutionContext), EntityManager,
				MoveTemp(OnDoneNotification), MoveTemp(OnPreCommandFlushNotification));

			FMassExecutionContext* StateExecutionContextPtr = &State->ExecutionContext;

			FGraphEventRef RunnerEvent = FFunctionGraphTask::CreateAndDispatchWhenReady(
				[this, StateExecutionContextPtr]()
				{
					TRACE_CPUPROFILER_EVENT_SCOPE_TEXT("MassProcessingQueue Async Runner Task");
					Run(*StateExecutionContextPtr);
				},
				TStatId(), nullptr, ENamedThreads::AnyThread);

			if (MainThreadProcessorCount > 0)
			{
				UE::Tasks::FTask MainThreadRunner = UE::Tasks::Launch(TEXT("Mass Main Thread Processing Task"),
					[this, StateExecutionContextPtr]()
					{
						TRACE_CPUPROFILER_EVENT_SCOPE_TEXT("MassProcessingQueue Main-Thread Runner Task");
						RunMainThread(*StateExecutionContextPtr);
					},
					UE::Tasks::ETaskPriority::Normal,
					UE::Tasks::EExtendedTaskPriority::Inline);

				MainThreadRunner.Wait();
			}

			// GT cleanup task, prereq'd on the async runner.
			FGraphEventArray CleanupPrereqs{ RunnerEvent };
			FGraphEventRef CleanupEvent = FFunctionGraphTask::CreateAndDispatchWhenReady(
				[this, OwnedState = MoveTemp(State)]() mutable
				{
					TRACE_CPUPROFILER_EVENT_SCOPE_TEXT("MassProcessingQueue GT Cleanup");

					checkf(CompletedProcessorCount.load() == ProcessorQueue.Num(),
						TEXT("Mass processing queue runners returned with %d of %d processors completed - a processor was lost, never dispatched, or finished without reporting"),
						CompletedProcessorCount.load(), ProcessorQueue.Num());

					FMassExecutionContext LocalExecutionContext = MoveTemp(OwnedState->ExecutionContext);
					TFunction<void()> LocalOnDoneNotification = MoveTemp(OwnedState->OnDoneNotification);
					TFunction<void()> LocalOnPreCommandFlushNotification = MoveTemp(OwnedState->OnPreCommandFlushNotification);

					OwnedState.Reset();

					FinalizeAsyncCleanup(LocalExecutionContext, LocalOnDoneNotification, LocalOnPreCommandFlushNotification);
				},
				TStatId(), &CleanupPrereqs, ENamedThreads::GameThread);

			return CleanupEvent;
		}
#else
		{
			FMassEntityManager::FScopedProcessing ProcessingScope = EntityManager.NewProcessingScope();
			TRACE_CPUPROFILER_EVENT_SCOPE_TEXT("MassProcessingQueue Inline Runner");
			RunMainThread(ExecutionContext);
			checkf(CompletedProcessorCount.load() == ProcessorQueue.Num(),
				TEXT("Mass processing queue runners returned with %d of %d processors completed - a processor was lost, never dispatched, or finished without reporting"),
				CompletedProcessorCount.load(), ProcessorQueue.Num());
		}

		FinalizeAsyncCleanup(ExecutionContext, OnDoneNotification, OnPreCommandFlushNotification);
		return Private::MakeCompletedEvent();
#endif
	}

	void FProcessingQueue::FinalizeAsyncCleanup(FMassExecutionContext& ExecutionContext,
		const TFunction<void()>& OnDoneNotification,
		const TFunction<void()>& OnPreCommandFlushNotification)
	{
		FMassEntityManager& EntityManager = ExecutionContext.GetEntityManagerChecked();

		// There is a very small chance that the entity manager bookkeeping for the ProcessingScope
		// count hasn't settled by the time we get here.
		while (EntityManager.IsProcessing())
		{
			FPlatformProcess::YieldCycles(1);
		}

		//@todo: Command buffers need to be merged to sort them, but it would probably be faster to
		//	 sort them in place and process the commands directly. This would need a multi-container
		//	 sort method.
		if (&ExecutionContext.Defer() != &EntityManager.Defer())
		{
			ExecutionContext.Defer().MoveAppend(EntityManager.Defer());
		}

		FWriteScopeLock ScopeLock(CommandBuffersLock);
		while (CommandBufferPool.Num() > 0)
		{
			ExecutionContext.Defer().MoveAppend(*CommandBufferPool.Pop());
		}

		// this needs to happen after the ProcessingScope is destroyed:
		if (OnPreCommandFlushNotification)
		{
			// this will unlock observers so they execute when commands are flushed:
			OnPreCommandFlushNotification();
		}

		ExecutionContext.SetFlushDeferredCommands(true);
		ExecutionContext.FlushDeferred();

		CommandBufferPool.Reset();
		OnDoneNotification();
	}

	void FProcessingQueue::Reserve(int32 RequestorIndex)
	{
		FChangeListener Listener(QueueChangeTracker);

		for (;;)
		{
			if (TryReserve(RequestorIndex))
			{
				return;
			}
			Listener.WaitForChange();
		}
	}

	bool FProcessingQueue::TryReserve(int32 RequestorIndex)
	{
		return ActiveContentionTracker.TryActivate(RequestorIndex);
	}

	bool FProcessingQueue::ReleaseAndTryReserve(int32 IndexToRelease, int32 IndexToReserve)
	{
		// Releasing a contention slot can unblock another worker's TryReserve. Bump the change
		// tracker so waiters in FChangeListener::WaitForChange see the state change immediately
		// rather than relying on the WaitForChange timeout to retry.
		FChangeScope ReleaseScope(QueueChangeTracker);
		ActiveContentionTracker.Deactivate(IndexToRelease);
		return TryReserve(IndexToReserve);
	}

	void FProcessingQueue::ReleaseAndReserve(int32 IndexToRelease, int32 IndexToReserve)
	{
		if (ReleaseAndTryReserve(IndexToRelease, IndexToReserve))
		{
			return;
		}
		Reserve(IndexToReserve);
	}

	void FProcessingQueue::Release(int32 RequestorIndex)
	{
		// Bump the change tracker for the same reason as ReleaseAndTryReserve.
		FChangeScope ReleaseScope(QueueChangeTracker);
		ActiveContentionTracker.Deactivate(RequestorIndex);
	}

	FQueuedProcessor* FProcessingQueue::GetNextReadyProcessor(TArray<int32>& InOutRemainingIndices)
	{
		for (int32 QueueIndex : InOutRemainingIndices)
		{
			FQueuedProcessor& QueuedProcessor = ProcessorQueue[QueueIndex];
			if (QueuedProcessor.State == FQueuedProcessor::EState::Ready)
			{
				if (!ActiveContentionTracker.TryActivate(QueuedProcessor.ContentionIndex))
				{
					continue;
				}

				FChangeScope QueueChange(QueueChangeTracker);

				QueuedProcessor.State = FQueuedProcessor::EState::Running;

#if MASS_CONCURRENCY_STATS
				const int32 QueueActive = ++ActiveProcessorCount;
				const int32 GlobalActive = ++GActiveMassProcessorCount;
				TRACE_COUNTER_SET(MassProcessing_ActiveProcessors, GlobalActive);

				{
					int32 Prev = ExecutionConcurrencyHWM.load(std::memory_order_relaxed);
					while (QueueActive > Prev && !ExecutionConcurrencyHWM.compare_exchange_weak(Prev, QueueActive, std::memory_order_relaxed)) {}
				}
				TRACE_COUNTER_SET(MassProcessing_ExecutionHWM, ExecutionConcurrencyHWM.load(std::memory_order_relaxed));

				{
					int32 Prev = GGlobalMassConcurrencyHWM.load(std::memory_order_relaxed);
					while (QueueActive > Prev && !GGlobalMassConcurrencyHWM.compare_exchange_weak(Prev, QueueActive, std::memory_order_relaxed)) {}
				}
				TRACE_COUNTER_SET(MassProcessing_GlobalHWM, GGlobalMassConcurrencyHWM.load(std::memory_order_relaxed));
#endif

				--PendingProcessorCount;
				if (QueuedProcessor.bRequiresGameThread)
				{
					--PendingMainThreadProcessorCount;
				}
				else if (QueuedProcessor.bIsMainThreadCritical)
				{
					--PendingMainThreadCriticalProcessorCount;
				}
				// Ordering doesn't matter as this won't affect explicit ordering dependencies
				InOutRemainingIndices.RemoveSingleSwap(QueueIndex, EAllowShrinking::No);
				return &QueuedProcessor;
			}
		}
		return nullptr;
	}

	FQueuedProcessor* FProcessingQueue::GetNextReadySharedProcessor(TArray<int32>& InOutRemainingIndices)
	{
		// The critical-path and async lists are claimed from by both runners, so the scan-and-remove has to be
		// serialized. The lock nests outside FActiveContentionTracker's, never the other way around, and nothing
		// under it blocks: TryActivate either succeeds or reports contention immediately.
		FScopeLock Lock(&SharedIndicesCriticalSection);
		return GetNextReadyProcessor(InOutRemainingIndices);
	}

	void FProcessingQueue::ProcessorFinished(FQueuedProcessor& CompletedProcessor)
	{
		FChangeScope QueueChange(QueueChangeTracker);

		++CompletedProcessorCount;
#if MASS_CONCURRENCY_STATS
		--ActiveProcessorCount;
		const int32 GlobalActive = --GActiveMassProcessorCount;
		TRACE_COUNTER_SET(MassProcessing_ActiveProcessors, GlobalActive);
#endif
		CompletedProcessor.State = FQueuedProcessor::EState::Completed;

		if (CompletedProcessor.DependentProcessorIndices.Num() > 0)
		{
			for (int32 DependentProcessorIndex : CompletedProcessor.DependentProcessorIndices)
			{
				if (ProcessorQueue[DependentProcessorIndex].RemainingDependencyCount.fetch_sub(1) == 1)
				{
					check(ProcessorQueue[DependentProcessorIndex].State == FQueuedProcessor::EState::WaitingForDependencies);
					ProcessorQueue[DependentProcessorIndex].State = FQueuedProcessor::EState::Ready;
				}
			}
		}
		ActiveContentionTracker.Deactivate(CompletedProcessor.ContentionIndex);
	}

	void FProcessingQueue::MakeProcessorWorker(FMassExecutionContext& ExecutionContext, FQueuedProcessor* AssignedProcessor, bool bInLine)
	{
		if (bInLine)
		{
			if (AssignedProcessor)
			{
				FProcessorWorker ProcessorWorker(*this, ExecutionContext, true);
				ProcessorWorker.AssignProcessor(AssignedProcessor);
				ProcessorWorker.ExecuteProcessor();
			}
		}
		else
		{
			const LowLevelTasks::ETaskPriority Priority = AssignedProcessor && AssignedProcessor->bIsMainThreadCritical
				&& UE::Mass::Tweakables::bCriticalPathHighPriority
				? LowLevelTasks::ETaskPriority::High
				: LowLevelTasks::ETaskPriority::Normal;

			UE::Tasks::FTask WorkerTask = UE::Tasks::Launch(TEXT("Mass Processor Worker Task"),
				[this, &ExecutionContext, AssignedProcessor]()
				{
					TRACE_CPUPROFILER_EVENT_SCOPE_TEXT("Mass Processor Worker Task");
					FProcessorWorker ProcessorWorker(*this, ExecutionContext);
					if (AssignedProcessor)
					{
						ProcessorWorker.AssignProcessor(AssignedProcessor);
						ProcessorWorker.ExecuteProcessor();
					}
				},
				Priority);

			// Nest the worker under the currently-executing task
			UE::Tasks::AddNested(WorkerTask);
		}
	}

	void FProcessingQueue::MakeChunkWorker(FQueuedChunk* AssignedChunk, bool bInline)
	{
		// ChunkDone releases the chunk's contention colors under its own FChangeScope, and ChunksRemaining is
		// signalled via Task.Wait, so no outer FChangeScope is needed around the dispatch here.
		if (bInline)
		{
			FChunkWorker ChunkWorker(*this, AssignedChunk, bInline);
			if (ChunkWorker.Chunk)
			{
				ChunkWorker.ExecuteChunk(true);
			}
		}
		else
		{
			UE::Tasks::FTask WorkerTask = UE::Tasks::Launch(TEXT("Mass Chunk Worker Task"),
				[this, AssignedChunk]()
				{
					FChunkWorker ChunkWorker(*this, AssignedChunk);
					if (ChunkWorker.Chunk)
					{
						ChunkWorker.ExecuteChunk(false);
					}
				}
				, UE::Tasks::ETaskPriority::Normal);

			// Store the task on the persistent FQueuedProcessor so ProcessChunks can Wait() on it.
			if (AssignedChunk && AssignedChunk->OwningProcessorWorker && AssignedChunk->OwningProcessorWorker->RunningProcessor)
			{
				AssignedChunk->OwningProcessorWorker->RunningProcessor->DispatchedChunkTasks.Add(MoveTemp(WorkerTask));
			}
		}
	}

	TSharedPtr<FMassCommandBuffer> FProcessingQueue::GetOrCreateCommandBuffer()
	{
		if (CommandBuffersLock.TryWriteLock())
		{
			if (CommandBufferPool.IsEmpty())
			{
				CommandBuffersLock.WriteUnlock();
				return MakeShared<FMassCommandBuffer>();
			}
			TSharedPtr<FMassCommandBuffer> CommandBuffer = CommandBufferPool.Pop();
			CommandBuffersLock.WriteUnlock();
			CommandBuffer->ForceUpdateCurrentThreadID();
			return CommandBuffer;
		}
		// if the lock fails, just make a new one instead of blocking
		// @todo: consider creating a pool of chunk workers each with an owned command buffer to avoid creating them excessively
		return MakeShared<FMassCommandBuffer>();
	}

	void FProcessingQueue::ReturnCommandBufferToPool(TSharedPtr<FMassCommandBuffer>& InCommandBuffer)
	{
		FWriteScopeLock ScopeLock(CommandBuffersLock);
		check(InCommandBuffer.IsValid());
		checkSlow(CommandBufferPool.Contains(InCommandBuffer) == false);
		CommandBufferPool.Add(InCommandBuffer);
	}

	void FProcessingQueue::RunMainThread(FMassExecutionContext& ExecutionContext)
	{
#if MASS_DO_PARALLEL
		FChangeListener ChangeListener(QueueChangeTracker);
		for (;;)
		{
			// Main-thread processors first: no other runner can take them.
			if (FQueuedProcessor* QueuedProcessor = GetNextReadyProcessor(RemainingMainThreadProcessorIndices))
			{
				MakeProcessorWorker(ExecutionContext, QueuedProcessor, /*bInLine=*/true);
				continue;
			}

			// Nothing main-thread-ready, but whatever is left on the main-thread list is gated on the critical
			// path, so advance that here instead of waiting for a worker to get to it. The critical set is
			// closed under "depends on", so these never wait on a purely-async processor.
			if (FQueuedProcessor* QueuedProcessor = GetNextReadySharedProcessor(RemainingMainThreadCriticalProcessorIndices))
			{
				MakeProcessorWorker(ExecutionContext, QueuedProcessor, /*bInLine=*/true);
				continue;
			}

			// Test the claimed counts, not "nothing came back": both lists can come up empty-handed while their
			// processors are merely contending with something already running elsewhere.
			const bool bMainThreadWorkRemaining = PendingMainThreadProcessorCount.load() > 0
				|| PendingMainThreadCriticalProcessorCount.load() > 0;

			if (!bMainThreadWorkRemaining && !bMainThreadBlocking)
			{
				// Every main-thread processor has run (they're claimed and executed inline right here) and the
				// critical path is exhausted, which is everything the caller waits on. The async runner owns the
				// rest, so return rather than spin.
				return;
			}

			// Either the caller is blocked on the whole queue anyway, or the main thread's own work is
			// contention-stalled. Both cases are better served running an async processor than spinning: the
			// stall clears when the contending processor finishes, and that happens sooner with more throughput.
			if (FQueuedProcessor* QueuedProcessor = GetNextReadySharedProcessor(RemainingProcessorIndices))
			{
				MakeProcessorWorker(ExecutionContext, QueuedProcessor, /*bInLine=*/true);
				continue;
			}

			if (!bMainThreadWorkRemaining && PendingProcessorCount.load() == 0)
			{
				// Blocking, and every processor in the queue is claimed. The ones still executing are waited on
				// by the caller through the async runner.
				return;
			}

			// Nothing claimable anywhere - everything left contends with something running. No work to steal,
			// so wait for a completion to change that.
			ChangeListener.WaitForChange();
		}
#else
		// In non-parallel builds every processor is on the main-thread list, so drain it until the queue is empty.
		int32 CountRemaining = 0;
		do
		{
			if (FQueuedProcessor* QueuedProcessor = GetNextReadyProcessor(RemainingMainThreadProcessorIndices))
			{
				MakeProcessorWorker(ExecutionContext, QueuedProcessor, /*bInLine=*/true);
			}
			CountRemaining = PendingProcessorCount.load();
		} while (CountRemaining > 0);
#endif
	}

	void FProcessingQueue::Run(FMassExecutionContext& ExecutionContext)
	{
		// Sampled once so a mid-run toggle can't flip which runner owns the critical path partway through.
		// Leaving the list alone is all it takes: the main-thread runner drains the list itself.
		const bool bClaimCriticalPath = !UE::Mass::Tweakables::bCriticalPathMainThreadOnly;

		FChangeListener ChangeListener(QueueChangeTracker);
		for (;;)
		{
			// Dispatch all currently ready processors
			while (PendingProcessorCount.load() > 0)
			{
				// Critical-path processors first: the main thread can't finish until they do, so they gate the
				// whole queue's completion in a way the rest of the async work doesn't.
				FQueuedProcessor* QueuedProcessor = bClaimCriticalPath
					? GetNextReadySharedProcessor(RemainingMainThreadCriticalProcessorIndices)
					: nullptr;
				if (!QueuedProcessor)
				{
					QueuedProcessor = GetNextReadySharedProcessor(RemainingProcessorIndices);
				}
				if (!QueuedProcessor)
				{
					break;
				}
				MakeProcessorWorker(ExecutionContext, QueuedProcessor);
			}

			if (IsComplete())
			{
				break;
			}
			ChangeListener.WaitForChange();
		}
	}

	bool FProcessingQueue::IsComplete() const
	{
		return CompletedProcessorCount.load() == ProcessorQueue.Num();
	}

	int32 FProcessingQueue::ComputeGraphDepthRecursive(int32 ProcessorIndex, TArray<int32>& BestDepth)
	{
		if (BestDepth[ProcessorIndex] != -1)
		{
			return BestDepth[ProcessorIndex];
		}

		int32 MaxChildDepth = 0;

		// Find everyone who depends on THIS processor (ExecuteAfter this)
		for (int32 DependentIndex : ProcessorQueue[ProcessorIndex].DependentProcessorIndices)
		{
			int32 ChildDepth = ComputeGraphDepthRecursive(DependentIndex, BestDepth);
			if (ChildDepth > MaxChildDepth)
			{
				MaxChildDepth = ChildDepth;
			}
		}

		int32 MyDepth = MaxChildDepth + 1; // I am 1 deeper than my deepest dependent
		BestDepth[ProcessorIndex] = MyDepth;
		return MyDepth;
	}

	void FProcessingQueue::InitializeExplicitDependencies()
	{
		// Reset and build base maps
		TMap<FName, TArray<int32>> ClassToIndices; // class name -> processor indices
		TMap<FName, TArray<int32>> GroupToIndices; // group name -> processor indices

		ClassToIndices.Reserve(ProcessorQueue.Num());
		GroupToIndices.Reserve(ProcessorQueue.Num());

		for (int32 ProcessorIndex = 0; ProcessorIndex < ProcessorQueue.Num(); ++ProcessorIndex)
		{
			FQueuedProcessor& QueuedProcessor = ProcessorQueue[ProcessorIndex];
			QueuedProcessor.DependentProcessorIndices.Reset();
			QueuedProcessor.DependencyCount = 0;
			const FName ClassName = QueuedProcessor.Processor->GetClass()->GetFName();
			ClassToIndices.FindOrAdd(ClassName).Add(ProcessorIndex);

			const FName GroupName = QueuedProcessor.Processor->GetExecutionOrder().ExecuteInGroup;
			if (!GroupName.IsNone())
			{
				GroupToIndices.FindOrAdd(GroupName).Add(ProcessorIndex);
			}
		}

		// Helper: add a dependency on From to To meaning "To waits for From"
		auto AddEdge = [this](int32 FromIdx, int32 ToIdx)
			{
				if (FromIdx == INDEX_NONE || ToIdx == INDEX_NONE || FromIdx == ToIdx)
				{
					return;
				}
				FQueuedProcessor& From = ProcessorQueue[FromIdx];
				FQueuedProcessor& To = ProcessorQueue[ToIdx];

				if(!From.DependentProcessorIndices.Contains(ToIdx))
				{
					From.DependentProcessorIndices.Add(ToIdx);
					++To.DependencyCount;
				}
			};

		// Helper: resolve a name to a set of processor indices
		auto GetIndicesForName = [&GroupToIndices, &ClassToIndices](const FName& Name) -> TSet<int32>
			{
				TSet<int32> Indices;

				if (const TArray<int32>* GroupMatches = GroupToIndices.Find(Name))
				{
					for (int32 Idx : *GroupMatches)
					{
						Indices.Add(Idx);
					}
				}
				if (const TArray<int32>* ClassMatches = ClassToIndices.Find(Name))
				{
					for (int32 Idx : *ClassMatches)
					{
						Indices.Add(Idx);
					}
				}
				return Indices;
			};

		for (int32 ProcessorIndex = 0; ProcessorIndex < ProcessorQueue.Num(); ++ProcessorIndex)
		{
			UMassProcessor* const Processor = ProcessorQueue[ProcessorIndex].Processor;

			const FMassProcessorExecutionOrder& Order = Processor->GetExecutionOrder();
			for (const FName& BeforeName : Order.ExecuteBefore)
			{
				const TSet<int32> BeforeIndices = GetIndicesForName(BeforeName);
				for (int32 BeforeIndex : BeforeIndices)
				{
					AddEdge(ProcessorIndex, BeforeIndex);
				}
			}

			for (const FName& AfterName : Order.ExecuteAfter)
			{
				const TSet<int32> AfterIndices = GetIndicesForName(AfterName);
				for (int32 AfterIndex : AfterIndices)
				{
					AddEdge(AfterIndex, ProcessorIndex);
				}
			}
		}
		if (CheckForValidDependencies())
		{
			// @todo: distribute workers favoring higher graph depth
			// Calculate Graph Depth for each processor
			TArray<int32> BestDepth;
			BestDepth.Init(-1, ProcessorQueue.Num());

			for (int32 i = 0; i < ProcessorQueue.Num(); ++i)
			{
				ProcessorQueue[i].GraphDepth = ComputeGraphDepthRecursive(i, BestDepth);
			}
		}
	}

	void FProcessingQueue::IdentifyMainThreadCriticalProcessors()
	{
		// Without MASS_DO_PARALLEL every processor runs on the main thread anyway, so none is singled out as
		// critical and the flag stays false for the whole queue.
		for (FQueuedProcessor& QueuedProcessor : ProcessorQueue)
		{
			QueuedProcessor.bIsMainThreadCritical = false;
		}

#if MASS_DO_PARALLEL
		// A processor that doesn't require the main thread is still on the main thread's critical path when a
		// main-thread processor depends on it, directly or transitively: the main-thread runner can't complete
		// until it does. Walking the dependency edges backwards from every main-thread processor marks exactly
		// that ancestor set, which is closed under "depends on" - an ancestor of a critical processor is an
		// ancestor of the same main-thread processor - so a critical processor never waits on a purely-async
		// one, and the main-thread runner draining this list alone can always make progress.
		const int32 ProcessorCount = ProcessorQueue.Num();

		// DependentProcessorIndices points forwards ("runs after me"), so build the reverse edges once.
		TArray<TArray<int32>> PrerequisiteIndices;
		PrerequisiteIndices.SetNum(ProcessorCount);

		TArray<int32> Stack;
		Stack.Reserve(ProcessorCount);

		int32 ProcessorIndex = 0;
		for (const FQueuedProcessor& QueuedProcessor : ProcessorQueue)
		{
			for (int32 DependentIndex : QueuedProcessor.DependentProcessorIndices)
			{
				PrerequisiteIndices[DependentIndex].Add(ProcessorIndex);
			}

			if (QueuedProcessor.bRequiresGameThread)
			{
				Stack.Add(ProcessorIndex);
			}

			++ProcessorIndex;
		}

		while (Stack.Num() > 0)
		{
			const int32 CurrentIndex = Stack.Pop(EAllowShrinking::No);
			for (int32 PrerequisiteIndex : PrerequisiteIndices[CurrentIndex])
			{
				FQueuedProcessor& Prerequisite = ProcessorQueue[PrerequisiteIndex];
				// Main-thread processors are tracked in their own list and were all seeded above, and an
				// already-marked one has had its own ancestors walked, so neither needs visiting again.
				if (Prerequisite.bRequiresGameThread || Prerequisite.bIsMainThreadCritical)
				{
					continue;
				}
				Prerequisite.bIsMainThreadCritical = true;
				Stack.Add(PrerequisiteIndex);
			}
		}
#endif // MASS_DO_PARALLEL
	}

	bool FProcessingQueue::CheckForValidDependencies()
	{
		const int32 NumProcessors = ProcessorQueue.Num();
		if (NumProcessors == 0)
		{
			return true;
		}

		TQueue<int32> Queue;
		for (int32 ProcessorIndex = 0; ProcessorIndex < NumProcessors; ++ProcessorIndex)
		{
			ProcessorQueue[ProcessorIndex].PrepareForExecute();
			if (ProcessorQueue[ProcessorIndex].RemainingDependencyCount.load() == 0)
			{
				Queue.Enqueue(ProcessorIndex);
			}
		}

		int32 Processed = 0;
		int32 Index;
		while (Queue.Dequeue(Index))
		{
			++Processed;

			FQueuedProcessor& QueuedProcessor = ProcessorQueue[Index];
			for (int32 DepIndex : QueuedProcessor.DependentProcessorIndices)
			{
				FQueuedProcessor& Dep = ProcessorQueue[DepIndex];
				int32 NewCount = --Dep.RemainingDependencyCount;
				if (NewCount == 0)
				{
					Queue.Enqueue(DepIndex);
				}
			}
		}

		checkf(Processed == NumProcessors, TEXT("Explicit dependency cycle detected."));
		return Processed == NumProcessors;
	}

	void FProcessingQueue::InitQueue()
	{
		bProcessorListDirty = false;
		const int32 ProcessorCount = Processors.Num();
		// todo: sort processors
		int32 GlobalContendersCount = 0;
		int32 DirectContendersCount = 0;
		ProcessorQueue.Reset(ProcessorCount);
		RemainingProcessorIndices.Reserve(ProcessorCount);
		RemainingMainThreadCriticalProcessorIndices.Reserve(ProcessorCount);

		for (UMassProcessor* Processor : Processors.GetProcessorsView())
		{
			FQueuedProcessor& QueuedProcessor = ProcessorQueue.Emplace_GetRef(Processor);
			QueuedProcessor.ContentionIndex = GlobalContendersCount++;
			for (int32 QueryIndex = 0; QueryIndex < QueuedProcessor.QueryCount; ++QueryIndex)
			{
				QueuedProcessor.QueryInfos[QueryIndex].QueryContentionIndex = GlobalContendersCount++;
				QueuedProcessor.QueryInfos[QueryIndex].ChunkGlobalContentionIndex = GlobalContendersCount++;
				QueuedProcessor.QueryInfos[QueryIndex].ChunkContentionIndex = DirectContendersCount++;
			}
			QueuedProcessor.InitThreadRequirement();
		}

		InitializeExplicitDependencies();

		// Needs the dependency edges from InitializeExplicitDependencies and the thread requirements from
		// InitThreadRequirement above.
		IdentifyMainThreadCriticalProcessors();

		ContentionMatrix.Init(GlobalContendersCount);
		ActiveContentionTracker.Init();

		// ChunkContentionMatrix holds the direct-chunk conflict graph; consumed by AssignContentionColors
		// below to build the per-query color masks.
		ChunkContentionMatrix.Init(DirectContendersCount);

		for (int32 ProcessorIndexA = 0; ProcessorIndexA < ProcessorCount - 1; ++ProcessorIndexA)
		{
			FQueuedProcessor& QueuedProcessorA = ProcessorQueue[ProcessorIndexA];

			for (int32 ProcessorIndexB = ProcessorIndexA + 1; ProcessorIndexB < ProcessorCount; ++ProcessorIndexB)
			{
				FQueuedProcessor& QueuedProcessorB = ProcessorQueue[ProcessorIndexB];

				// init mutual contention for ProcessorA vs ProcessorB
				QueuedProcessorA.InitWriteContention(ContentionMatrix, QueuedProcessorB);

				for (int32 QueryIndexB = 0; QueryIndexB < QueuedProcessorB.QueryCount; ++QueryIndexB)
				{
					// init mutual contention for ProcessorA vs each query owned by ProcessorB
					QueuedProcessorB.InitWriteContention(ContentionMatrix, QueryIndexB, QueuedProcessorA);
				}

				for (int32 QueryIndexA = 0; QueryIndexA < QueuedProcessorA.QueryCount; ++QueryIndexA)
				{
					// init mutual contention for ProcessorB vs each query owned by ProcessorA
					QueuedProcessorA.InitWriteContention(ContentionMatrix, QueryIndexA, QueuedProcessorB);
					for (int32 QueryIndexB = 0; QueryIndexB < QueuedProcessorB.QueryCount; ++QueryIndexB)
					{
						// init mutual cross-chunk contention for each query owned by ProcessorB vs each query owned by ProcessorA
						// "cross-chunk contention" means there's contention even if the chunks are different (indirect access, subsystems, etc)
						QueuedProcessorA.InitCrossChunkWriteContention(ContentionMatrix, QueryIndexA, QueuedProcessorB, QueryIndexB);

						// init mutual chunk contention for each query owned by ProcessorB vs each query owned by ProcessorA
						// "chunk contention" means there's contention only within the access for a given chunk (direct access, composition changes, etc)
						QueuedProcessorA.InitChunkWriteContention(ChunkContentionMatrix, QueryIndexA, QueuedProcessorB, QueryIndexB);
					}
				}
			}
		}

		// Precompute whether each query has any global (cross-chunk) contender. A query with none can skip
		// the ChunkGlobalContentionIndex reservation entirely at execution time (it would never block or be
		// blocked), saving a reserve/release pair per query.
		for (FQueuedProcessor& QueuedProcessor : ProcessorQueue)
		{
			for (FQueryInfo& QueryInfo : QueuedProcessor.QueryInfos)
			{
				QueryInfo.bHasGlobalChunkContenders =
					QueryInfo.ChunkGlobalContentionIndex != INDEX_NONE
					&& !ContentionMatrix.IsRowEmpty(QueryInfo.ChunkGlobalContentionIndex);
			}
		}

		// Turn the direct-chunk contention graph into per-query 64-bit "color" masks for O(1) per-chunk
		// contention resolution at execution time.
		AssignContentionColors();
	}

	void FProcessingQueue::AssignContentionColors()
	{
		// Build per-query color masks such that two queries' masks intersect iff they could concurrently
		// conflict on a shared chunk (so a conflicting query, sharing >=1 bit, can detect another query active
		// on the same chunk and defer). Method: cover the conflict graph's edges with cliques; each clique gets
		// one color bit, OR'd into every member query's mask. Non-adjacent queries never share a clique ->
		// disjoint masks -> no false contention. Computed once per pipeline build.
		//
		// The adjacency is direct-chunk contention (ChunkContentionMatrix) MINUS every pair that provably
		// cannot be in the chunk-processing phase at the same time. Those pairs never need a shared color, and
		// pruning them is what keeps the color count within the 64-bit budget (see Contends below).
		const int32 NumQueries = ChunkContentionMatrix.GetSize();

		// Dense query id -> FQueryInfo* and -> owning processor index; clear any prior masks.
		TArray<FQueryInfo*> Queries;
		Queries.Init(nullptr, NumQueries);
		TArray<int32> QueryProcessorIndex;
		QueryProcessorIndex.Init(INDEX_NONE, NumQueries);
		for (int32 ProcessorIndex = 0; ProcessorIndex < ProcessorQueue.Num(); ++ProcessorIndex)
		{
			for (FQueryInfo& QueryInfo : ProcessorQueue[ProcessorIndex].QueryInfos)
			{
				QueryInfo.ContentionColorMask = 0;
				// InitQueue assigns every query a dense index (DirectContendersCount++), so INDEX_NONE here means
				// a query slipped through unassigned. Mask 0 doubles as the legitimate "contends with nobody"
				// value, so an unassigned index would silently skip all gating (== data race) rather than fail
				// loudly - assert instead.
				checkSlow(QueryInfo.ChunkContentionIndex != INDEX_NONE);
				if (Queries.IsValidIndex(QueryInfo.ChunkContentionIndex))
				{
					Queries[QueryInfo.ChunkContentionIndex] = &QueryInfo;
					QueryProcessorIndex[QueryInfo.ChunkContentionIndex] = ProcessorIndex;
				}
			}
		}

		if (NumQueries == 0)
		{
			return;
		}

		// Transitive reachability over the explicit processor-ordering DAG (edge: a processor -> each of its
		// DependentProcessorIndices, i.e. processors that must run after it). If one processor is reachable
		// from the other, the two run in separate ordering phases and never overlap.
		const int32 ProcessorCount = ProcessorQueue.Num();
		const int32 ProcWordsPerRow = FMath::Max(1, (ProcessorCount + 63) / 64);
		TArray<uint64> ProcReachable; // ProcReachable[P] = set of processors that must run after P
		ProcReachable.SetNumZeroed(ProcessorCount * ProcWordsPerRow);
		auto MarkReachable = [&](int32 ProcessorIndexA, int32 ProcessorIndexB)
		{
			ProcReachable[ProcessorIndexA * ProcWordsPerRow + (ProcessorIndexB >> 6)] |= (uint64(1) << (ProcessorIndexB & 63));
		};
		auto IsReachable = [&](int32 ProcessorIndexA, int32 ProcessorIndexB) -> bool
		{
			return (ProcReachable[ProcessorIndexA * ProcWordsPerRow + (ProcessorIndexB >> 6)] & (uint64(1) << (ProcessorIndexB & 63))) != 0;
		};
		{
			TArray<int32> Stack;
			for (int32 Root = 0; Root < ProcessorCount; ++Root)
			{
				Stack.Reset();
				Stack.Add(Root);
				while (Stack.Num() > 0)
				{
					const int32 Current = Stack.Pop(EAllowShrinking::No);
					for (int32 Dependent : ProcessorQueue[Current].DependentProcessorIndices)
					{
						if (ProcessorQueue.IsValidIndex(Dependent) && !IsReachable(Root, Dependent))
						{
							MarkReachable(Root, Dependent);
							Stack.Add(Dependent);
						}
					}
				}
			}
		}

		// Two queries need a shared color only if they have direct-chunk contention AND could actually be
		// processing chunks at the same time. Drop the edge when they provably cannot run concurrently:
		//  - same processor (a processor runs its queries sequentially), or
		//  - one processor is ordered before the other in the dependency DAG (at any distance), or
		//  - their chunk-processing reservations (ChunkGlobalContentionIndex) are globally mutually exclusive,
		//    so the scheduler never lets both into the chunk-processing phase at once.
		// Each is a proof that the pair never co-processes a chunk, so dropping the edge cannot cause a race.
		auto Contends = [&](int32 QueryIndexA, int32 QueryIndexB) -> bool
		{
			if (!ChunkContentionMatrix.Test(QueryIndexA, QueryIndexB))
			{
				return false;
			}
			const int32 ProcA = QueryProcessorIndex[QueryIndexA];
			const int32 ProcB = QueryProcessorIndex[QueryIndexB];
			if (ProcA != INDEX_NONE && ProcB != INDEX_NONE)
			{
				// Dropping the edge for a DAG-ordered pair is load-bearing for correctness, and safe only
				// because a prerequisite's chunk work is fully drained before any dependent is unblocked:
				// ProcessChunks does DispatchedChunkTasks.Wait() + Reset(), and ProcessorFinished (the only
				// place a dependent goes Ready) runs after that. If a dependent were ever unblocked before the
				// prerequisite's chunk workers finished, the two could co-process a shared chunk with disjoint
				// masks (missed contention = data race), so keep that ordering intact if you touch it.
				if (ProcA == ProcB || IsReachable(ProcA, ProcB) || IsReachable(ProcB, ProcA))
				{
					return false;
				}
			}
			const FQueryInfo* QueryA = Queries[QueryIndexA];
			const FQueryInfo* QueryB = Queries[QueryIndexB];
			if (QueryA && QueryB
				&& QueryA->ChunkGlobalContentionIndex != INDEX_NONE
				&& QueryB->ChunkGlobalContentionIndex != INDEX_NONE
				&& ContentionMatrix.Test(QueryA->ChunkGlobalContentionIndex, QueryB->ChunkGlobalContentionIndex))
			{
				return false;
			}
			return true;
		};

		// Covered-edge bitset (lower triangle stored symmetrically via helper).
		const int32 WordsPerRow = (NumQueries + 63) / 64;
		TArray<uint64> Covered;
		Covered.SetNumZeroed(NumQueries * WordsPerRow);
		auto IsCovered = [&](int32 IndexA, int32 IndexB) -> bool
		{
			return (Covered[IndexA * WordsPerRow + (IndexB >> 6)] & (uint64(1) << (IndexB & 63))) != 0;
		};
		auto MarkCovered = [&](int32 IndexA, int32 IndexB)
		{
			Covered[IndexA * WordsPerRow + (IndexB >> 6)] |= (uint64(1) << (IndexB & 63));
			Covered[IndexB * WordsPerRow + (IndexA >> 6)] |= (uint64(1) << (IndexA & 63));
		};

		TArray<uint64> ColorMasks;
		ColorMasks.SetNumZeroed(NumQueries);
		TArray<int32> ColorMemberCount; // per color bit: how many queries carry it (overflow load-balancing)
		int32 ColorsRequested = 0;

		auto AssignColorToClique = [&](const TArray<int32>& Clique)
		{
			const int32 Requested = ColorsRequested++;
			int32 Bit;
			if (Requested < 64)
			{
				Bit = Requested;
				ColorMemberCount.Add(0);
			}
			else
			{
				// Out of bits: reuse the least-loaded existing color. Correctness-preserving (only adds
				// conservative false contention between unrelated queries that now share this bit).
				Bit = 0;
				for (int32 Candidate = 1; Candidate < 64; ++Candidate)
				{
					if (ColorMemberCount[Candidate] < ColorMemberCount[Bit])
					{
						Bit = Candidate;
					}
				}
			}
			const uint64 ColorBit = uint64(1) << Bit;
			for (int32 Member : Clique)
			{
				ColorMasks[Member] |= ColorBit;
			}
			ColorMemberCount[Bit] += Clique.Num();
		};

		TArray<int32> Clique;
		for (int32 IndexA = 0; IndexA < NumQueries; ++IndexA)
		{
			// Skip queries with no direct-chunk contender at all: their row is empty, so Contends(A, *) is
			// always false and the inner scan below would do no work. Most queries fall here (the contending
			// subset is small), so this collapses the effective problem size to the queries that actually
			// contend. Output-identical: an isolated query keeps its cleared mask 0 via the final write-back.
			if (ChunkContentionMatrix.IsRowEmpty(IndexA))
			{
				continue;
			}
			for (int32 IndexB = IndexA + 1; IndexB < NumQueries; ++IndexB)
			{
				if (!Contends(IndexA, IndexB) || IsCovered(IndexA, IndexB))
				{
					continue;
				}

				// Greedily grow a maximal clique that contains edge (A,B).
				Clique.Reset();
				Clique.Add(IndexA);
				Clique.Add(IndexB);
				for (int32 IndexV = 0; IndexV < NumQueries; ++IndexV)
				{
					if (IndexV == IndexA || IndexV == IndexB)
					{
						continue;
					}
					bool bAdjacentToAll = true;
					for (int32 Member : Clique)
					{
						if (!Contends(IndexV, Member))
						{
							bAdjacentToAll = false;
							break;
						}
					}
					if (bAdjacentToAll)
					{
						Clique.Add(IndexV);
					}
				}

				AssignColorToClique(Clique);
				for (int32 IndexI = 0; IndexI < Clique.Num(); ++IndexI)
				{
					for (int32 IndexJ = IndexI + 1; IndexJ < Clique.Num(); ++IndexJ)
					{
						MarkCovered(Clique[IndexI], Clique[IndexJ]);
					}
				}
			}
		}

		for (int32 QueryId = 0; QueryId < NumQueries; ++QueryId)
		{
			if (Queries[QueryId])
			{
				Queries[QueryId]->ContentionColorMask = ColorMasks[QueryId];
			}
		}

		if (ColorsRequested > 64)
		{
			// Overflowing the 64-color budget silently degrades scheduling (non-conflicting queries falsely
			// serialize on shared chunks), so report it even in shipping. This runs only on queue build, not
			// per frame, and log-once keeps it from ever becoming spam.
			static bool bLoggedColorOverflow = false;
			if (!bLoggedColorOverflow)
			{
				bLoggedColorOverflow = true;
				UE_LOG(LogMass, Warning,
					TEXT("Mass ProcessingQueue: direct-chunk contention needed %d color groups (> 64 bit budget); merged conservatively, so some non-conflicting queries will falsely serialize on shared chunks."),
					ColorsRequested);
			}
		}
#if !UE_BUILD_SHIPPING
		UE_CLOG(ColorsRequested <= 64, LogMass, Verbose,
			TEXT("Mass ProcessingQueue: %d queries resolved to %d direct-chunk contention color groups."),
			NumQueries, ColorsRequested);
#endif
	}
} // namespace UE::Mass

#undef MASS_PROCESSING_QUEUE_LOGGING
#undef REUSE_CHUNK_QUEUE_ENTRIES
#undef LOCTEXT_NAMESPACE