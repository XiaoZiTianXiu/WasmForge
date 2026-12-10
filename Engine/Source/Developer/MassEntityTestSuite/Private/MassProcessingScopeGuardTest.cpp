// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCommandBuffer.h"
#include "MassEntityManager.h"
#include "MassEntityTestTypes.h"
#include "MassEntityTypes.h"
#include "MassExecutionContext.h"
#include "MassExecutor.h"
#include "MassObserverManager.h"
#include "MassObserverNotificationTypes.h"
#include "MassProcessingContext.h"
#include "Tasks/Task.h"

#define LOCTEXT_NAMESPACE "MassTest"

UE_DISABLE_OPTIMIZATION_SHIP

namespace UE::Mass::Test::ProcessingScopeGuard
{
//-----------------------------------------------------------------------------
// Verifies that while FMassEntityManager::IsProcessing() == true (i.e. processors
// are mid-tick) every synchronous entity-mutation API:
//   - logs the "Synchronous API function ... called during mass processing" diag
//     (through testableCheckf / CHECK_SYNC_API[_RETURN]),
//   - returns a no-op value (invalid handle / dummy creation context),
//   - leaves entity state unchanged.
//
// Also documents the inverse contract: GetOrMakeCreationContext and
// GetOrMakeObserversLock are intentionally NOT guarded - they must remain
// callable mid-processing so external users can coordinate with Mass.
//-----------------------------------------------------------------------------
struct FSyncAPIsRefusedDuringProcessing : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		// Pre-create / pre-reserve everything we want to call destructive APIs on
		// before we open the processing scope. ReserveEntity itself doesn't
		// participate in the sync-API guard, but the more disciplined creation
		// helpers do, so we do that work up front.
		TArray<FMassEntityHandle> PreCreatedInts;
		EntityManager->BatchCreateEntities(IntsArchetype, 2, PreCreatedInts);
		AITEST_EQUAL(TEXT("Pre-scope batch create produced the expected entity count"), PreCreatedInts.Num(), 2);

		const FMassEntityHandle PreCreatedSingle = EntityManager->CreateEntity(FloatsArchetype);
		AITEST_TRUE(TEXT("Pre-scope single create yielded a valid handle"), PreCreatedSingle.IsValid());

		const FMassEntityHandle ReservedForBuildArchetype = EntityManager->ReserveEntity();
		const FMassEntityHandle ReservedForBuildFragments = EntityManager->ReserveEntity();
		const FMassEntityHandle ReservedForBatchCreate = EntityManager->ReserveEntity();

		{
			// Emulate "a processor is currently ticking" by holding a FScopedProcessing.
			// Identical to what FMassExecutor wraps around processor Execute() calls.
			FMassEntityManager::FScopedProcessing ProcessingScope = EntityManager->NewProcessingScope();
			AITEST_TRUE(TEXT("Manager reports IsProcessing while a processing scope is alive"), EntityManager->IsProcessing());

			// Non-guarded helpers must keep working during processing.
			// The Creation Context and Observers Lock helpers are explicitly *not*
			// gated by CHECK_SYNC_API so that processor code can still suspend
			// observer notifications mid-tick. Prove that here so the contract is
			// pinned by the test.
			{
				const TSharedRef<FMassEntityManager::FEntityCreationContext> CtxDuringProcessing
					= EntityManager->GetOrMakeCreationContext();
				AITEST_TRUE(TEXT("GetOrMakeCreationContext returns a usable context while IsProcessing")
					, CtxDuringProcessing->DebugAreEntityCollectionsUpToDate());
			}
			{
				const TSharedRef<FMassObserverManager::FObserverLock> ObserverLock
					= EntityManager->GetOrMakeObserversLock();
				AITEST_TRUE(TEXT("Observer manager reports IsLocked() after GetOrMakeObserversLock during processing")
					, EntityManager->GetObserverManager().IsLocked());
			}

			// Guarded mutation APIs must refuse to run.
			// Every call below funnels through CHECK_SYNC_API / CHECK_SYNC_API_RETURN
			// which both log the same "Synchronous API function ..." string. We open
			// one ensure scope that expects that string the right number of times.
			{
				constexpr int32 ExpectedSyncErrorCount = 8;
				MASS_SCOPED_ENSURE_TEST(TEXT("Synchronous API function"), ExpectedSyncErrorCount);

				// 1. CreateEntity(archetype) -> invalid handle, no entity added.
				const FMassEntityHandle CreatedFromArchetype = EntityManager->CreateEntity(IntsArchetype);
				AITEST_FALSE(TEXT("CreateEntity(archetype) must not produce a valid handle during processing")
					, CreatedFromArchetype.IsValid());

				// 2. CreateEntity(fragments) -> invalid handle.
				const FMassEntityHandle CreatedFromFragments = EntityManager->CreateEntity(MakeArrayView(&InstanceInt, 1));
				AITEST_FALSE(TEXT("CreateEntity(fragments) must not produce a valid handle during processing")
					, CreatedFromFragments.IsValid());

				// 3. BatchCreateEntities -> empty output array, dummy creation context.
				TArray<FMassEntityHandle> AttemptedBatch;
				const TSharedRef<FMassEntityManager::FEntityCreationContext> BatchCtx
					= EntityManager->BatchCreateEntities(IntsArchetype, 4, AttemptedBatch);
				AITEST_EQUAL(TEXT("BatchCreateEntities must not append entities during processing")
					, AttemptedBatch.Num(), 0);

				// 4. BatchCreateReservedEntities -> dummy creation context, reservation unchanged.
				const TArray<FMassEntityHandle> ReservedView{ ReservedForBatchCreate };
				const TSharedRef<FMassEntityManager::FEntityCreationContext> BatchReservedCtx
					= EntityManager->BatchCreateReservedEntities(IntsArchetype, ReservedView);
				AITEST_FALSE(TEXT("BatchCreateReservedEntities must not build the reserved entity during processing")
					, EntityManager->IsEntityBuilt(ReservedForBatchCreate));

				// 5. BuildEntity(archetype) -> void return; reservation must remain a reservation.
				EntityManager->BuildEntity(ReservedForBuildArchetype, FloatsArchetype);
				AITEST_FALSE(TEXT("BuildEntity(archetype) must not build the reserved entity during processing")
					, EntityManager->IsEntityBuilt(ReservedForBuildArchetype));

				// 6. BuildEntity(fragments) -> same expectation.
				EntityManager->BuildEntity(ReservedForBuildFragments, MakeArrayView(&InstanceInt, 1));
				AITEST_FALSE(TEXT("BuildEntity(fragments) must not build the reserved entity during processing")
					, EntityManager->IsEntityBuilt(ReservedForBuildFragments));

				// 7. DestroyEntity -> pre-existing entity must survive the call.
				EntityManager->DestroyEntity(PreCreatedSingle);
				AITEST_TRUE(TEXT("DestroyEntity must not destroy a pre-existing entity during processing")
					, EntityManager->IsEntityValid(PreCreatedSingle));

				// 8. BatchDestroyEntities -> same expectation across a list.
				EntityManager->BatchDestroyEntities(PreCreatedInts);
				AITEST_TRUE(TEXT("BatchDestroyEntities must not destroy the first entity during processing")
					, EntityManager->IsEntityValid(PreCreatedInts[0]));
				AITEST_TRUE(TEXT("BatchDestroyEntities must not destroy the second entity during processing")
					, EntityManager->IsEntityValid(PreCreatedInts[1]));
			}
		}

		// After leaving the processing scope, the same APIs must succeed.
		AITEST_FALSE(TEXT("IsProcessing returns to false once the processing scope is released")
			, EntityManager->IsProcessing());

		EntityManager->DestroyEntity(PreCreatedSingle);
		AITEST_FALSE(TEXT("DestroyEntity outside the processing scope actually removes the entity")
			, EntityManager->IsEntityValid(PreCreatedSingle));

		EntityManager->BatchDestroyEntities(PreCreatedInts);
		AITEST_FALSE(TEXT("BatchDestroyEntities outside the processing scope removes the first entity")
			, EntityManager->IsEntityValid(PreCreatedInts[0]));
		AITEST_FALSE(TEXT("BatchDestroyEntities outside the processing scope removes the second entity")
			, EntityManager->IsEntityValid(PreCreatedInts[1]));

		// Release the reservations that never got promoted to "built" so teardown
		// doesn't trip the storage's leak diagnostics.
		EntityManager->ReleaseReservedEntity(ReservedForBuildArchetype);
		EntityManager->ReleaseReservedEntity(ReservedForBuildFragments);
		EntityManager->ReleaseReservedEntity(ReservedForBatchCreate);

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FSyncAPIsRefusedDuringProcessing, "System.Mass.ProcessingScope.SyncAPIsRefused");

//-----------------------------------------------------------------------------
// Verifies that TriggerParallelTasks opens the processing window synchronously
// on the calling thread: IsProcessing() must read true from the moment the call
// returns until the whole async pipeline (including the trailing command flush)
// has completed. The assertion at dispatch time is deterministic, not a race.
//-----------------------------------------------------------------------------
struct FProcessingWindowSpansAsyncDispatch : FEntityTestBase
{
	UMassCompositeProcessor* CompositeProcessor = nullptr;
	FGraphEventRef FinishEvent;
	bool bProcessingAtDispatchTime = false;

	virtual bool Update() override
	{
		if (CompositeProcessor == nullptr)
		{
			TArray<FMassEntityHandle> Entities;
			EntityManager->BatchCreateEntities(IntsArchetype, 100, Entities);

			UMassTestProcessorBase* Proc = NewTestProcessor<UMassTestProcessor_A>(EntityManager);
			Proc->EntityQuery.AddRequirement<FTestFragment_Int>(EMassFragmentAccess::ReadWrite);
			Proc->ForEachEntityChunkExecutionFunction = [](FMassExecutionContext& Context) {};

			CompositeProcessor = NewObject<UMassCompositeProcessor>();
			CompositeProcessor->SetGroupName(TEXT("Test"));
			UMassProcessor* ProcPtr = Proc;
			CompositeProcessor->SetProcessors(MakeArrayView(&ProcPtr, 1));

			FMassProcessingContext Context(*EntityManager);
			FinishEvent = UE::Mass::Executor::TriggerParallelTasks(*CompositeProcessor, MoveTemp(Context), []() {});

			bProcessingAtDispatchTime = EntityManager->IsProcessing();
		}

		return FinishEvent->IsComplete();
	}

	virtual void VerifyLatentResults() override
	{
		AITEST_TRUE_LATENT(TEXT("IsProcessing reads true immediately after TriggerParallelTasks returns"), bProcessingAtDispatchTime);
		AITEST_FALSE_LATENT(TEXT("IsProcessing returns to false once the parallel pipeline has completed"), EntityManager->IsProcessing());
	}
};
IMPLEMENT_AI_LATENT_TEST(FProcessingWindowSpansAsyncDispatch, "System.Mass.ProcessingScope.WindowSpansAsyncDispatch");

// Spins (with a generous timeout) until the worker signals the flag, so the launched task cannot get retracted onto
// the waiting thread the way an immediate Wait() call would allow - retraction would defeat off-thread test scenarios.
// A scheduling failure surfaces as a test failure instead of a hang.
inline bool WaitForWorkerFlag(const std::atomic<bool>& bFlag, const double TimeoutSeconds = 30.)
{
	const double StartTime = FPlatformTime::Seconds();
	while (!bFlag)
	{
		if (FPlatformTime::Seconds() - StartTime > TimeoutSeconds)
		{
			return false;
		}
		FPlatformProcess::Sleep(0.001f);
	}
	return true;
}

//-----------------------------------------------------------------------------
// Verifies the game-thread pinning of processing window opens: constructing the
// first processing scope of a window from a worker thread trips the detector,
// while an off-thread scope nested inside a game-thread-held window is silent
// (the expected-occurrence count of 1 covers both halves).
//-----------------------------------------------------------------------------
struct FOffThreadWindowOpenIsDetected : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		if (FPlatformProcess::SupportsMultithreading() == false)
		{
			// The off-thread scenarios below need worker threads: without them UE::Tasks::Launch never runs
			// the task until Wait() retracts it onto this thread, defeating the point of the test.
			return true;
		}

		{
			MASS_SCOPED_ENSURE_TEST(TEXT("Opening the first Mass processing scope of a window"), 1);

			// Signals the worker body ran (the scope itself closes at lambda end, after the write);
			// the Wait() below is what guarantees the scope has closed.
			std::atomic<bool> bScopeOpened = false;
			std::atomic<bool> bRanOnGameThread = true;
			UE::Tasks::FTask WorkerTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, &bScopeOpened, &bRanOnGameThread]()
				{
					bRanOnGameThread = IsInGameThread();
					FMassEntityManager::FScopedProcessing ProcessingScope = EntityManager->NewProcessingScope();
					bScopeOpened = true;
				});
			const bool bWorkerFinished = WaitForWorkerFlag(bScopeOpened);
			WorkerTask.Wait();
			AITEST_TRUE(TEXT("The worker task is expected to finish within the wait budget"), bWorkerFinished);
			AITEST_FALSE(TEXT("The worker body is expected to run off the game thread"), bRanOnGameThread.load());
		}

		{
			FMassEntityManager::FScopedProcessing WindowScope = EntityManager->NewProcessingScope();

			std::atomic<bool> bScopeOpened = false;
			UE::Tasks::FTask WorkerTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, &bScopeOpened]()
				{
					FMassEntityManager::FScopedProcessing NestedScope = EntityManager->NewProcessingScope();
					bScopeOpened = true;
				});
			const bool bWorkerFinished = WaitForWorkerFlag(bScopeOpened);
			WorkerTask.Wait();
			AITEST_TRUE(TEXT("The nested-scope worker task is expected to finish within the wait budget"), bWorkerFinished);
		}

		AITEST_FALSE(TEXT("IsProcessing settles back to false after both windows close"), EntityManager->IsProcessing());
		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FOffThreadWindowOpenIsDetected, "System.Mass.ProcessingScope.OffThreadWindowOpenDetected");

//-----------------------------------------------------------------------------
// Verifies the RequiresDeferredCommands decision matrix: false on the game
// thread when no processing is in flight, true on the game thread while a
// processing scope is held, and true from any other thread regardless of the
// processing state.
//-----------------------------------------------------------------------------
struct FRequiresDeferredCommandsMatrix : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_FALSE(TEXT("Direct mutation is allowed on the game thread when no processing is in flight")
			, EntityManager->RequiresDeferredCommands());

		{
			FMassEntityManager::FScopedProcessing ProcessingScope = EntityManager->NewProcessingScope();
			AITEST_TRUE(TEXT("Commands must be deferred on the game thread while processing is in flight")
				, EntityManager->RequiresDeferredCommands());
		}

		if (FPlatformProcess::SupportsMultithreading() == false)
		{
			// The off-thread part of the matrix needs worker threads: without them UE::Tasks::Launch never runs
			// the task until Wait() retracts it onto this thread, and the query would report the game thread.
			return true;
		}

		std::atomic<bool> bDone = false;
		std::atomic<bool> bWorkerRequiresDeferred = false;
		UE::Tasks::FTask WorkerTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, &bDone, &bWorkerRequiresDeferred]()
			{
				bWorkerRequiresDeferred = EntityManager->RequiresDeferredCommands();
				bDone = true;
			});
		const bool bWorkerFinished = WaitForWorkerFlag(bDone);
		WorkerTask.Wait();
		AITEST_TRUE(TEXT("The worker task is expected to finish within the wait budget"), bWorkerFinished);
		AITEST_TRUE(TEXT("Commands must always be deferred off the game thread"), bWorkerRequiresDeferred.load());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FRequiresDeferredCommandsMatrix, "System.Mass.ProcessingScope.RequiresDeferredCommandsMatrix");

//-----------------------------------------------------------------------------
// Verifies that the command-flush window is observable via IsFlushingCommands
// and that synchronous mutation from within command execution is sanctioned
// (RequiresDeferredCommands returns false there - command lambdas run on the
// game thread during the flush).
//-----------------------------------------------------------------------------
struct FFlushWindowIsObservable : FEntityTestBase
{
	virtual bool InstantTest() override
	{
		AITEST_FALSE(TEXT("IsFlushingCommands reads false at rest"), EntityManager->IsFlushingCommands());

		bool bFlushingDuringCommand = false;
		bool bRequiresDeferredDuringCommand = true;
		EntityManager->Defer().PushCommand<FMassDeferredCreateCommand>(
			[&bFlushingDuringCommand, &bRequiresDeferredDuringCommand](FMassEntityManager& CallbackEntityManager)
			{
				bFlushingDuringCommand = CallbackEntityManager.IsFlushingCommands();
				bRequiresDeferredDuringCommand = CallbackEntityManager.RequiresDeferredCommands();
			});
		EntityManager->FlushCommands();

		AITEST_TRUE(TEXT("IsFlushingCommands reads true while commands are being executed"), bFlushingDuringCommand);
		AITEST_FALSE(TEXT("Synchronous mutation from within command execution is sanctioned"), bRequiresDeferredDuringCommand);
		AITEST_FALSE(TEXT("IsFlushingCommands returns to false after the flush completes"), EntityManager->IsFlushingCommands());

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FFlushWindowIsObservable, "System.Mass.ProcessingScope.FlushWindowObservable");

} // namespace UE::Mass::Test::ProcessingScopeGuard

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE
