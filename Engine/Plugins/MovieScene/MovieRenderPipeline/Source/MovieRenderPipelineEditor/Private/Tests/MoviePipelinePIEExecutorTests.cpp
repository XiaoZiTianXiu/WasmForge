// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "HAL/PlatformTime.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MoviePipelinePIEExecutor.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineDataTypes.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Tests/AutomationCommon.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MovieRenderPipelineEditor::Private::Tests
{
namespace
{
constexpr double ExecutorTimeoutSeconds = 30.0;

struct FPIEExecutorEventLog
{
	TStrongObjectPtr<UMoviePipelineQueue> Queue;
	TStrongObjectPtr<UMoviePipelinePIEExecutor> Executor;
	TStrongObjectPtr<ULevelSequence> Sequence;
	UMoviePipelineExecutorJob* MissingMapJob = nullptr;
	UMoviePipelineExecutorJob* MissingSequenceJob = nullptr;

	/** When set, error listeners cancel the queue, the way a script reacting to a fatal error might. */
	bool bCancelOnError = false;

	int32 NumFatalErrors = 0;
	TArray<FMoviePipelineOutputData> FinishedJobs;
	TArray<TTuple<UMoviePipelineExecutorJob*, bool>> DeprecatedFinishedJobs;
	int32 NumExecutorFinished = 0;
	bool bExecutorSucceeded = true;
	bool bWasRenderingDuringJobCallbacks = true;
	bool bWasRenderingWhenExecutorFinished = true;
	double StartTimeSeconds = 0.0;
};

/** A queue of a job with a missing map followed by a job with a missing sequence, and an offscreen executor that records its events. */
TSharedRef<FPIEExecutorEventLog> CreateFailingQueueAndExecutor()
{
	TSharedRef<FPIEExecutorEventLog> EventLog = MakeShared<FPIEExecutorEventLog>();
	EventLog->Queue.Reset(NewObject<UMoviePipelineQueue>(GetTransientPackage()));

	// An in-memory sequence resolves without loading, so the map check is reached.
	EventLog->Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), ULevelSequence::StaticClass(), TEXT("PIEExecutorTestSequence"))));

	EventLog->MissingMapJob = EventLog->Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	EventLog->MissingMapJob->JobName = TEXT("MissingMap");
	EventLog->MissingMapJob->Sequence = FSoftObjectPath(EventLog->Sequence.Get());
	EventLog->MissingMapJob->Map = FSoftObjectPath(TEXT("/Game/DoesNotExist/PIEExecutorTestNoMap.PIEExecutorTestNoMap"));

	EventLog->MissingSequenceJob = EventLog->Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	EventLog->MissingSequenceJob->JobName = TEXT("MissingSequence");
	EventLog->MissingSequenceJob->Sequence = FSoftObjectPath(TEXT("/Game/DoesNotExist/PIEExecutorTestNoSequence.PIEExecutorTestNoSequence"));
	EventLog->MissingSequenceJob->Map = FSoftObjectPath(TEXT("/Game/DoesNotExist/PIEExecutorTestNoMap.PIEExecutorTestNoMap"));

	EventLog->Executor.Reset(NewObject<UMoviePipelinePIEExecutor>(GetTransientPackage()));
	EventLog->Executor->SetIsRenderingOffscreen(true);

	TWeakPtr<FPIEExecutorEventLog> WeakEventLog = EventLog;
	EventLog->Executor->OnExecutorErrored().AddLambda([WeakEventLog](UMoviePipelineExecutorBase*, UMoviePipeline*, bool bIsFatal, FText)
	{
		if (TSharedPtr<FPIEExecutorEventLog> PinnedEventLog = WeakEventLog.Pin())
		{
			PinnedEventLog->bWasRenderingDuringJobCallbacks &= PinnedEventLog->Executor->IsRendering();
			PinnedEventLog->NumFatalErrors += bIsFatal ? 1 : 0;
			if (PinnedEventLog->bCancelOnError)
			{
				PinnedEventLog->Executor->CancelAllJobs();
				PinnedEventLog->Executor->CancelCurrentJob();
			}
		}
	});
	EventLog->Executor->OnIndividualJobWorkFinished().AddLambda([WeakEventLog](FMoviePipelineOutputData InOutputData)
	{
		if (TSharedPtr<FPIEExecutorEventLog> PinnedEventLog = WeakEventLog.Pin())
		{
			PinnedEventLog->bWasRenderingDuringJobCallbacks &= PinnedEventLog->Executor->IsRendering();
			PinnedEventLog->FinishedJobs.Add(InOutputData);
		}
	});
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	EventLog->Executor->OnIndividualJobFinished().AddLambda([WeakEventLog](UMoviePipelineExecutorJob* InJob, bool bSuccess)
	{
		if (TSharedPtr<FPIEExecutorEventLog> PinnedEventLog = WeakEventLog.Pin())
		{
			PinnedEventLog->DeprecatedFinishedJobs.Emplace(InJob, bSuccess);
		}
	});
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	EventLog->Executor->OnExecutorFinished().AddLambda([WeakEventLog](UMoviePipelineExecutorBase*, bool bSuccess)
	{
		if (TSharedPtr<FPIEExecutorEventLog> PinnedEventLog = WeakEventLog.Pin())
		{
			++PinnedEventLog->NumExecutorFinished;
			PinnedEventLog->bExecutorSucceeded = bSuccess;
			PinnedEventLog->bWasRenderingWhenExecutorFinished = PinnedEventLog->Executor->IsRendering();
		}
	});

	return EventLog;
}

bool HasExecutorFinishedOrTimedOut(const FPIEExecutorEventLog& InEventLog)
{
	return InEventLog.NumExecutorFinished > 0 || FPlatformTime::Seconds() - InEventLog.StartTimeSeconds > ExecutorTimeoutSeconds;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPIEExecutorReportsJobsThatFailBeforePIETest, "VirtualProduction.MovieRenderPipeline.PIEExecutor.ReportsJobsThatFailBeforePIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPIEExecutorReportsJobsThatFailBeforePIETest::RunTest(const FString& Parameters)
{
	if (!TestFalse(TEXT("No play session is in progress before the test starts"), GEditor->IsPlaySessionInProgress()))
	{
		return false;
	}

	TSharedRef<FPIEExecutorEventLog> EventLog = CreateFailingQueueAndExecutor();

	// Each failure logs an error by design.
	AddExpectedError(TEXT("targets a map that doesn't exist"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("has an invalid/null sequence"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Failed to find object 'Object /Game/DoesNotExist/PIEExecutorTestNoSequence"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	EventLog->StartTimeSeconds = FPlatformTime::Seconds();
	EventLog->Executor->Execute(EventLog->Queue.Get());
	TestTrue(TEXT("The executor remains busy while job completion is deferred"), EventLog->Executor->IsRendering());

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, EventLog]()
	{
		if (!HasExecutorFinishedOrTimedOut(*EventLog))
		{
			TestTrue(TEXT("The executor remains busy between failed jobs"), EventLog->Executor->IsRendering());
			return false;
		}

		TestEqual(TEXT("The executor finishes exactly once"), EventLog->NumExecutorFinished, 1);
		TestTrue(TEXT("The executor is busy during error and job-finished callbacks"), EventLog->bWasRenderingDuringJobCallbacks);
		TestFalse(TEXT("The executor is idle when queue completion is reported"), EventLog->bWasRenderingWhenExecutorFinished);
		TestFalse(TEXT("The executor reports failure"), EventLog->bExecutorSucceeded);
		TestEqual(TEXT("Each failed job reports a fatal error"), EventLog->NumFatalErrors, 2);
		if (TestEqual(TEXT("Each failed job reports a job-finished event"), EventLog->FinishedJobs.Num(), 2))
		{
			TestTrue(TEXT("The first job-finished event is for the missing-map job"), EventLog->FinishedJobs[0].Job == EventLog->MissingMapJob);
			TestFalse(TEXT("The missing-map job reports failure"), EventLog->FinishedJobs[0].bSuccess);
			TestTrue(TEXT("The second job-finished event is for the missing-sequence job"), EventLog->FinishedJobs[1].Job == EventLog->MissingSequenceJob);
			TestFalse(TEXT("The missing-sequence job reports failure"), EventLog->FinishedJobs[1].bSuccess);
		}
		if (TestEqual(TEXT("The deprecated job-finished event fires for each job"), EventLog->DeprecatedFinishedJobs.Num(), EventLog->FinishedJobs.Num()))
		{
			for (int32 Index = 0; Index < EventLog->FinishedJobs.Num(); ++Index)
			{
				TestTrue(TEXT("The deprecated job-finished event reports the same job"), EventLog->DeprecatedFinishedJobs[Index].Get<0>() == EventLog->FinishedJobs[Index].Job);
				TestEqual(TEXT("The deprecated job-finished event reports the job's own result"), EventLog->DeprecatedFinishedJobs[Index].Get<1>(), EventLog->FinishedJobs[Index].bSuccess);
			}
		}
		TestFalse(TEXT("No play session is left in progress"), GEditor->IsPlaySessionInProgress());
		TestFalse(TEXT("The executor is no longer rendering"), EventLog->Executor->IsRendering());
		return true;
	}));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPIEExecutorCancelFromErrorListenerTest, "VirtualProduction.MovieRenderPipeline.PIEExecutor.CancelFromErrorListener",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPIEExecutorCancelFromErrorListenerTest::RunTest(const FString& Parameters)
{
	if (!TestFalse(TEXT("No play session is in progress before the test starts"), GEditor->IsPlaySessionInProgress()))
	{
		return false;
	}

	TSharedRef<FPIEExecutorEventLog> EventLog = CreateFailingQueueAndExecutor();
	EventLog->bCancelOnError = true;

	// Only the first job runs; canceling stops the queue before the missing-sequence job starts.
	AddExpectedError(TEXT("targets a map that doesn't exist"), EAutomationExpectedErrorFlags::Contains, 1);

	EventLog->StartTimeSeconds = FPlatformTime::Seconds();
	EventLog->Executor->Execute(EventLog->Queue.Get());
	TestTrue(TEXT("The executor remains busy while cancellation completion is deferred"), EventLog->Executor->IsRendering());

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, EventLog]()
	{
		if (!HasExecutorFinishedOrTimedOut(*EventLog))
		{
			return false;
		}

		TestEqual(TEXT("The executor finishes exactly once"), EventLog->NumExecutorFinished, 1);
		TestTrue(TEXT("The executor is busy during error and job-finished callbacks"), EventLog->bWasRenderingDuringJobCallbacks);
		TestFalse(TEXT("The executor is idle when queue completion is reported"), EventLog->bWasRenderingWhenExecutorFinished);
		TestFalse(TEXT("The executor reports failure"), EventLog->bExecutorSucceeded);
		TestEqual(TEXT("The job failure and the cancellation each report one error, without recursing"), EventLog->NumFatalErrors, 2);
		if (TestEqual(TEXT("Only the job that was running reports a job-finished event"), EventLog->FinishedJobs.Num(), 1))
		{
			TestTrue(TEXT("The job-finished event is for the missing-map job"), EventLog->FinishedJobs[0].Job == EventLog->MissingMapJob);
		}
		TestFalse(TEXT("No play session is left in progress"), GEditor->IsPlaySessionInProgress());
		return true;
	}));

	return true;
}
}

#endif // WITH_DEV_AUTOMATION_TESTS
