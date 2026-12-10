// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassExecutor.h"
#include "MassProcessingTypes.h"
#include "MassProcessor.h"
#include "MassCommandBuffer.h"
#include "MassExecutionContext.h"
#include "MassProcessingContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace UE::Mass::Executor
{

FORCEINLINE void ExecuteProcessors(FMassEntityManager& EntityManager, TArrayView<UMassProcessor* const> Processors, FMassExecutionContext& ExecutionContext)
{
	for (UMassProcessor* Proc : Processors)
	{
		if (LIKELY(Proc->IsActive()))
		{
			Proc->CallExecute(EntityManager, ExecutionContext);
		}
	}
}

void Run(FMassRuntimePipeline& RuntimePipeline, FProcessingContext& ProcessingContext)
{
	if (!ensure(ProcessingContext.GetDeltaSeconds() >= 0.f)
		|| !ensure(RuntimePipeline.GetProcessors().Find(nullptr) == INDEX_NONE))
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE_STR("MassExecutor Run Pipeline")
	RunProcessorsView(RuntimePipeline.GetMutableProcessors(), ProcessingContext);
}

void RunSparseEntities(FMassRuntimePipeline& RuntimePipeline, FProcessingContext& ProcessingContext, FMassArchetypeHandle Archetype, TConstArrayView<FMassEntityHandle> Entities)
{
	if (!ensure(RuntimePipeline.GetProcessors().Find(nullptr) == INDEX_NONE)
		|| RuntimePipeline.Num() == 0
		|| !ensureMsgf(Archetype.IsValid(), TEXT("The Archetype passed in to UE::Mass::Executor::RunSparseEntities is invalid")))
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE_STR("MassExecutor RunSparseEntities");

	const FMassArchetypeEntityCollection EntityCollection(Archetype, Entities, FMassArchetypeEntityCollection::NoDuplicates);
	RunProcessorsView(RuntimePipeline.GetMutableProcessors(), ProcessingContext, MakeArrayView(&EntityCollection, 1));
}

void RunWithCollection(FMassRuntimePipeline& RuntimePipeline, FProcessingContext& ProcessingContext, const FMassArchetypeEntityCollection& EntityCollection)
{
	if (!ensure(RuntimePipeline.GetProcessors().Find(nullptr) == INDEX_NONE)
		|| RuntimePipeline.Num() == 0
		|| !ensureMsgf(EntityCollection.GetArchetype().IsValid(), TEXT("The Archetype of EntityCollection passed in to UE::Mass::Executor::RunWithCollection is invalid")))
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE_STR("MassExecutor RunWithCollection");

	RunProcessorsView(RuntimePipeline.GetMutableProcessors(), ProcessingContext, MakeArrayView(&EntityCollection, 1));
}

void Run(UMassProcessor& Processor, FProcessingContext& ProcessingContext)
{
	if (!ensure(ProcessingContext.GetDeltaSeconds() >= 0.f))
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE_STR("MassExecutor Run")

	UMassProcessor* ProcPtr = &Processor;
	RunProcessorsView(MakeArrayView(&ProcPtr, 1), ProcessingContext);
}

void RunProcessorsView(TArrayView<UMassProcessor* const> Processors, FProcessingContext& ProcessingContext, TConstArrayView<FMassArchetypeEntityCollection> EntityCollections)
{
#if WITH_MASSENTITY_DEBUG
	if (Processors.Find(nullptr) != INDEX_NONE)
	{
		UE_LOGF(LogMass, Error, "%ls input Processors contains nullptr. Bailing out.", ANSI_TO_TCHAR(__FUNCTION__));
		return;
	}
#endif // WITH_MASSENTITY_DEBUG

	TRACE_CPUPROFILER_EVENT_SCOPE(MassExecutor_RunProcessorsView);

	FMassExecutionContext& ExecutionContext = ProcessingContext.GetExecutionContext();
	FMassEntityManager& EntityManager = *ProcessingContext.GetEntityManager();
	FMassEntityManager::FScopedProcessing ProcessingScope = EntityManager.NewProcessingScope();

	if (EntityCollections.Num() == 0)
	{
		ExecuteProcessors(EntityManager, Processors, ExecutionContext);
	}
	else
	{
		for (const FMassArchetypeEntityCollection& Collection : EntityCollections)
		{
			ExecutionContext.SetEntityCollection(Collection);
			ExecuteProcessors(EntityManager, Processors, ExecutionContext);
			ExecutionContext.ClearEntityCollection();
		}
	}
}

// Keeps the owning EntityManager's processing scope open across the whole async dispatch-to-flush window
// so IsProcessing() never transiently reads false mid-pipeline.
struct FAsyncProcessingWindow
{
	explicit FAsyncProcessingWindow(FMassEntityManager& EntityManager)
		: ProcessingScope(EntityManager.NewProcessingScope())
	{}
	FMassEntityManager::FScopedProcessing ProcessingScope;
};

struct FMassExecutorDoneTask
{
	FMassExecutorDoneTask(FMassExecutionContext&& InExecutionContext, TFunction<void()> InOnDoneNotification, TFunction<void()> InOnPreCommandFlushNotification, const FString& InDebugName, ENamedThreads::Type InDesiredThread
		, TSharedPtr<FAsyncProcessingWindow> InWindow)
		: ExecutionContext(InExecutionContext)
		, OnDoneNotification(InOnDoneNotification)
		, OnPreCommandFlushNotification(InOnPreCommandFlushNotification)
		, DebugName(InDebugName)
		, DesiredThread(InDesiredThread)
		, Window(MoveTemp(InWindow))
	{
	}
	static TStatId GetStatId()
	{
		RETURN_QUICK_DECLARE_CYCLE_STAT(FMassExecutorDoneTask, STATGROUP_TaskGraphTasks);
	}

	ENamedThreads::Type GetDesiredThread()
	{
		return DesiredThread;
	}

	static ESubsequentsMode::Type GetSubsequentsMode()
	{
		return ESubsequentsMode::TrackSubsequents;
	}
	void DoTask(ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE_STR("Flush Deferred Commands Parallel");
		SCOPE_CYCLE_COUNTER(STAT_Mass_Total);

		FMassEntityManager& EntityManagerRef = ExecutionContext.GetEntityManagerChecked();

		if (&ExecutionContext.Defer() != &EntityManagerRef.Defer())
		{
			ExecutionContext.Defer().MoveAppend(EntityManagerRef.Defer());
		}

		UE_LOGF(LogMass, VeryVerbose, "MassExecutor %ls tasks DONE", *DebugName);

		// All per-processor tasks have completed (this task is prerequisite-gated on them), so releasing the window
		// is expected to close the last processing scope. It has to happen before flushing deferred commands -
		// FMassEntityManager::FlushCommands refuses to run while IsProcessing() is true.
		Window.Reset();

		if (OnPreCommandFlushNotification)
		{
			OnPreCommandFlushNotification();
		}

		ExecutionContext.SetFlushDeferredCommands(true);
		ExecutionContext.FlushDeferred();
		OnDoneNotification();
	}
private:
	FMassExecutionContext ExecutionContext;
	TFunction<void()> OnDoneNotification;
	TFunction<void()> OnPreCommandFlushNotification;
	FString DebugName;
	ENamedThreads::Type DesiredThread;
	TSharedPtr<FAsyncProcessingWindow> Window;
};

struct FMassExecutorDispatchTask
{
	FMassExecutorDispatchTask(const FMassExecutionContext& InExecutionContext, const TSharedPtr<FMassEntityManager>& InEntityManager, UMassProcessor& InProcessor
		, TFunction<void()> InOnDoneNotification, TFunction<void()> InOnPreCommandFlushNotification, const FString& InDebugName, ENamedThreads::Type InDesiredEndTaskThread
		, TSharedPtr<FAsyncProcessingWindow> InWindow)
		: ExecutionContext(InExecutionContext)
		, OnDoneNotification(InOnDoneNotification)
		, OnPreCommandFlushNotification(InOnPreCommandFlushNotification)
		, DebugName(InDebugName)
		, EntityManager(InEntityManager)
		, Processor(InProcessor)
		, DesiredEndTaskThread(InDesiredEndTaskThread)
		, Window(MoveTemp(InWindow))
	{
	}
	static TStatId GetStatId()
	{
		RETURN_QUICK_DECLARE_CYCLE_STAT(FMassExecutorDispatchTask, STATGROUP_TaskGraphTasks);
	}

	static ENamedThreads::Type GetDesiredThread()
	{
		return ENamedThreads::AnyHiPriThreadHiPriTask;
	}
	static ESubsequentsMode::Type GetSubsequentsMode()
	{
		return ESubsequentsMode::TrackSubsequents;
	}
	void DoTask(ENamedThreads::Type /*CurrentThread*/, const FGraphEventRef& MyCompletionGraphEvent)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE_STR("Dispatch Processors Async")
		FGraphEventRef CompletionEvent;
		FMassExecutionContext ExecutionContextThread = ExecutionContext;
		CompletionEvent = Processor.DispatchProcessorTasks(EntityManager, ExecutionContextThread, {});
		if (CompletionEvent.IsValid())
		{
			const FGraphEventArray Prerequisites = { CompletionEvent };

			// Hand the window over to the done task, making it the sole owner. This task must not retain
			// a reference past its DoTask - a lingering second owner would keep the processing scope open
			// when the done task's flush expects to have closed the last one.
			CompletionEvent = TGraphTask<FMassExecutorDoneTask>::CreateTask(&Prerequisites)
				.ConstructAndDispatchWhenReady(MoveTemp(ExecutionContextThread), OnDoneNotification, OnPreCommandFlushNotification, Processor.GetName(), DesiredEndTaskThread, MoveTemp(Window));
		}
		else
		{
			// No processor tasks were dispatched, so no done task will run - close the processing window here.
			// Note that no command flush happens on this path.
			Window.Reset();
		}

		if (CompletionEvent.IsValid())
		{
			MyCompletionGraphEvent->DontCompleteUntil(CompletionEvent);
		}
	}
private:
	FMassExecutionContext ExecutionContext;
	TFunction<void()> OnDoneNotification;
	TFunction<void()> OnPreCommandFlushNotification;
	FString DebugName;
	TSharedPtr<FMassEntityManager> EntityManager;
	UMassProcessor& Processor;
	ENamedThreads::Type DesiredEndTaskThread;
	TSharedPtr<FAsyncProcessingWindow> Window;
};

FGraphEventRef TriggerParallelTasks(UMassProcessor& Processor, FProcessingContext&& ProcessingContext, TFunction<void()> OnDoneNotification, ENamedThreads::Type CurrentThread, TFunction<void()> OnPreCommandFlushNotification)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassExecutor_RunParallel);

	TSharedPtr<FMassEntityManager> EntityManager = ProcessingContext.EntityManager;

	// Open the processing window on the calling thread, before any task gets dispatched, so IsProcessing() is
	// already true when this function returns and holds without interruption until the done task closes the
	// window just before flushing deferred commands.
	TSharedPtr<FAsyncProcessingWindow> Window = MakeShared<FAsyncProcessingWindow>(*EntityManager);

	// We need to transfer ProcessingContext's ExecutionContext - otherwise ProcessingContext's destructor will attempt
	// flushing stored commands.
	FMassExecutionContext ExecutionContext = MoveTemp(ProcessingContext).GetExecutionContext();

	FGraphEventRef DispatchEvent;
	{
		TRACE_CPUPROFILER_EVENT_SCOPE_STR("Dispatch Processors")
		FGraphEventArray Prerequisites;
		DispatchEvent  = TGraphTask<FMassExecutorDispatchTask>::CreateTask(&Prerequisites)
			.ConstructAndDispatchWhenReady(ExecutionContext, EntityManager, Processor, OnDoneNotification, OnPreCommandFlushNotification, Processor.GetName(), CurrentThread, MoveTemp(Window));
	}

	return DispatchEvent;
}

//-----------------------------------------------------------------------------
// DEPRECATED
//-----------------------------------------------------------------------------
inline FGraphEventRef TriggerParallelTasks(UMassProcessor& Processor, FProcessingContext& ProcessingContext, TFunction<void()> OnDoneNotification
		, ENamedThreads::Type CurrentThread)
{
	FProcessingContext LocalContext = ProcessingContext;
	return TriggerParallelTasks(Processor, MoveTemp(LocalContext), OnDoneNotification, CurrentThread);
}

} // namespace UE::Mass::Executor
