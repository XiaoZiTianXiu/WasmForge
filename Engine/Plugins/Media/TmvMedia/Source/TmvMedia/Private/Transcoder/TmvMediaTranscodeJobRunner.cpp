// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaTranscodeJobRunner.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "ITmvMediaModule.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Stats/Stats.h"
#include "TmvMediaLog.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeStage.h"

ITmvMediaTranscodeJobRunner* ITmvMediaTranscodeJobRunner::Get()
{
	if (const ITmvMediaModule* TmvModule = ITmvMediaModule::Get())
	{
		return TmvModule->GetTranscodeJobRunner();
	}
	return nullptr;
}

FTmvMediaTranscodeJobRunner::FTmvMediaTranscodeJobRunner()
{
	// Subscribed at runner construction so cleanup runs before module unload begins. The
	// dtor itself is too late: UnloadModulesAtShutdown unloads plugin modules
	// (encoder/muxer/demuxer/MediaPlayer) below TmvMedia first, so by the time we'd run
	// CancelAll from there the stage UObjects' vtables already point at freed code.
	EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddRaw(this, &FTmvMediaTranscodeJobRunner::OnEnginePreExit);
}

FTmvMediaTranscodeJobRunner::~FTmvMediaTranscodeJobRunner()
{
	FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
}

void FTmvMediaTranscodeJobRunner::OnEnginePreExit()
{
	// No job is queued from here on, by a listener of the cancel either.
	bEngineExiting = true;
	CancelAll();

	// The plugin modules unload and every UObject is purged after this, referenced or not: the cancelled job's last frames
	// must be done first. A frame waiting on the file system can't be interrupted, so the exit doesn't wait for it forever.
	constexpr double MaxExitWaitSeconds = 60.0;
	WaitForJobsToStop(MaxExitWaitSeconds);
}

bool FTmvMediaTranscodeJobRunner::WaitForJobsToStop(double InMaxWaitSeconds)
{
	constexpr double WarningIntervalSeconds = 10.0;
	const double StartTime = FPlatformTime::Seconds();
	double LastTime = StartTime;
	double NextWarningTime = StartTime + WarningIntervalSeconds;
	while (HasActiveOrPendingJobs())
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - StartTime >= InMaxWaitSeconds)
		{
			UE_LOGF(LogTmvMedia, Error, "Transcode Job \"%ls\" did not stop within %.1f s: no longer waiting for it.",
				CurrentJob.IsValid() ? *CurrentJob->JobName : TEXT(""), InMaxWaitSeconds);
			return false;
		}
		if (Now >= NextWarningTime)
		{
			UE_LOGF(LogTmvMedia, Warning, "Transcode Job Runner: waiting for the cancelled job to finish the frames in flight.");
			NextWarningTime = Now + WarningIntervalSeconds;
		}

		FPlatformProcess::Sleep(0.01f);
		const double TickTime = FPlatformTime::Seconds();
		Tick(static_cast<float>(TickTime - LastTime));
		LastTime = TickTime;
	}
	return true;
}

FTmvMediaTranscodeJobRunner::FCallScope::FCallScope(FTmvMediaTranscodeJobRunner& InRunner)
	: Runner(InRunner)
{
	++Runner.CallDepth;
}

FTmvMediaTranscodeJobRunner::FCallScope::~FCallScope()
{
	if (--Runner.CallDepth == 0 && Runner.bAllJobsFinishedPending)
	{
		Runner.bAllJobsFinishedPending = false;

		// A listener may have queued a job since.
		if (!Runner.HasActiveOrPendingJobs())
		{
			Runner.OnAllJobsFinishedDelegate.Broadcast();
		}
	}
}

void FTmvMediaTranscodeJobRunner::FinishCurrentJobIfStopped(double InCurrentTime)
{
	if (CurrentJob.IsValid() && CurrentJob->IsCompleted())
	{
		DiscardCurrentJob(InCurrentTime);

		// A listener of OnJobFinished may have queued a job, which then started already.
		if (!CurrentJob.IsValid() && !StartNextJob() && !HasActiveOrPendingJobs())
		{
			bAllJobsFinishedPending = true;
		}
	}
}

void FTmvMediaTranscodeJobRunner::EnqueueJob(UTmvMediaTranscodeJob* InJob, const FTmvMediaTranscodeJobRunOptions& InOptions)
{
	if (!InJob)
	{
		return;
	}

	FCallScope CallScope(*this);

	if (bEngineExiting)
	{
		UE_LOGF(LogTmvMedia, Warning, "Transcode Job \"%ls\" not queued: the engine is exiting.", *InJob->JobName);
		InJob->Discard(FApp::GetCurrentTime());
		return;
	}

	PendingJobs.Add(FQueuedJob{ TStrongObjectPtr<UTmvMediaTranscodeJob>(InJob), InOptions });

	if (!CurrentJob.IsValid())
	{
		StartNextJob();
	}
}

void FTmvMediaTranscodeJobRunner::CancelAll()
{
	FCallScope CallScope(*this);
	const double Now = FApp::GetCurrentTime();
	const TStrongObjectPtr<UTmvMediaTranscodeJob> ActiveJob = CurrentJob;

	// Pending jobs first, so that the active job stopping doesn't start one. Take ownership before broadcasting so
	// listeners see the runner already drained.
	TArray<FQueuedJob> Drained = MoveTemp(PendingJobs);
	for (const FQueuedJob& Pending : Drained)
	{
		if (Pending.Job.IsValid())
		{
			Pending.Job->Discard(Now);
			OnJobFinishedDelegate.Broadcast(Pending.Job.Get());
		}
	}

	// The active job stops asynchronously, as in CancelJob, and Tick finishes it. One that stopped at once is finished here,
	// unless a listener already has, and the jobs listeners queued meanwhile start as after any job.
	if (ActiveJob.IsValid() && CurrentJob.Get() == ActiveJob.Get())
	{
		ActiveJob->RequestStop(Now, ETmvMediaTranscodeJobStopReason::Cancelled);
		if (CurrentJob.Get() == ActiveJob.Get() && ActiveJob->IsCompleted())
		{
			DiscardCurrentJob(Now);
		}
	}
	if (!CurrentJob.IsValid())
	{
		StartNextJob();
	}
}

void FTmvMediaTranscodeJobRunner::CancelJob(const FGuid& InJobId)
{
	if (!InJobId.IsValid())
	{
		return;
	}

	FCallScope CallScope(*this);
	const double Now = FApp::GetCurrentTime();

	if (CurrentJob.IsValid() && CurrentJob->GetId() == InJobId)
	{
		// The job stops asynchronously: it stays the active job, stopping, until its stages have stopped, as the frames in
		// flight use it and its output. It is finished then, here if it stopped at once, else from Tick, and the next
		// pending job starts. Held: a listener of its stop can finish it, and then collect garbage.
		const TStrongObjectPtr<UTmvMediaTranscodeJob> Job = CurrentJob;
		Job->RequestStop(Now, ETmvMediaTranscodeJobStopReason::Cancelled);
		FinishCurrentJobIfStopped(Now);
		return;
	}

	for (int32 Index = 0; Index < PendingJobs.Num(); ++Index)
	{
		if (PendingJobs[Index].Job.IsValid() && PendingJobs[Index].Job->GetId() == InJobId)
		{
			FQueuedJob Removed = MoveTemp(PendingJobs[Index]);
			PendingJobs.RemoveAt(Index);
			Removed.Job->Discard(Now);
			OnJobFinishedDelegate.Broadcast(Removed.Job.Get());
			return;
		}
	}
}

bool FTmvMediaTranscodeJobRunner::IsJobActiveOrPending(const FGuid& InJobId) const
{
	if (CurrentJob.IsValid() && CurrentJob->GetId() == InJobId)
	{
		return true;
	}

	for (const FQueuedJob& Pending : PendingJobs)
	{
		if (Pending.Job.IsValid() && Pending.Job->GetId() == InJobId)
		{
			return true;
		}
	}
	return false;
}

bool FTmvMediaTranscodeJobRunner::HasActiveOrPendingJobs() const
{
	return CurrentJob.IsValid() || !PendingJobs.IsEmpty();
}

void FTmvMediaTranscodeJobRunner::Tick(float InDeltaTime)
{
	if (!CurrentJob.IsValid())
	{
		return;
	}

	FCallScope CallScope(*this);
	const double Now = FApp::GetCurrentTime();

	// Held: a listener the job calls back while it ticks can cancel it, and the runner then finishes it.
	const TStrongObjectPtr<UTmvMediaTranscodeJob> Job = CurrentJob;
	FTmvMediaTranscodeJobTime JobTime;
	JobTime.CurrentTime = Now;
	JobTime.DeltaTime = InDeltaTime;
	Job->Tick(JobTime);
	if (CurrentJob.Get() != Job.Get())
	{
		return;
	}

	// A job already stopping, cancelled or done, isn't timed out. Flagged first, for a listener of the stop that
	// finishes it.
	if (!bCurrentJobTimedOut
		&& Job->IsRunning()
		&& CurrentJobOptions.TimeoutSeconds > 0.0
		&& (Now - CurrentJobStartTime) > CurrentJobOptions.TimeoutSeconds)
	{
		UE_LOGF(LogTmvMedia, Error, "Transcode Job \"%ls\" exceeded timeout of %.1fs - requesting cancel.",
			*Job->JobName, CurrentJobOptions.TimeoutSeconds);
		bCurrentJobTimedOut = true;
		Job->RequestStop(Now, ETmvMediaTranscodeJobStopReason::Cancelled);
	}

	FinishCurrentJobIfStopped(Now);
}

bool FTmvMediaTranscodeJobRunner::IsTickable() const
{
	return CurrentJob.IsValid();
}

TStatId FTmvMediaTranscodeJobRunner::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(FTmvMediaTranscodeJobRunner, STATGROUP_Tickables);
}

bool FTmvMediaTranscodeJobRunner::StartNextJob()
{
	while (!PendingJobs.IsEmpty())
	{
		FQueuedJob Next = MoveTemp(PendingJobs[0]);
		PendingJobs.RemoveAt(0);

		if (!Next.Job.IsValid())
		{
			continue;
		}

		CurrentJob = MoveTemp(Next.Job);
		CurrentJobOptions = MoveTemp(Next.Options);
		CurrentJobStartTime = FApp::GetCurrentTime();
		bCurrentJobTimedOut = false;

		// Held: a listener the job calls back while it starts can cancel it, and the runner then finishes it. The hook is
		// copied, as a cancel from it resets the options.
		const TStrongObjectPtr<UTmvMediaTranscodeJob> Job = CurrentJob;
		const FOnTranscodeJobStarting OnPreStart = CurrentJobOptions.OnPreStart;
		OnPreStart.ExecuteIfBound(Job.Get());
		if (CurrentJob.Get() != Job.Get())
		{
			return CurrentJob.IsValid();
		}

		const bool bStarted = Job->Start(CurrentJobStartTime);
		if (CurrentJob.Get() != Job.Get())
		{
			return CurrentJob.IsValid();
		}

		if (bStarted)
		{
			UE_LOGF(LogTmvMedia, Display, "Transcode Job \"%ls\" started.", *Job->JobName);
			OnJobStartedDelegate.Broadcast(Job.Get());
			return true;
		}

		// A listener cancelled it while it started, and it is stopping: it stays active until it has stopped, as any
		// cancelled job.
		if (!Job->IsCompleted())
		{
			return true;
		}

		// Start failed synchronously: discard the job (unregisters from the manager so the
		// Monitor drops it) and notify listeners so their bookkeeping is pruned. Out of the
		// runner first, as in DiscardCurrentJob.
		UE_LOGF(LogTmvMedia, Error, "Transcode Job \"%ls\" failed to start. Skipping.", *Job->JobName);
		CurrentJob.Reset();
		CurrentJobOptions = FTmvMediaTranscodeJobRunOptions{};
		CurrentJobStartTime = 0.0;
		Job->Discard(FApp::GetCurrentTime());
		OnJobFinishedDelegate.Broadcast(Job.Get());

		// A listener may have queued a job, which then started already.
		if (CurrentJob.IsValid())
		{
			return true;
		}
	}
	return false;
}

void FTmvMediaTranscodeJobRunner::DiscardCurrentJob(double InCurrentTime)
{
	if (!CurrentJob.IsValid())
	{
		return;
	}

	const double ElapsedSeconds = InCurrentTime - CurrentJobStartTime;

	if (bCurrentJobTimedOut)
	{
		UE_LOGF(LogTmvMedia, Error, "Transcode Job \"%ls\" aborted after timeout in %.1fs.", *CurrentJob->JobName, ElapsedSeconds);
	}
	else if (CurrentJob->StopReason == ETmvMediaTranscodeJobStopReason::Cancelled)
	{
		UE_LOGF(LogTmvMedia, Display, "Transcode Job \"%ls\" cancelled after %.1fs.", *CurrentJob->JobName, ElapsedSeconds);
	}
	else
	{
		UE_LOGF(LogTmvMedia, Display, "Transcode Job \"%ls\" completed in %.1fs.", *CurrentJob->JobName, ElapsedSeconds);
	}

	// Out of the runner first, so that a listener cancelling or queueing a job doesn't see it active. Discard (stops +
	// unregisters), then broadcast while the strong ref is still held so listeners observe a valid pointer regardless of
	// GC timing.
	const TStrongObjectPtr<UTmvMediaTranscodeJob> Job = MoveTemp(CurrentJob);
	CurrentJob.Reset();
	CurrentJobOptions = FTmvMediaTranscodeJobRunOptions{};
	CurrentJobStartTime = 0.0;
	bCurrentJobTimedOut = false;

	Job->Discard(InCurrentTime);
	OnJobFinishedDelegate.Broadcast(Job.Get());
}
