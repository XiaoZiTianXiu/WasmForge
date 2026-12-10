// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AITestsCommon.h"
#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/IConsoleManager.h"
#include "MassEntityManager.h"
#include "MassProcessingPhaseManager.h"
#include "MassEntityTestTypes.h"
#include "MassProcessingPhaseManager.h"
#include "Engine/World.h"

#define LOCTEXT_NAMESPACE "MassTest"


UE_DISABLE_OPTIMIZATION_SHIP

//----------------------------------------------------------------------//
// FProcessingPhasesTestBase
//----------------------------------------------------------------------//
FProcessingPhasesTestBase::FProcessingPhasesTestBase()
{
	bMakeWorldEntityManagersOwner = true;
}

bool FProcessingPhasesTestBase::SetUp()
{
	if (Super::SetUp())
	{
		PhaseManager = MakeShareable(new UE::Mass::Testing::FMassTestProcessingPhaseManager());

		FMassEntityManagerStorageInitParams InitializationParams;
#if WITH_MASS_CONCURRENT_RESERVE

		InitializationParams.Emplace<FMassEntityManager_InitParams_Concurrent>();
#else
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		InitializationParams.Emplace<FMassEntityManager_InitParams_SingleThreaded>();
PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif // WITH_MASS_CONCURRENT_RESERVE

		EntityManager->Initialize(InitializationParams);

		if (PopulatePhasesConfig())
		{
			TickIndex = -1;

			World = FAITestHelpers::GetWorld();
			check(World);

			PhaseManager->Initialize(*World, PhasesConfig);

			PhaseManager->Start(EntityManager);

			return true;
		}
	}

	return false;
}

bool FProcessingPhasesTestBase::Update() 
{
	if (CompletionEvent.IsValid())
	{
		CompletionEvent->Wait();
	}

	for (int PhaseIndex = 0; PhaseIndex < (int)EMassProcessingPhase::MAX; ++PhaseIndex)
	{
		const FGraphEventArray Prerequisites = { CompletionEvent };
		CompletionEvent = TGraphTask<UE::Mass::Testing::FMassTestPhaseTickTask>::CreateTask(&Prerequisites)
			.ConstructAndDispatchWhenReady(PhaseManager.ToSharedRef(), EMassProcessingPhase(PhaseIndex), DeltaTime);
	}

	++TickIndex;
	return false;
}

void FProcessingPhasesTestBase::TearDown()
{
	if (CompletionEvent.IsValid())
	{
		CompletionEvent->Wait();
	}

	PhaseManager->Stop();
	PhaseManager = nullptr;
	Super::TearDown();
}

void FProcessingPhasesTestBase::VerifyLatentResults()
{
	// we need to make sure all the phases are done before attempting to test results
	if (CompletionEvent.IsValid())
	{
		CompletionEvent->Wait();
	}
}


//----------------------------------------------------------------------//
// FMassProcessingPhasesTest
//----------------------------------------------------------------------//
namespace FMassProcessingPhasesTest
{

/** this test is here to make sure that the set up that other tests rely on actually works, i.e. the phases are getting ticked at all*/
struct FTestSetupTest : FProcessingPhasesTestBase
{
	using Super = FProcessingPhasesTestBase;

	virtual bool SetUp() override
	{
		if (Super::SetUp())
		{
			UMassTestStaticCounterProcessor::StaticCounter = -1;
			return true;
		}
		return false;
	}

	virtual bool PopulatePhasesConfig()
	{
		PhasesConfig[0].ProcessorCDOs.Add(GetMutableDefault<UMassTestStaticCounterProcessor>());
		return true;
	}

	virtual bool Update() override
	{
		Super::Update();
		return TickIndex >= 3;
	}

	virtual void VerifyLatentResults() override
	{
		Super::VerifyLatentResults();
		AITEST_EQUAL_LATENT("Expecting the UMassTestStaticCounterProcessor getting ticked as many times as the test ticked", UMassTestStaticCounterProcessor::StaticCounter, TickIndex);
	}
};
IMPLEMENT_AI_LATENT_TEST(FTestSetupTest, "System.Mass.ProcessingPhases.SetupTest");

/**
 * Consumers that need the game thread to themselves during processing dispatch their phases to the game thread's
 * local queue and pump only that queue, which relies on the dispatch thread surviving the trip through TriggerPhase.
 * This covers that: with phases on the local queue, a local-queue pump has to run them, and anything else already
 * waiting on that queue runs too.
 */
struct FLocalQueuePhaseDispatchTest : FProcessingPhasesTestBase
{
	using Super = FProcessingPhasesTestBase;

	bool bLocalQueueTaskRan = false;
	bool bProcessingQueueEnabled = false;

	virtual bool SetUp() override
	{
		if (Super::SetUp())
		{
			const IConsoleVariable* UseProcessingQueueCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mass.UseProcessingQueue"));
			bProcessingQueueEnabled = UseProcessingQueueCVar != nullptr && UseProcessingQueueCVar->GetBool();

			// Local-queue dispatch needs both this and mass.UseProcessingQueue. Without blocking, the queue's
			// cleanup task goes to the main queue, which this test never pumps, so the phases never complete.
			PhaseManager->SetBlockMainThreadDuringProcessing(true);
			return true;
		}
		return false;
	}

	virtual bool PopulatePhasesConfig() override
	{
		PhasesConfig[0].ProcessorCDOs.Add(GetMutableDefault<UMassTestStaticCounterProcessor>());
		return true;
	}

	virtual bool Update() override
	{
		if (bProcessingQueueEnabled == false)
		{
			AITEST_INFO(TEXT("Skipping: this test requires mass.UseProcessingQueue to be enabled."));
			return true;
		}

		// Queued ahead of the phase tasks, so pumping the local queue must run it.
		AsyncTask(ENamedThreads::GameThread_Local, [this]()
		{
			bLocalQueueTaskRan = true;
		});

		FGraphEventRef LocalQueueCompletionEvent;
		for (int PhaseIndex = 0; PhaseIndex < (int)EMassProcessingPhase::MAX; ++PhaseIndex)
		{
			const FGraphEventArray Prerequisites = { LocalQueueCompletionEvent };
			LocalQueueCompletionEvent = TGraphTask<UE::Mass::Testing::FMassTestPhaseTickTask>::CreateTask(&Prerequisites)
				.ConstructAndDispatchWhenReady(PhaseManager.ToSharedRef(), EMassProcessingPhase(PhaseIndex), DeltaTime, ENamedThreads::GameThread_Local);
		}

		if (LocalQueueCompletionEvent.IsValid())
		{
			FTaskGraphInterface::Get().ProcessUntilTasksComplete({ LocalQueueCompletionEvent }, ENamedThreads::GameThread_Local);
		}

		// The task above captures this fixture, so make sure it has run before returning rather than leaving it on
		// the shared queue.
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread_Local);

		return true;
	}

	virtual void VerifyLatentResults() override
	{
		if (bProcessingQueueEnabled == false)
		{
			AITEST_INFO(TEXT("Skipped: mass.UseProcessingQueue was disabled, so the local-queue path was never exercised."));
			return;
		}

		AITEST_TRUE_LATENT("Pumping the local queue should also run work already waiting on it", bLocalQueueTaskRan);
	}
};
IMPLEMENT_AI_LATENT_TEST(FLocalQueuePhaseDispatchTest, "System.Mass.ProcessingPhases.LocalQueueDispatch");

} // FMassProcessingPhasesTest

UE_ENABLE_OPTIMIZATION_SHIP

#undef LOCTEXT_NAMESPACE

