// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "Tickable.h"
#include "Transcoder/ITmvMediaTranscodeJobRunner.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "UObject/StrongObjectPtr.h"

/**
 * Game-thread implementation of the transcode job runner.
 *
 * Ticked by FTickableGameObject so the active job advances independently of Slate
 * window state (minimize / hide / close).
 */
class FTmvMediaTranscodeJobRunner final : public ITmvMediaTranscodeJobRunner, public FTickableGameObject
{
public:
	FTmvMediaTranscodeJobRunner();
	virtual ~FTmvMediaTranscodeJobRunner() override;

	//~ Begin ITmvMediaTranscodeJobRunner
	virtual void EnqueueJob(UTmvMediaTranscodeJob* InJob, const FTmvMediaTranscodeJobRunOptions& InOptions = {}) override;
	virtual void CancelAll() override;
	virtual void CancelJob(const FGuid& InJobId) override;
	virtual bool IsJobActiveOrPending(const FGuid& InJobId) const override;
	virtual bool HasActiveOrPendingJobs() const override;

	virtual FOnRunnerJobEvent& GetOnJobStarted() override { return OnJobStartedDelegate; }
	virtual FOnRunnerJobEvent& GetOnJobFinished() override { return OnJobFinishedDelegate; }
	virtual FOnAllJobsFinished& GetOnAllJobsFinished() override { return OnAllJobsFinishedDelegate; }
	//~ End ITmvMediaTranscodeJobRunner

	//~ Begin FTickableGameObject
	virtual void Tick(float InDeltaTime) override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override;
	virtual bool IsTickableInEditor() const override { return true; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override;
	//~ End FTickableGameObject

	/**
	 * Ticks the runner on the calling thread until no job is active or pending, or for at most InMaxWaitSeconds. Used at
	 * engine exit, after cancelling every job.
	 * @return true if every job has finished.
	 */
	bool WaitForJobsToStop(double InMaxWaitSeconds);

private:
	/** Pop and start jobs from the head of the queue until one starts or the queue is drained. */
	bool StartNextJob();

	/** Discard the active job and clear active-job state. Broadcasts OnJobFinished. */
	void DiscardCurrentJob(double InCurrentTime);

	/** Cancel any in-flight work while plugin modules are still loaded (pre-shutdown hook). */
	void OnEnginePreExit();

	/**
	 * If the active job has stopped, discards it, then starts the next pending job, or has OnAllJobsFinished broadcast if
	 * there is none.
	 */
	void FinishCurrentJobIfStopped(double InCurrentTime);

	/**
	 * Scope of a runner call. A listener can call the runner back from its broadcasts: OnAllJobsFinished is broadcast when
	 * the outermost call returns, once, after every listener of the calls nested in it has.
	 */
	struct FCallScope
	{
		explicit FCallScope(FTmvMediaTranscodeJobRunner& InRunner);
		~FCallScope();

		FTmvMediaTranscodeJobRunner& Runner;
	};

	/** Handle returned by FCoreDelegates::OnEnginePreExit.Add, removed in the destructor. */
	FDelegateHandle EnginePreExitHandle;

	struct FQueuedJob
	{
		TStrongObjectPtr<UTmvMediaTranscodeJob> Job;
		FTmvMediaTranscodeJobRunOptions Options;
	};

	TStrongObjectPtr<UTmvMediaTranscodeJob> CurrentJob;
	FTmvMediaTranscodeJobRunOptions CurrentJobOptions;
	double CurrentJobStartTime = 0.0;
	bool bCurrentJobTimedOut = false;

	TArray<FQueuedJob> PendingJobs;

	/** Set at engine exit: no job is queued from then on. */
	bool bEngineExiting = false;

	/** Number of runner calls in progress, nested ones included. */
	int32 CallDepth = 0;

	/** A finished job left the runner idle: OnAllJobsFinished is broadcast when the outermost call returns. */
	bool bAllJobsFinishedPending = false;

	FOnRunnerJobEvent OnJobStartedDelegate;
	FOnRunnerJobEvent OnJobFinishedDelegate;
	FOnAllJobsFinished OnAllJobsFinishedDelegate;
};
