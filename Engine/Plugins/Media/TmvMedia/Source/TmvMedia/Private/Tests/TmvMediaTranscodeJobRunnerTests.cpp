// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"
#include "TmvMediaTestFrameProducer.h"
#include "Transcoder/ITmvMediaTranscodeJobManager.h"
#include "Transcoder/ITmvMediaTranscodeJobRunner.h"
#include "Transcoder/TmvMediaFrameConverter.h"
#include "Transcoder/TmvMediaFrameProducer.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeJobRunner.h"
#include "Transcoder/TmvMediaTranscodeStage.h"
#include "UObject/UObjectGlobals.h"

namespace UE::TmvMedia::Tests
{
	/**
	 * UTmvMediaTranscodeJob's constructor (and SetId) call SafeRegisterTranscodeJob, which means
	 * any NewObject<UTmvMediaTranscodeJob> shows up in the editor's Transcoder Job Monitor until
	 * GC reclaims it. Pull test jobs out of the global registry immediately so they remain
	 * invisible to production UI.
	 */
	static void DetachJobFromGlobalManager(UTmvMediaTranscodeJob* InJob)
	{
		ITmvMediaTranscodeJobManager::SafeUnregisterTranscodeJob(InJob);
	}

	/**
	 * Build a job with a single base FrameProducer stage. The default stage Start/RequestStop
	 * complete synchronously, so the job is fully drivable from the test without any real
	 * media: Start() returns true, the stage idles in Started, and a manual SetStageStatus
	 * lets the test signal completion when it wants Tick to discard the job.
	 */
	static UTmvMediaTranscodeJob* MakeRunnableJob(const TCHAR* InName = TEXT("Runner.Test.Job"))
	{
		UTmvMediaTranscodeJob* Job = NewObject<UTmvMediaTranscodeJob>();
		Job->JobName = InName;
		Job->SetId(FGuid::NewGuid());
		DetachJobFromGlobalManager(Job);
		UTmvMediaFrameProducer* Producer = NewObject<UTmvMediaFrameProducer>(Job);
		Job->AddStage(Producer);
		return Job;
	}

	/**
	 * Build a job with no FrameProducer stage. UTmvMediaTranscodeJob::Start returns false
	 * synchronously in that case, which is exactly the sync-fail path the runner has to handle.
	 */
	static UTmvMediaTranscodeJob* MakeUnstartableJob(const TCHAR* InName = TEXT("Runner.Test.UnstartableJob"))
	{
		UTmvMediaTranscodeJob* Job = NewObject<UTmvMediaTranscodeJob>();
		Job->JobName = InName;
		Job->SetId(FGuid::NewGuid());
		DetachJobFromGlobalManager(Job);
		return Job;
	}

	/** Build a job whose producer can simulate frames in flight, so that a stop request leaves it stopping. */
	static UTmvMediaTranscodeJob* MakeJobWithTestProducer(const TCHAR* InName, UTmvMediaTestFrameProducer*& OutProducer)
	{
		UTmvMediaTranscodeJob* Job = NewObject<UTmvMediaTranscodeJob>();
		Job->JobName = InName;
		Job->SetId(FGuid::NewGuid());
		DetachJobFromGlobalManager(Job);
		OutProducer = NewObject<UTmvMediaTestFrameProducer>(Job);
		Job->AddStage(OutProducer);
		return Job;
	}
} // namespace UE::TmvMedia::Tests

// ---------------------------------------------------------------------------
// Test fixture
//
// Each test gets a fresh FTmvMediaTranscodeJobRunner instance. The runner is a
// FTickableGameObject, so the engine will tick it between latent commands; tests
// that want explicit control call Runner->Tick() directly. The shared delegate
// counters reset automatically between TEST_METHOD invocations.
// ---------------------------------------------------------------------------

TEST_CLASS(FTmvMediaTranscodeJobRunnerTests, "System.Plugins.TmvMedia.TranscodeJobRunner")
{
	TUniquePtr<FTmvMediaTranscodeJobRunner> Runner;
	int32 OnJobStartedCount = 0;
	int32 OnJobFinishedCount = 0;
	int32 OnAllJobsFinishedCount = 0;

	BEFORE_EACH()
	{
		Runner = MakeUnique<FTmvMediaTranscodeJobRunner>();
		Runner->GetOnJobStarted().AddLambda([this](UTmvMediaTranscodeJob*) { ++OnJobStartedCount; });
		Runner->GetOnJobFinished().AddLambda([this](UTmvMediaTranscodeJob*) { ++OnJobFinishedCount; });
		Runner->GetOnAllJobsFinished().AddLambda([this]() { ++OnAllJobsFinishedCount; });
	}

	AFTER_EACH()
	{
		// Destructor runs CancelAll; broadcasts go to the lambdas above, which die with the runner.
		Runner.Reset();
	}

	// -----------------------------------------------------------------------
	// EnqueueJob
	// -----------------------------------------------------------------------

	TEST_METHOD(EnqueueJob_AutoStartsWhenIdle)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Job = MakeRunnableJob();

		Runner->EnqueueJob(Job);

		ASSERT_THAT(IsTrue(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(Job->GetId())));
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));
		ASSERT_THAT(AreEqual(0, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(0, OnAllJobsFinishedCount));
	}

	TEST_METHOD(EnqueueMultipleJobs_StartsFirstAndQueuesRest)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* JobA = MakeRunnableJob(TEXT("A"));
		UTmvMediaTranscodeJob* JobB = MakeRunnableJob(TEXT("B"));
		UTmvMediaTranscodeJob* JobC = MakeRunnableJob(TEXT("C"));

		Runner->EnqueueJob(JobA);
		Runner->EnqueueJob(JobB);
		Runner->EnqueueJob(JobC);

		// Only one OnJobStarted broadcast — pending jobs do not start until the active job completes.
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(JobA->GetId())));
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(JobB->GetId())));
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(JobC->GetId())));
	}

	TEST_METHOD(EnqueueJob_NullIsNoOp)
	{
		Runner->EnqueueJob(nullptr);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(0, OnJobStartedCount));
		ASSERT_THAT(AreEqual(0, OnJobFinishedCount));
	}

	// -----------------------------------------------------------------------
	// CancelAll
	// -----------------------------------------------------------------------

	TEST_METHOD(CancelAll_DrainsActiveAndPendingJobs)
	{
		using namespace UE::TmvMedia::Tests;
		Runner->EnqueueJob(MakeRunnableJob(TEXT("Active")));
		Runner->EnqueueJob(MakeRunnableJob(TEXT("PendingA")));
		Runner->EnqueueJob(MakeRunnableJob(TEXT("PendingB")));
		ASSERT_THAT(IsTrue(Runner->HasActiveOrPendingJobs()));

		Runner->CancelAll();

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		// Active + 2 pending → 3 OnJobFinished broadcasts.
		ASSERT_THAT(AreEqual(3, OnJobFinishedCount));
		// CancelAll does not broadcast OnAllJobsFinished — that delegate fires only from Tick().
		ASSERT_THAT(AreEqual(0, OnAllJobsFinishedCount));
	}

	TEST_METHOD(CancelAll_ActiveJobWithFramesInFlightFinishesOnceTheyAreDone)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Active = MakeJobWithTestProducer(TEXT("Runner.Test.Draining"), Producer);
		UTmvMediaTranscodeJob* Pending = MakeRunnableJob(TEXT("Pending"));
		Runner->EnqueueJob(Active);
		Runner->EnqueueJob(Pending);
		Producer->bFramesInFlight = true;

		Runner->CancelAll();

		// The pending job is finished at once; the active one stays, stopping, and the pending one never starts.
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(IsFalse(Runner->IsJobActiveOrPending(Pending->GetId())));
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(Active->GetId())));

		Producer->bFramesInFlight = false;
		Runner->Tick(0.0f);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));
		ASSERT_THAT(AreEqual(2, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
	}

	// -----------------------------------------------------------------------
	// CancelJob (by FGuid)
	// -----------------------------------------------------------------------

	TEST_METHOD(CancelJob_RemovesPendingJobByIdAndLeavesActiveRunning)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Active = MakeRunnableJob(TEXT("Active"));
		UTmvMediaTranscodeJob* Pending = MakeRunnableJob(TEXT("Pending"));
		Runner->EnqueueJob(Active);
		Runner->EnqueueJob(Pending);
		const FGuid PendingId = Pending->GetId();
		const FGuid ActiveId = Active->GetId();

		Runner->CancelJob(PendingId);

		ASSERT_THAT(IsFalse(Runner->IsJobActiveOrPending(PendingId)));
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(ActiveId)));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(0, OnAllJobsFinishedCount));
	}

	TEST_METHOD(CancelJob_StopsActiveJobByIdAndDiscardsSynchronously)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Job = MakeRunnableJob();
		Runner->EnqueueJob(Job);

		Runner->CancelJob(Job->GetId());

		// A job with nothing in flight stops at once, so it is finalized and OnJobFinished broadcast
		// synchronously: IsJobActiveOrPending returns false on return without needing a follow-up Tick().
		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
	}

	TEST_METHOD(CancelJob_ActiveJobAdvancesToNextPending)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Active = MakeRunnableJob(TEXT("Active"));
		UTmvMediaTranscodeJob* Pending = MakeRunnableJob(TEXT("Pending"));
		Runner->EnqueueJob(Active);
		Runner->EnqueueJob(Pending);
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));

		Runner->CancelJob(Active->GetId());

		// After finalizing the cancelled active job synchronously, the runner promotes the
		// next pending entry — otherwise it would stall (IsTickable gates on CurrentJob.IsValid()).
		ASSERT_THAT(IsFalse(Runner->IsJobActiveOrPending(Active->GetId())));
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(Pending->GetId())));
		ASSERT_THAT(AreEqual(2, OnJobStartedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(0, OnAllJobsFinishedCount));
	}

	TEST_METHOD(CancelJob_ActiveJobWithFramesInFlightFinishesOnceTheyAreDone)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Job = MakeJobWithTestProducer(TEXT("Runner.Test.FramesInFlight"), Producer);
		UTmvMediaFrameConverter* Converter = NewObject<UTmvMediaFrameConverter>(Job);
		Job->AddStage(Converter);
		const FGuid JobId = Job->GetId();
		const TWeakObjectPtr<UTmvMediaTranscodeJob> WeakJob(Job);

		Runner->EnqueueJob(Job);
		Producer->bFramesInFlight = true;
		Runner->CancelJob(JobId);

		// The job stays active, stopping, until the frames in flight are done: it isn't finished yet, the stage after the
		// producer keeps running, and the job stays alive through a garbage collection.
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(JobId)));
		ASSERT_THAT(IsTrue(Job->JobStatus.load() == ETmvMediaTranscodeJobStatus::Stopping));
		ASSERT_THAT(AreEqual(0, OnJobFinishedCount));
		ASSERT_THAT(IsTrue(Producer->GetStageStatus() == ETmvMediaTranscodeStageStatus::Stopping));
		ASSERT_THAT(IsTrue(Converter->GetStageStatus() != ETmvMediaTranscodeStageStatus::Stopped));
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		ASSERT_THAT(IsTrue(WeakJob.IsValid()));

		// Cancelling it again changes nothing.
		Runner->CancelJob(JobId);
		ASSERT_THAT(AreEqual(0, OnJobFinishedCount));

		Producer->bFramesInFlight = false;
		Runner->Tick(0.0f);

		ASSERT_THAT(IsTrue(Converter->GetStageStatus() == ETmvMediaTranscodeStageStatus::Stopped));
		ASSERT_THAT(IsTrue(Job->IsCompleted()));
		ASSERT_THAT(IsFalse(Runner->IsJobActiveOrPending(JobId)));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
		ASSERT_THAT(IsFalse(Runner->IsTickable()));
	}

	TEST_METHOD(CancelJob_StartsTheNextJobOnceTheCancelledOneStops)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Active = MakeJobWithTestProducer(TEXT("Runner.Test.Draining"), Producer);
		UTmvMediaTranscodeJob* Next = MakeRunnableJob(TEXT("Next"));

		Runner->EnqueueJob(Active);
		Runner->EnqueueJob(Next);
		Producer->bFramesInFlight = true;
		Runner->CancelJob(Active->GetId());

		// The cancelled job may still hold the output the next one opens (a retry of the same item): the next one waits.
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(Next->GetId())));
		Runner->Tick(0.0f);
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));

		Producer->bFramesInFlight = false;
		Runner->Tick(0.0f);
		ASSERT_THAT(IsFalse(Runner->IsJobActiveOrPending(Active->GetId())));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(2, OnJobStartedCount));
		ASSERT_THAT(AreEqual(0, OnAllJobsFinishedCount));
	}

	TEST_METHOD(CancelJob_AllJobsFinishedOnceTheCancelledJobStops)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Active = MakeJobWithTestProducer(TEXT("Runner.Test.Draining"), Producer);
		UTmvMediaTranscodeJob* Pending = MakeRunnableJob(TEXT("Pending"));

		Runner->EnqueueJob(Active);
		Runner->EnqueueJob(Pending);
		Producer->bFramesInFlight = true;
		Runner->CancelJob(Active->GetId());
		Runner->CancelJob(Pending->GetId());

		// Nothing is queued, but the cancelled job is still finishing its frames: the runner isn't idle yet.
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(0, OnAllJobsFinishedCount));

		Producer->bFramesInFlight = false;
		Runner->Tick(0.0f);
		ASSERT_THAT(AreEqual(2, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
		Runner->Tick(0.0f);
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
	}

	TEST_METHOD(CancelAll_ListenerOfTheStopCancellingTheJobFinishesItOnce)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Job = MakeRunnableJob();
		const FGuid JobId = Job->GetId();
		Runner->EnqueueJob(Job);
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Job->GetOnTranscodeJobFinished().AddLambda([RunnerPtr, JobId](UTmvMediaTranscodeJob*) { RunnerPtr->CancelJob(JobId); });

		// The job stops at once, and its stop calls the listener, which finishes it from inside CancelAll.
		Runner->CancelAll();

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
	}

	TEST_METHOD(CancelAll_StartsAJobAListenerQueuedMeanwhile)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Active = MakeRunnableJob(TEXT("Active"));
		UTmvMediaTranscodeJob* Pending = MakeRunnableJob(TEXT("Pending"));
		UTmvMediaTranscodeJob* Retry = MakeRunnableJob(TEXT("Retry"));
		Runner->EnqueueJob(Active);
		Runner->EnqueueJob(Pending);
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Runner->GetOnJobFinished().AddLambda([RunnerPtr, Pending, Retry](UTmvMediaTranscodeJob* InJob)
		{
			if (InJob == Pending)
			{
				RunnerPtr->EnqueueJob(Retry);
			}
		});

		// Pending's listener queues Retry while Active is still running; Active then stops at once: Retry must start, not
		// wait behind a runner with no active job, which isn't ticked.
		Runner->CancelAll();

		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(Retry->GetId())));
		ASSERT_THAT(AreEqual(2, OnJobStartedCount));
		ASSERT_THAT(IsTrue(Runner->IsTickable()));
	}

	TEST_METHOD(Tick_ListenerOfTheStopCancellingTheJobFinishesItOnce)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Job = MakeRunnableJob();
		const FGuid JobId = Job->GetId();
		Runner->EnqueueJob(Job);
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Job->GetOnTranscodeJobFinished().AddLambda([RunnerPtr, JobId](UTmvMediaTranscodeJob*) { RunnerPtr->CancelJob(JobId); });

		// The job completes while it ticks, and its stop calls the listener, which finishes it from inside Tick.
		Job->GetStage<UTmvMediaFrameProducer>()->SetStageStatus(ETmvMediaTranscodeStageStatus::Stopped, Job);
		Runner->Tick(0.0f);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
	}

	TEST_METHOD(CancelAll_LeavesAReplacementAListenerStartedMeanwhile)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Active = MakeRunnableJob(TEXT("Active"));
		UTmvMediaTranscodeJob* Pending = MakeRunnableJob(TEXT("Pending"));
		UTmvMediaTranscodeJob* Retry = MakeRunnableJob(TEXT("Retry"));
		const FGuid ActiveId = Active->GetId();
		Runner->EnqueueJob(Active);
		Runner->EnqueueJob(Pending);
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Runner->GetOnJobFinished().AddLambda([RunnerPtr, Pending, Retry, ActiveId](UTmvMediaTranscodeJob* InJob)
		{
			if (InJob == Pending)
			{
				RunnerPtr->CancelJob(ActiveId);
				RunnerPtr->EnqueueJob(Retry);
			}
		});

		// Pending's listener cancels Active, which stops at once, and starts Retry: CancelAll cancels the jobs it was
		// called for, not Retry.
		Runner->CancelAll();

		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(Retry->GetId())));
		ASSERT_THAT(IsTrue(Retry->IsRunning()));
		ASSERT_THAT(AreEqual(2, OnJobStartedCount));
	}

	TEST_METHOD(CancelAll_AllJobsFinishedAfterEveryCancelledJobHasFinished)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Active = MakeRunnableJob(TEXT("Active"));
		UTmvMediaTranscodeJob* First = MakeRunnableJob(TEXT("First"));
		UTmvMediaTranscodeJob* Second = MakeRunnableJob(TEXT("Second"));
		const FGuid ActiveId = Active->GetId();
		Runner->EnqueueJob(Active);
		Runner->EnqueueJob(First);
		Runner->EnqueueJob(Second);
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Runner->GetOnJobFinished().AddLambda([RunnerPtr, First, ActiveId](UTmvMediaTranscodeJob* InJob)
		{
			if (InJob == First)
			{
				RunnerPtr->CancelJob(ActiveId);
			}
		});
		TSharedRef<int32> JobsFinishedAtAllJobsFinished = MakeShared<int32>(-1);
		Runner->GetOnAllJobsFinished().AddLambda([this, JobsFinishedAtAllJobsFinished]() { *JobsFinishedAtAllJobsFinished = OnJobFinishedCount; });

		// First's listener cancels Active, which stops at once, while CancelAll has yet to finish Second.
		Runner->CancelAll();

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(3, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
		ASSERT_THAT(AreEqual(3, *JobsFinishedAtAllJobsFinished));
	}

	TEST_METHOD(Tick_AllJobsFinishedOnceWhenAListenerCancelsTheJobItQueued)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Job = MakeRunnableJob(TEXT("Job"));
		UTmvMediaTranscodeJob* Retry = MakeRunnableJob(TEXT("Retry"));
		Runner->EnqueueJob(Job);
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Runner->GetOnJobFinished().AddLambda([RunnerPtr, Job, Retry](UTmvMediaTranscodeJob* InJob)
		{
			if (InJob == Job)
			{
				RunnerPtr->EnqueueJob(Retry);
				RunnerPtr->CancelJob(Retry->GetId());
			}
		});

		// Job completes; its listener queues Retry, which starts, and cancels it, which stops it at once.
		Job->GetStage<UTmvMediaFrameProducer>()->SetStageStatus(ETmvMediaTranscodeStageStatus::Stopped, Job);
		Runner->Tick(0.0f);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(2, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
	}

	TEST_METHOD(WaitForJobsToStop_ReturnsOnceTheCancelledJobHasStopped)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Job = MakeJobWithTestProducer(TEXT("Job"), Producer);
		Runner->EnqueueJob(Job);
		Producer->bFramesInFlight = true;
		Runner->CancelAll();
		ASSERT_THAT(IsTrue(Runner->HasActiveOrPendingJobs()));

		// The frames in flight are done: the next tick of the wait finishes the job.
		Producer->bFramesInFlight = false;
		ASSERT_THAT(IsTrue(Runner->WaitForJobsToStop(10.0)));

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
	}

	TEST_METHOD(WaitForJobsToStop_GivesUpOnAJobThatDoesNotStop)
	{
		using namespace UE::TmvMedia::Tests;
		this->Assert.ExpectError(TEXT("did not stop within"));
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Job = MakeJobWithTestProducer(TEXT("Job"), Producer);
		Runner->EnqueueJob(Job);
		Producer->bFramesInFlight = true;
		Runner->CancelAll();

		// A frame that never finishes, as one blocked on the file system: the wait returns at its deadline.
		const double StartTime = FPlatformTime::Seconds();
		ASSERT_THAT(IsFalse(Runner->WaitForJobsToStop(0.2)));
		ASSERT_THAT(IsTrue(FPlatformTime::Seconds() - StartTime < 5.0));
		ASSERT_THAT(IsTrue(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(0, OnJobFinishedCount));

		// Once its frames are done, the job still finishes normally.
		Producer->bFramesInFlight = false;
		Runner->Tick(0.0f);
		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
	}

	TEST_METHOD(OnPreStart_CancellingItsJobDoesNotStartIt)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Job = MakeRunnableJob();
		const FGuid JobId = Job->GetId();
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		FTmvMediaTranscodeJobRunOptions Options;
		Options.OnPreStart.BindLambda([RunnerPtr, JobId](UTmvMediaTranscodeJob*) { RunnerPtr->CancelJob(JobId); });

		Runner->EnqueueJob(Job, Options);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(IsFalse(Job->IsRunning()));
		ASSERT_THAT(IsTrue(Job->StopReason == ETmvMediaTranscodeJobStopReason::Cancelled));
		ASSERT_THAT(AreEqual(0, OnJobStartedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
	}

	TEST_METHOD(Start_ListenerCancellingTheJobStopsStartingItsStages)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Job = MakeJobWithTestProducer(TEXT("Job"), Producer);
		UTmvMediaFrameConverter* Converter = NewObject<UTmvMediaFrameConverter>(Job);
		Job->AddStage(Converter);
		const FGuid JobId = Job->GetId();
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		TSharedRef<bool> bProducerStarted = MakeShared<bool>(false);
		Job->GetOnTranscodeJobEvent().AddLambda([RunnerPtr, JobId, Converter, Producer, bProducerStarted](UTmvMediaTranscodeJob*, ETmvMediaTranscodeJobEvent InEvent, UTmvMediaTranscodeStage* InStage)
		{
			if (InEvent == ETmvMediaTranscodeJobEvent::StageStarted)
			{
				*bProducerStarted |= InStage == Producer;
				if (InStage == Converter)
				{
					RunnerPtr->CancelJob(JobId);
				}
			}
		});

		// The converter starts first and its listener cancels the job: the producer, started last, isn't started.
		Runner->EnqueueJob(Job);
		for (int32 Tick = 0; Tick < 10 && Runner->HasActiveOrPendingJobs(); ++Tick)
		{
			Runner->Tick(0.0f);
		}

		ASSERT_THAT(IsFalse(*bProducerStarted));
		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(0, OnJobStartedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
	}

	TEST_METHOD(Start_ListenerCancellingTheJobLeavesItActiveUntilItHasStopped)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Job = MakeJobWithTestProducer(TEXT("Job"), Producer);
		const FGuid JobId = Job->GetId();
		Producer->bFramesInFlight = true;
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Job->GetOnTranscodeJobEvent().AddLambda([RunnerPtr, JobId](UTmvMediaTranscodeJob*, ETmvMediaTranscodeJobEvent InEvent, UTmvMediaTranscodeStage*)
		{
			if (InEvent == ETmvMediaTranscodeJobEvent::StageStarted)
			{
				RunnerPtr->CancelJob(JobId);
			}
		});

		// The producer starting calls the listener, which cancels the job while it starts, with frames in flight.
		Runner->EnqueueJob(Job);
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(JobId)));
		ASSERT_THAT(AreEqual(0, OnJobFinishedCount));

		Producer->bFramesInFlight = false;
		Runner->Tick(0.0f);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(0, OnJobStartedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
	}

	TEST_METHOD(CancelJob_KeepsTheJobWhileAListenerOfItsStopFinishesItAndCollectsGarbage)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Job = MakeRunnableJob();
		const FGuid JobId = Job->GetId();
		Runner->EnqueueJob(Job);
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		const TWeakObjectPtr<UTmvMediaTranscodeJob> WeakJob = Job;
		TSharedRef<bool> bJobValidAfterGarbageCollection = MakeShared<bool>(false);
		Job->GetOnTranscodeJobFinished().AddLambda([RunnerPtr, JobId, WeakJob, bJobValidAfterGarbageCollection](UTmvMediaTranscodeJob*)
		{
			RunnerPtr->CancelJob(JobId);
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			*bJobValidAfterGarbageCollection = WeakJob.IsValid();
		});

		// The job stops at once; the listener of its stop finishes it, out of the runner, while the cancel is still on it.
		Runner->CancelJob(JobId);

		ASSERT_THAT(IsTrue(*bJobValidAfterGarbageCollection));
		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
	}

	TEST_METHOD(Tick_ListenerOfAStageStoppingCancellingTheJobFinishesItOnce)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTestFrameProducer* Producer = nullptr;
		UTmvMediaTranscodeJob* Job = MakeJobWithTestProducer(TEXT("Job"), Producer);
		const FGuid JobId = Job->GetId();
		Producer->bFramesInFlight = true;
		Runner->EnqueueJob(Job);
		Runner->CancelJob(JobId);
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(JobId)));

		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Job->GetOnTranscodeJobEvent().AddLambda([RunnerPtr, JobId](UTmvMediaTranscodeJob*, ETmvMediaTranscodeJobEvent InEvent, UTmvMediaTranscodeStage*)
		{
			if (InEvent == ETmvMediaTranscodeJobEvent::StageStopped)
			{
				RunnerPtr->CancelJob(JobId);
			}
		});
		TSharedRef<int32> JobStoppedCount = MakeShared<int32>(0);
		Job->GetOnTranscodeJobFinished().AddLambda([JobStoppedCount](UTmvMediaTranscodeJob*) { ++*JobStoppedCount; });

		// The producer stops while the job ticks, and the listener of its stop finishes the job from inside the job's tick.
		Producer->bFramesInFlight = false;
		Runner->Tick(0.0f);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, *JobStoppedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
	}

	TEST_METHOD(SyncStartFailure_ListenerOfTheStopCancellingTheJobFinishesItOnce)
	{
		using namespace UE::TmvMedia::Tests;
		this->Assert.ExpectError(TEXT("missing the Frame Producer stage"));
		UTmvMediaTranscodeJob* Job = MakeUnstartableJob();
		const FGuid JobId = Job->GetId();
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Job->GetOnTranscodeJobFinished().AddLambda([RunnerPtr, JobId](UTmvMediaTranscodeJob*) { RunnerPtr->CancelJob(JobId); });

		// The failed start stops the job, and its stop calls the listener, which finishes it from inside the start.
		Runner->EnqueueJob(Job);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(0, OnJobStartedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
	}

	TEST_METHOD(SyncStartFailure_KeepsAReplacementAListenerQueued)
	{
		using namespace UE::TmvMedia::Tests;
		this->Assert.ExpectError(TEXT("missing the Frame Producer stage"));
		this->Assert.ExpectError(TEXT("Skipping"));
		UTmvMediaTranscodeJob* Failing = MakeUnstartableJob();
		UTmvMediaTranscodeJob* Replacement = MakeRunnableJob(TEXT("Replacement"));
		FTmvMediaTranscodeJobRunner* RunnerPtr = Runner.Get();
		Runner->GetOnJobFinished().AddLambda([RunnerPtr, Failing, Replacement](UTmvMediaTranscodeJob* InJob)
		{
			if (InJob == Failing)
			{
				RunnerPtr->EnqueueJob(Replacement);
			}
		});

		// The listener of the failed job queues a replacement, which starts: the runner keeps it as its active job.
		Runner->EnqueueJob(Failing);

		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(Replacement->GetId())));
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));
		ASSERT_THAT(IsTrue(Runner->IsTickable()));
	}

	TEST_METHOD(CancelJob_UnknownIdIsNoOp)
	{
		using namespace UE::TmvMedia::Tests;
		Runner->EnqueueJob(MakeRunnableJob());

		Runner->CancelJob(FGuid::NewGuid()); // never enqueued

		ASSERT_THAT(IsTrue(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(0, OnJobFinishedCount));
	}

	// -----------------------------------------------------------------------
	// Tick / completion flow
	// -----------------------------------------------------------------------

	TEST_METHOD(Tick_CompletesJobAndBroadcastsOnAllJobsFinished)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* Job = MakeRunnableJob();
		Runner->EnqueueJob(Job);

		// Force the producer to Stopped; Tick will mirror it across all stages and complete the job.
		UTmvMediaFrameProducer* Producer = Job->GetStage<UTmvMediaFrameProducer>();
		ASSERT_THAT(IsNotNull(Producer));
		Producer->SetStageStatus(ETmvMediaTranscodeStageStatus::Stopped, Job);

		Runner->Tick(0.0f);

		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
	}

	TEST_METHOD(Tick_StartsNextPendingJobAfterCurrentCompletes)
	{
		using namespace UE::TmvMedia::Tests;
		UTmvMediaTranscodeJob* JobA = MakeRunnableJob(TEXT("A"));
		UTmvMediaTranscodeJob* JobB = MakeRunnableJob(TEXT("B"));
		Runner->EnqueueJob(JobA);
		Runner->EnqueueJob(JobB);
		ASSERT_THAT(AreEqual(1, OnJobStartedCount));

		// Complete A.
		JobA->GetStage<UTmvMediaFrameProducer>()->SetStageStatus(ETmvMediaTranscodeStageStatus::Stopped, JobA);
		Runner->Tick(0.0f);

		// B should be promoted to active. OnAllJobsFinished must NOT have fired because the queue is not empty.
		ASSERT_THAT(IsTrue(Runner->IsJobActiveOrPending(JobB->GetId())));
		ASSERT_THAT(IsFalse(Runner->IsJobActiveOrPending(JobA->GetId())));
		ASSERT_THAT(AreEqual(2, OnJobStartedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(0, OnAllJobsFinishedCount));
	}

	// -----------------------------------------------------------------------
	// Synchronous Start() failure
	// -----------------------------------------------------------------------

	TEST_METHOD(SyncStartFailure_BroadcastsOnJobFinishedButNotOnAllJobsFinished)
	{
		using namespace UE::TmvMedia::Tests;
		// Two error logs are expected for this path: the job's own "missing Frame Producer" error
		// from UTmvMediaTranscodeJob::Start, then the runner's "Skipping" follow-up.
		this->Assert.ExpectError(TEXT("missing the Frame Producer stage"));
		this->Assert.ExpectError(TEXT("Skipping"));

		Runner->EnqueueJob(MakeUnstartableJob());

		// The contract on GetOnAllJobsFinished states the delegate fires only from Tick(),
		// never from EnqueueJob draining the queue synchronously. The commandlet's exit
		// handler depends on that.
		ASSERT_THAT(IsFalse(Runner->HasActiveOrPendingJobs()));
		ASSERT_THAT(AreEqual(0, OnJobStartedCount));
		ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
		ASSERT_THAT(AreEqual(0, OnAllJobsFinishedCount));
	}

	// -----------------------------------------------------------------------
	// Timeout watchdog
	// -----------------------------------------------------------------------

	TEST_METHOD(Tick_EnforcesTimeoutByRequestingStopOnLongRunningJob)
	{
		using namespace UE::TmvMedia::Tests;
		// The watchdog emits two error logs: "exceeded timeout" when it fires, then
		// "aborted after timeout" once DiscardCurrentJob runs in the same Tick.
		this->Assert.ExpectError(TEXT("exceeded timeout"));
		this->Assert.ExpectError(TEXT("aborted after timeout"));

		UTmvMediaTranscodeJob* Job = MakeRunnableJob();
		FTmvMediaTranscodeJobRunOptions Options;
		Options.TimeoutSeconds = 0.05; // 50ms

		Runner->EnqueueJob(Job, Options);
		const FGuid JobId = Job->GetId();
		ASSERT_THAT(IsTrue(Runner->HasActiveOrPendingJobs()));

		// Poll Tick until the watchdog cancels the job. FApp::GetCurrentTime advances each frame,
		// so the timeout fires once (CurrentTime - CurrentJobStartTime) exceeds TimeoutSeconds.
		// Upper-bound the wait at 2s to keep the test responsive if the watchdog regresses.
		TestCommandBuilder
			.Until([this, JobId]()
				{
					Runner->Tick(0.0f);
					return !Runner->IsJobActiveOrPending(JobId);
				},
				FTimespan::FromSeconds(2.0))
			.Then([this]()
				{
					ASSERT_THAT(AreEqual(1, OnJobFinishedCount));
					ASSERT_THAT(AreEqual(1, OnAllJobsFinishedCount));
				});
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
