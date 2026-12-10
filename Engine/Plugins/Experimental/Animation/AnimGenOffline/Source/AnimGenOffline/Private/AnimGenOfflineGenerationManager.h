// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "Misc/FrameNumber.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
class FAnimGenOfflineBatchAccountingTest;
class FAnimGenOfflineProgressScopeTest;
#endif

class ISequencer;
class SNotificationItem;
class USkeletalMesh;
class UAnimGenOfflineGeneratorSection;

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineBatchProgressContent;
	class FAnimGenOfflineWorkerProcess;
	class FAnimGenOfflineWorkerPool;
	class FAnimGenOfflineWorkerStatusContent;
	struct FAnimGenOfflinePendingRetargetState;

	// How a generation request left the manager, reported through OnRequestFinished.
	enum class EAnimGenOfflineRequestOutcome : uint8
	{
		Succeeded,
		Failed,
		Canceled,
		// Blocking generation warnings kept the request from starting.
		Blocked,
		// An input edit, another generator or a changed retargeter outdated the job before it finished, so nothing was written.
		Superseded,
	};

	struct FAnimGenOfflineRequestResult
	{
		TWeakObjectPtr<const UAnimGenOfflineGeneratorSection> Section;
		EAnimGenOfflineRequestOutcome Outcome = EAnimGenOfflineRequestOutcome::Failed;

		// The user facing worker error when the worker reported one, empty otherwise. The log holds the details.
		FString ErrorMessage;
	};

	// Game-thread state machine for out-of-process inference and task-graph retargeting.
	// Mutable UObject results are validated and committed on the game thread.
	class FAnimGenOfflineGenerationManager
	{
	public:
		~FAnimGenOfflineGenerationManager();

		// Request a (re)generation for the section. Queues it (replacing any prior queued request for the
		// same section) and starts it once the worker is free. Re-requesting the section that is currently
		// running cancels and restarts it with fresh inputs. bInteractive marks an explicit user generate
		// (button): it wraps the finalize in an undo transaction and applies the rewind/zoom/focus settings
		// and success toast. Live auto-regenerate passes false so the sequencer timeline is left untouched.
		// bTrajectoryDirty false promises no trajectory-affecting edit happened since the previous gather,
		// letting GatherInputs reuse cached trajectory samples. Defaults to true to sample fresh.
		void RequestRegenerate(UAnimGenOfflineGeneratorSection* Section, TWeakPtr<ISequencer> Sequencer, bool bInteractive,
		                       bool bTrajectoryDirty = true);

		// Start a tracked batch generate: sections queue like RequestRegenerate but per-job success stays silent, and one progress notification plus a single results report (with the view settings) fire when the last job finishes.
		// The seed values fold in sections the caller already generated synchronously before queueing.
		void RequestGenerateBatch(const TArray<UAnimGenOfflineGeneratorSection*>& Sections,
		                          TWeakPtr<ISequencer> Sequencer,
		                          int32 NumSeedTotal,
		                          int32 NumSeedSucceeded,
		                          int32 NumSeedFailed,
		                          const TRange<FFrameNumber>& SeedPlayRange,
		                          double BatchStartTime);

		// Cancel the active job if any. Cooperative: the worker returns at its next progress poll. Outcome is what the canceled job reports.
		void CancelActive(EAnimGenOfflineRequestOutcome Outcome = EAnimGenOfflineRequestOutcome::Canceled);

		// Drops the queued request and cancels the running job of the section. Its batch drops the job as superseded, silently unless
		// that closes a batch with banked results. QueuedOutcome is what the dropped or canceled request reports.
		void CancelRequestsFor(const UAnimGenOfflineGeneratorSection* Section,
			EAnimGenOfflineRequestOutcome QueuedOutcome = EAnimGenOfflineRequestOutcome::Canceled);

		// Cancel every generation: queued requests are dropped and the running job is cancelled. Batches
		// drop the jobs as superseded, though a batch with results already banked still reports them.
		void CancelAll();

		// True while an editor operation transacts section data that must not arm the EdMode's edit-driven auto-generate,
		// plus a few grace frames after the last scope pops, since the sequencer defers parts of its refresh to later ticks.
		bool IsAutoGenerateSuppressed() const
		{
			return AutoGenerateSuppressionCount > 0 ||
				(LastSuppressionEndFrame != MAX_uint64 && GFrameCounter - LastSuppressionEndFrame <= SuppressionGraceFrames);
		}

		// Push before opening such a transaction and pop after it is destroyed: the end-of-transaction
		// OnObjectTransacted broadcast is what arms the auto-generate, so the scope must outlive it.
		void PushAutoGenerateSuppression()
		{
			AutoGenerateSuppressionCount++;
		}

		void PopAutoGenerateSuppression()
		{
			AutoGenerateSuppressionCount = FMath::Max(AutoGenerateSuppressionCount - 1, 0);
			if (AutoGenerateSuppressionCount == 0)
			{
				LastSuppressionEndFrame = GFrameCounter;
			}
		}

		// Drive the state machine. Call once per frame on the game thread.
		void Tick();

		bool IsBusy() const;
		bool IsGeneratingFor(const UAnimGenOfflineGeneratorSection* Section) const;

		// True while the active job retargets its finished inference result onto the character.
		bool IsRetargeting() const
		{
			return State == EState::Retargeting;
		}

		// The section whose job is running or retargeting, or null while the manager is idle.
		const UAnimGenOfflineGeneratorSection* GetActiveSection() const
		{
			return State != EState::Idle ? ActiveSection.Get() : nullptr;
		}

		// The sections waiting for the worker, in the order they will start.
		void GetQueuedSections(TArray<UAnimGenOfflineGeneratorSection*>& OutSections) const;

		// True while the request of the section is queued, or runs on the inputs the section has now without a cancel pending.
		// A running job that is no longer current ends without a result, so a caller that wants one requests again.
		bool IsRequestCurrent(const UAnimGenOfflineGeneratorSection* Section) const;

		// The stage of the job of the section. Null reports the active job, or Queued when requests wait and nothing runs.
		EAnimGenOfflineGenerationStage GetGenerationStage(const UAnimGenOfflineGeneratorSection* Section = nullptr) const;

		// The stage of a running job from what its worker and its generator editor report. Editor may be null.
		static EAnimGenOfflineGenerationStage ResolveWorkerStage(const UAnimGenOfflinePoseGeneratorEditor* Editor, int32 StatusCode);

		// Fires on the game thread when a request of a live section ends, whatever the outcome. A deleted section and Shutdown fire nothing.
		// A canceled job fires while its section may be queued again, so check IsGeneratingFor before settling.
		DECLARE_MULTICAST_DELEGATE_OneParam(FOnRequestFinished, const FAnimGenOfflineRequestResult&);
		FOnRequestFinished& OnRequestFinished()
		{
			return RequestFinishedEvent;
		}

		// True while a finished result is being written back on the game thread. Edit-driven auto-generate must ignore the
		// change notifications this produces, otherwise it would regenerate forever. The apply also stamps the grace window.
		bool IsApplyingResult() const
		{
			return bApplyingResult;
		}

		bool IsChangingGeneratedData() const
		{
			return bApplyingResult || AutoGenerateSuppressionCount > 0;
		}

		// The 0..1 progress for the section's in-flight job, or unset when it is not being generated.
		// OutJobSerial receives an identity that changes when a new job starts, and 0 while only queued.
		TOptional<float> GetProgress(const UAnimGenOfflineGeneratorSection* Section, uint64* OutJobSerial = nullptr) const;

		struct FProgressSnapshot
		{
			TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
			float Progress = 0.0f;
			uint64 JobSerial = 0;
		};

		// Only the active job owned by this Sequencer and its focused sequence is exposed. Queued jobs remain hidden.
		TOptional<FProgressSnapshot> GetProgressForSequencer(const ISequencer& Sequencer) const;

		// Status header for the active job, for example "Downloading Llama 3 weights (4.2 GB of
		// ~17 GB)". Empty when no worker phase is reported and the generic generating header applies.
		FText GetGenerationStatusText() const;

		// High-level phase for the active job. Section filters the result when supplied.
		FText GetGenerationPhaseText(const UAnimGenOfflineGeneratorSection* Section = nullptr) const;

		// Cancel any active job. The worker pool itself is owned and shut down by the module.
		void Shutdown();

	private:
#if WITH_DEV_AUTOMATION_TESTS
		friend class ::FAnimGenOfflineBatchAccountingTest;
		friend class ::FAnimGenOfflineProgressScopeTest;
#endif

		// Tracks one explicit batch generate. Shared by the requests it spawned; the last job to finish
		// fires the results notification and applies the sequencer view settings once for the whole set.
		struct FBatchState
		{
			int32 NumTotal = 0;
			int32 NumSucceeded = 0;
			int32 NumFailed = 0;
			bool bHadSupersededJobs = false;

			// Jobs still queued or running. The batch report fires when this reaches zero.
			int32 NumRemaining = 0;

			double StartTime = 0.0;

			// Hull of the ranges of every section that generated successfully, for the view settings.
			TRange<FFrameNumber> PlayRange = TRange<FFrameNumber>::Empty();

			TWeakPtr<ISequencer> Sequencer;

			// The pending progress notification, replaced by the results report when the batch ends.
			TSharedPtr<FAnimGenOfflineBatchProgressContent> ProgressContent;
			TSharedPtr<SNotificationItem> ProgressNotification;
			uint64 DisplayedPhaseJobSerial = 0;
			int32 DisplayedPhaseStatusCode = INDEX_NONE;
			bool bDisplayedRetargetPhase = false;
			bool bDisplayedTotalProgress = false;
			bool bHasDisplayedPhase = false;
		};

		// A queued (or active) generation request.
		struct FRequest
		{
			TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
			TWeakPtr<ISequencer> Sequencer;
			bool bInteractive = false;

			// True when any edit behind this request can have changed the actor trajectory. False lets
			// GatherInputs reuse cached whole-section trajectory samples for pose-only edits.
			bool bTrajectoryDirty = true;

			// Set when the request belongs to a tracked batch generate, unset for single requests.
			TSharedPtr<FBatchState> Batch;
			uint64 RequestedControlRigModeSerial = 0;
			bool bViewResult = false;
		};

		void StartNextQueuedJob();
		// OutFailureReason receives the user facing reason when the job was refused with one, otherwise it stays empty.
		bool StartJob(const FRequest& Request, FString& OutFailureReason);
		void FinalizeActiveJob(const FAnimGenOfflineInferenceOutput& Output);
		void FinalizeRetargetTask();
		void HandleFailedJob(bool bCancelled, const FAnimGenOfflineInferenceOutput& Output);

		// Fold a finished batch job into its batch, updating the progress notification, and fire the
		// results report when it was the last outstanding job. Safe to call with a null batch.
		void AccountBatchJobFinished(const TSharedPtr<FBatchState>& Batch, bool bSucceeded, const TRange<FFrameNumber>& SucceededRange);

		// Remove a superseded job from its batch totals, e.g. when a newer batch replaced the request
		// or the section died before its job could start. Safe to call with a null batch.
		void AccountBatchJobSuperseded(const TSharedPtr<FBatchState>& Batch);

		void UpdateBatchProgressNotification(FBatchState& Batch) const;
		void UpdateBatchPhaseNotification(FBatchState& Batch) const;
		void FinishBatch(FBatchState& Batch);
		static FText MakeBatchProgressText(const FBatchState& Batch);

		// Show worker status without a batch notification. Batch jobs show it in their progress
		// notification. Tick fades standalone status once the manager is idle.
		void UpdateWorkerStatusNotification(const FAnimGenOfflineWorkerProcess& Worker, UAnimGenOfflinePoseGeneratorEditor& Editor);

		// Fade out the live status notification if present. bPhaseFinished true marks it green (all
		// work completed), false drops it neutrally (manager shutdown).
		void DismissWorkerStatusNotification(bool bPhaseFinished);

		void ClearActive();

		void NotifyRequestFinished(const UAnimGenOfflineGeneratorSection* Section, EAnimGenOfflineRequestOutcome Outcome,
		                           const FString& ErrorMessage = FString());

		// Log a throttled warning while the driver is paging VRAM to system memory. That state stalls
		// every GPU client on the machine, so a timestamped line makes it diagnosable after the fact.
		void WarnOnVideoMemoryOverBudget(const FAnimGenOfflineWorkerPool& Pool);

		bool IsQueued(const UAnimGenOfflineGeneratorSection* Section) const;
		float GetActiveProgress() const;
		static float MapInferenceProgress(float PhaseProgress);
		// Text encoding and generation share the inference range, so a worker switching between them keeps its bar in place.
		static float MapWorkerProgress(float PhaseProgress, EAnimGenOfflineGenerationStage Stage);
		static float MapRetargetProgress(float PhaseProgress);
		static constexpr float RetargetStartProgress = 0.9f;

		enum class EState : uint8
		{
			Idle,
			Running,
			Retargeting,
		};

		EState State = EState::Idle;

		// Set while FinalizeActiveJob writes results back and notifies the sequencer (see IsApplyingResult).
		bool bApplyingResult = false;

		// GFrameCounter value when the last result apply or suppression scope finished, MAX_uint64
		// before the first one (see IsAutoGenerateSuppressed).
		uint64 LastSuppressionEndFrame = MAX_uint64;

		// Editor frames after a suppressed operation during which change notifications still count as
		// self-inflicted. Deferred sequencer refreshes land on the next few ticks, never later.
		static constexpr uint64 SuppressionGraceFrames = 5;

		// Game-thread state for the active job. The input is kept for the finalize phase.
		// The worker pointer stays valid for the pool's lifetime, and the module shuts the manager
		// down before the pool, so it cannot dangle.
		FAnimGenOfflineWorkerProcess* ActiveWorker = nullptr;
		FAnimGenOfflineInferenceInput ActiveInput;
		TStrongObjectPtr<UAnimGenOfflinePoseGeneratorEditor> ActiveEditor;
		TStrongObjectPtr<USkeletalMesh> ActiveGenerationMesh;
		TSharedPtr<FAnimGenOfflinePendingRetargetState> ActiveRetarget;
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> ActiveSection;
		TWeakPtr<ISequencer> ActiveSequencer;
		bool bActiveInteractive = false;
		bool bActiveViewResult = false;
		bool bActiveCancellationRequested = false;

		// What a canceled active job reports. A job canceled because its section became blocked reports Blocked.
		EAnimGenOfflineRequestOutcome ActiveCancelOutcome = EAnimGenOfflineRequestOutcome::Canceled;

		// The section's input edit serial when the job gathered its inputs. Results from an older
		// revision are discarded without touching the animation or newer control edits.
		uint64 ActiveInputEditSerial = 0;
		FString ActiveCharacterIdentity;
		uint64 ActiveControlRigModeSerial = 0;

		// Bumped whenever a job starts, so progress pollers can tell one job from the next even when the
		// same section generates back to back (see GetProgress).
		uint64 ActiveJobSerial = 0;
		mutable uint64 CachedGenerationPhaseJobSerial = 0;
		mutable int32 CachedGenerationPhaseStatusCode = INDEX_NONE;
		mutable FText CachedGenerationPhaseText;

		// Batch the active job counts toward. Detached (without accounting) when a newer request
		// supersedes the job, so the resulting cancellation does not close the batch slot twice.
		TSharedPtr<FBatchState> ActiveBatch;

		// Nesting depth of the auto-generate suppression scopes (see PushAutoGenerateSuppression).
		int32 AutoGenerateSuppressionCount = 0;

		// Requests waiting for the worker. One entry per section; a new request for a queued section
		// replaces its entry.
		TArray<FRequest> PendingQueue;

		// Worker error messages already surfaced as a notification for background jobs. Repeated
		// failures with a known message stay in the log only. Cleared when a generation succeeds.
		TSet<FString> NotifiedBackgroundErrors;

		// Live notification mirroring the worker's status while it downloads or loads a model, so
		// progress stays visible during the long phases. Owned by UpdateWorkerStatusNotification.
		TSharedPtr<SNotificationItem> WorkerStatusNotification;

		// Custom content of the status notification: a fixed title, a one-line status, and a progress
		// bar. Created and released together with WorkerStatusNotification.
		TSharedPtr<FAnimGenOfflineWorkerStatusContent> WorkerStatusContent;

		// Status code the notification text was last built for. 0 while no notification shows or
		// while it shows the generic generating text between load phases.
		int32 WorkerStatusNotificationCode = 0;

		// FPlatformTime::Seconds() of the moment the load phase ended, holding the completed load bar
		// visible for a beat before the notification switches to the generating text. Zeroed once the
		// generating title takes over, so the switch happens once.
		double WorkerStatusLoadFinishedTimeSeconds = 0.0;

		// Worker status codes whose explanation was already logged, keyed by generator editor class
		// so another generator's first download or load in the same session still logs its own text.
		TSet<TPair<FName, int32>> NotifiedWorkerStatusCodes;

		// FPlatformTime::Seconds() of the last over-budget VRAM warning, throttling it to one per 10s.
		double LastOverBudgetWarningTimeSeconds = 0.0;

		FOnRequestFinished RequestFinishedEvent;
	};
}
