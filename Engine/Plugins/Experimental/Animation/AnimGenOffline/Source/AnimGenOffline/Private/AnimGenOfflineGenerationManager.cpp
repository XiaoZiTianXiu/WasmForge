// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineGenerationTiming.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineRetargetTask.h"
#include "AnimGenOfflineResultsReport.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "DynamicRHI.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Notifications/NotificationManager.h"
#include "ISequencer.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneTrack.h"
#include "MovieSceneSequence.h"
#include "RHIStats.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Tasks/Task.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/INotificationWidget.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineGenerationManager"

namespace UE::AnimGenOffline
{
	struct FAnimGenOfflinePendingRetargetState
	{
		TSharedPtr<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> Context;
		UE::Tasks::FTask Task;
		TArray<FAnimGenOfflineGeneratedVariation> Variations;
		int32 InitialActiveVariationIndex = INDEX_NONE;
	};

	FAnimGenOfflineGenerationManager::~FAnimGenOfflineGenerationManager()
	{
		if (ActiveRetarget.IsValid())
		{
			ActiveRetarget->Context->RequestCancel();
			ActiveRetarget->Task.Wait();
		}
	}

	// Content of the worker status notification: a title that stays fixed while load phases change,
	// a status line under it, and a progress bar. The stock notification item cannot host a bar.
	// Fonts match the stock item (bold title, WidgetText subtext), but the toast is wider than the
	// stock 320 so a full download status like "Downloading Llama 3 weights (12.0 GB / ~17.5 GB)"
	// fits on one line. The status box still reserves two lines so the toast never changes height.
	class FAnimGenOfflineWorkerStatusContent : public INotificationWidget
	{
	public:
		explicit FAnimGenOfflineWorkerStatusContent(const FText& InTitle)
		{
			Widget = SNew(SBox)
				.Padding(FMargin(2.0f))
				.MinDesiredWidth(360.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(TitleText, STextBlock)
						.Font(FAppStyle::Get().GetFontStyle(TEXT("NotificationList.FontBold")))
						.Text(InTitle)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f, 0.0f, 0.0f)
					[
						SNew(SBox)
						.HeightOverride(28.0f)
						.VAlign(VAlign_Top)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SAssignNew(StatusText, STextBlock)
							.TextStyle(&FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>(TEXT("NotificationList.WidgetText")))
							.WrapTextAt(360.0f)
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 4.0f, 0.0f, 0.0f)
					[
						SNew(SBox)
						.HeightOverride(6.0f)
						[
							SAssignNew(ProgressBar, SProgressBar)
						]
					]
				];
		}

		virtual ~FAnimGenOfflineWorkerStatusContent() = default;

		void SetTitle(const FText& Title)
		{
			TitleText->SetText(Title);
		}

		void SetStatus(const FText& Status)
		{
			StatusText->SetText(Status);
		}

		// An unset fraction shows the bar's indeterminate marquee.
		void SetProgressFraction(TOptional<float> Fraction)
		{
			ProgressBar->SetPercent(Fraction);
		}

		virtual void OnSetCompletionState(SNotificationItem::ECompletionState State) override
		{
			// Success means every phase completed, so the bar snaps full for the fadeout.
			if (State == SNotificationItem::CS_Success)
			{
				ProgressBar->SetPercent(1.0f);
			}
		}

		virtual TSharedRef<SWidget> AsWidget() override
		{
			return Widget.ToSharedRef();
		}

	private:
		TSharedPtr<SWidget> Widget;
		TSharedPtr<STextBlock> TitleText;
		TSharedPtr<STextBlock> StatusText;
		TSharedPtr<SProgressBar> ProgressBar;
	};

	class FAnimGenOfflineBatchProgressContent : public INotificationWidget
	{
	public:
		explicit FAnimGenOfflineBatchProgressContent(bool bShowTotalProgress)
		{
			Widget = SNew(SBox)
				.Padding(FMargin(2.0f))
				.MinDesiredWidth(320.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(TitleText, STextBlock)
						.Font(FAppStyle::Get().GetFontStyle(TEXT("NotificationList.FontBold")))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 4.0f, 0.0f, 0.0f)
					[
						SAssignNew(TotalProgressWidget, SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
							.TextStyle(&FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>(TEXT("NotificationList.WidgetText")))
							.Text(LOCTEXT("BatchTotalProgressLabel", "Total progress"))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 2.0f, 0.0f, 0.0f)
						[
							SNew(SBox)
							.HeightOverride(6.0f)
							[
								SAssignNew(TotalProgressBar, SProgressBar)
							]
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 4.0f, 0.0f, 0.0f)
					[
						SAssignNew(StatusText, STextBlock)
						.TextStyle(&FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>(TEXT("NotificationList.WidgetText")))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f, 0.0f, 0.0f)
					[
						SAssignNew(CurrentProgressWidget, SBox)
						.HeightOverride(6.0f)
						[
							SAssignNew(CurrentProgressBar, SProgressBar)
						]
					]
				];

			SetShowTotalProgress(bShowTotalProgress);
		}

		virtual ~FAnimGenOfflineBatchProgressContent() = default;

		void SetTitle(const FText& Title)
		{
			TitleText->SetText(Title);
		}

		void SetStatus(const FText& Status, bool bShowCurrentAnimationLabel)
		{
			StatusText->SetText(bShowCurrentAnimationLabel
				? FText::Format(LOCTEXT("BatchCurrentAnimationStatus", "Current animation: {0}"), Status)
				: Status);
		}

		void SetShowTotalProgress(bool bShowTotalProgress)
		{
			TotalProgressWidget->SetVisibility(bShowTotalProgress ? EVisibility::Visible : EVisibility::Collapsed);
		}

		void SetShowCurrentProgress(bool bShowCurrentProgress)
		{
			CurrentProgressWidget->SetVisibility(bShowCurrentProgress ? EVisibility::Visible : EVisibility::Collapsed);
		}

		void SetProgress(float TotalProgress, float CurrentProgress)
		{
			TotalProgressBar->SetPercent(FMath::Clamp(TotalProgress, 0.0f, 1.0f));
			CurrentProgressBar->SetPercent(FMath::Clamp(CurrentProgress, 0.0f, 1.0f));
		}

		virtual void OnSetCompletionState(SNotificationItem::ECompletionState State) override
		{
			if (State == SNotificationItem::CS_Success)
			{
				SetShowCurrentProgress(true);
				SetProgress(1.0f, 1.0f);
			}
		}

		virtual TSharedRef<SWidget> AsWidget() override
		{
			return Widget.ToSharedRef();
		}

	private:
		TSharedPtr<SWidget> Widget;
		TSharedPtr<STextBlock> TitleText;
		TSharedPtr<SVerticalBox> TotalProgressWidget;
		TSharedPtr<SProgressBar> TotalProgressBar;
		TSharedPtr<STextBlock> StatusText;
		TSharedPtr<SBox> CurrentProgressWidget;
		TSharedPtr<SProgressBar> CurrentProgressBar;
	};

	void FAnimGenOfflineGenerationManager::RequestRegenerate(UAnimGenOfflineGeneratorSection* Section, TWeakPtr<ISequencer> Sequencer,
	                                                         bool bInteractive,
	                                                         bool bTrajectoryDirty)
	{
		if (Section == nullptr)
		{
			return;
		}

		Section->UpdateGenerationWarnings();
		if (!Section->CanGenerateAnimation())
		{
			CancelRequestsFor(Section, EAnimGenOfflineRequestOutcome::Blocked);
			return;
		}

		// Replace any existing queued request for this section, otherwise queue a new one. A replaced
		// request keeps its batch membership, so an edit mid-batch still counts toward that batch report.
		// Coalesced requests keep the strongest trajectory invalidation.
		const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
		const uint64 ModeSerial = SequencerPtr ? FAnimGenOfflineControlRigAuthoring::GetModeSerial(*SequencerPtr, Section->GetBindingGuid()) : 0;
		FRequest* Existing = PendingQueue.FindByPredicate(
			[Section](const FRequest& Request)
				{
					return Request.Section.Get() == Section;
				});
		if (Existing != nullptr)
		{
			Existing->Sequencer = Sequencer;
			Existing->bInteractive = bInteractive;
			if (bInteractive || !Existing->bViewResult)
			{
				Existing->RequestedControlRigModeSerial = ModeSerial;
			}
			Existing->bViewResult |= bInteractive;
			Existing->bTrajectoryDirty |= bTrajectoryDirty;
		}
		else
		{
			PendingQueue.Add(FRequest{Section, Sequencer, bInteractive, bTrajectoryDirty, nullptr, ModeSerial, bInteractive});
		}

		// If this exact section is already running, cancel it so it restarts with the fresh inputs. The restart
		// inherits the job's batch membership, detached from the active job so the cancellation is not counted.
		if (State != EState::Idle && ActiveSection.Get() == Section)
		{
			if (ActiveBatch.IsValid())
			{
				FRequest* Queued = PendingQueue.FindByPredicate(
					[Section](const FRequest& Request)
						{
							return Request.Section.Get() == Section;
						});
				if (Queued != nullptr && !Queued->Batch.IsValid())
				{
					Queued->Batch = ActiveBatch;
				}
				else if (Queued == nullptr || Queued->Batch != ActiveBatch)
				{
					AccountBatchJobSuperseded(ActiveBatch);
				}
				ActiveBatch.Reset();
			}
			CancelActive();
		}
	}

	void FAnimGenOfflineGenerationManager::RequestGenerateBatch(const TArray<UAnimGenOfflineGeneratorSection*>& Sections,
	                                                            TWeakPtr<ISequencer> Sequencer,
	                                                            int32 NumSeedTotal,
	                                                            int32 NumSeedSucceeded,
	                                                            int32 NumSeedFailed,
	                                                            const TRange<FFrameNumber>& SeedPlayRange,
	                                                            double BatchStartTime)
	{
		const TSharedPtr<FBatchState> Batch = MakeShared<FBatchState>();
		Batch->NumTotal = NumSeedTotal;
		Batch->NumSucceeded = NumSeedSucceeded;
		Batch->NumFailed = NumSeedFailed;
		Batch->PlayRange = SeedPlayRange;
		Batch->StartTime = BatchStartTime;
		Batch->Sequencer = Sequencer;

		for (UAnimGenOfflineGeneratorSection* Section : Sections)
		{
			if (Section == nullptr)
			{
				continue;
			}

			Section->UpdateGenerationWarnings();
			if (!Section->CanGenerateAnimation())
			{
				CancelRequestsFor(Section, EAnimGenOfflineRequestOutcome::Blocked);
				continue;
			}

			const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
			const uint64 ModeSerial = SequencerPtr ? FAnimGenOfflineControlRigAuthoring::GetModeSerial(*SequencerPtr, Section->GetBindingGuid()) : 0;
			FRequest* Existing = PendingQueue.FindByPredicate(
				[Section](const FRequest& Request)
					{
						return Request.Section.Get() == Section;
					});

			// Duplicates in the input list are already queued and counted for this batch.
			if (Existing != nullptr && Existing->Batch == Batch)
			{
				continue;
			}

			Batch->NumTotal++;
			Batch->NumRemaining++;

			if (Existing != nullptr)
			{
				// A newer batch takes over the queued job, so the older batch drops it from its totals.
				// An explicit batch generate always samples fresh trajectory data.
				AccountBatchJobSuperseded(Existing->Batch);
				Existing->Sequencer = Sequencer;
				Existing->bInteractive = false;
				Existing->bViewResult = true;
				Existing->bTrajectoryDirty = true;
				Existing->Batch = Batch;
				Existing->RequestedControlRigModeSerial = ModeSerial;
			}
			else
			{
				PendingQueue.Add(FRequest{Section, Sequencer, /*bInteractive*/ false, /*bTrajectoryDirty*/ true, Batch, ModeSerial, true});
			}

			// Restart a running job for this section with fresh inputs, transferring it to this batch.
			// Its old batch is detached first so the cancellation does not close that slot twice.
			if (State != EState::Idle && ActiveSection.Get() == Section)
			{
				if (ActiveBatch.IsValid())
				{
					AccountBatchJobSuperseded(ActiveBatch);
					ActiveBatch.Reset();
				}
				CancelActive();
			}
		}

		// With nothing queued (everything ran synchronously, or there was nothing async to do),
		// the report fires immediately, matching the old blocking batch behavior.
		if (Batch->NumRemaining == 0)
		{
			FinishBatch(*Batch);
			return;
		}

		Batch->ProgressContent = MakeShared<FAnimGenOfflineBatchProgressContent>(Batch->NumTotal > 1);
		FNotificationInfo Info(Batch->ProgressContent);
		Info.bFireAndForget = false;
		Info.bUseThrobber = false;
		Batch->ProgressNotification = FSlateNotificationManager::Get().AddNotification(Info);
		if (Batch->ProgressNotification.IsValid())
		{
			Batch->ProgressNotification->SetCompletionState(SNotificationItem::CS_Pending);
			UpdateBatchProgressNotification(*Batch);
		}
	}

	void FAnimGenOfflineGenerationManager::CancelActive(EAnimGenOfflineRequestOutcome Outcome)
	{
		if (State == EState::Running && ActiveWorker != nullptr)
		{
			bActiveCancellationRequested = true;
			ActiveCancelOutcome = Outcome;
			ActiveWorker->Cancel();
		}
		else if (State == EState::Retargeting && ActiveRetarget.IsValid())
		{
			bActiveCancellationRequested = true;
			ActiveCancelOutcome = Outcome;
			ActiveRetarget->Context->RequestCancel();
		}
	}

	void FAnimGenOfflineGenerationManager::CancelRequestsFor(const UAnimGenOfflineGeneratorSection* Section, EAnimGenOfflineRequestOutcome QueuedOutcome)
	{
		if (Section == nullptr)
		{
			return;
		}

		// Drop any queued request. Its batch slot closes as superseded since the user discarded the job.
		const int32 QueuedIndex = PendingQueue.IndexOfByPredicate(
			[Section](const FRequest& Request)
				{
					return Request.Section.Get() == Section;
				});
		if (QueuedIndex != INDEX_NONE)
		{
			const TSharedPtr<FBatchState> QueuedBatch = PendingQueue[QueuedIndex].Batch;
			PendingQueue.RemoveAt(QueuedIndex);
			AccountBatchJobSuperseded(QueuedBatch);
			NotifyRequestFinished(Section, QueuedOutcome);
		}

		// Cancel a running job for the section, detached from its batch first so the incoming
		// cancellation stays silent instead of counting as a failure.
		if (State != EState::Idle && ActiveSection.Get() == Section)
		{
			AccountBatchJobSuperseded(ActiveBatch);
			ActiveBatch.Reset();
			CancelActive(QueuedOutcome);
		}
	}

	void FAnimGenOfflineGenerationManager::CancelAll()
	{
		// Drain the queue first so the cancelled active job cannot be followed by a queued one.
		TArray<FRequest> DroppedRequests = MoveTemp(PendingQueue);
		PendingQueue.Reset();
		for (const FRequest& Request : DroppedRequests)
		{
			AccountBatchJobSuperseded(Request.Batch);
			NotifyRequestFinished(Request.Section.Get(), EAnimGenOfflineRequestOutcome::Canceled);
		}

		// Cancel the running job, detached from its batch first so the incoming cancellation stays
		// silent instead of counting as a failure.
		if (State != EState::Idle)
		{
			AccountBatchJobSuperseded(ActiveBatch);
			ActiveBatch.Reset();
			CancelActive();
		}
	}

	void FAnimGenOfflineGenerationManager::WarnOnVideoMemoryOverBudget(const FAnimGenOfflineWorkerPool& Pool)
	{
		if (GDynamicRHI == nullptr)
		{
			return;
		}

		FRHIMemoryStats MemoryStats;
		RHIGetMemoryStats(MemoryStats);
		// Not IsOverBudget: that also fires on demoted system memory, which is not the VRAM story told here.
		if (!MemoryStats.IsValid() || MemoryStats.DemotedLocal == 0)
		{
			return;
		}

		// Demoted local means the driver is paging VRAM out to system memory over PCIe, which stalls every
		// GPU client on the machine and not just the editor. Throttle so the log stays readable.
		constexpr double WarningIntervalSeconds = 10.0;
		const double CurrentTimeSeconds = FPlatformTime::Seconds();
		if (CurrentTimeSeconds - LastOverBudgetWarningTimeSeconds < WarningIntervalSeconds)
		{
			return;
		}
		LastOverBudgetWarningTimeSeconds = CurrentTimeSeconds;

		constexpr double BytesPerGB = 1024.0 * 1024.0 * 1024.0;
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"Video memory is over budget: {Used} GB used against a {Budget} GB budget, {Demoted} GB paged out to "
			"system memory. Inference workers hold {Workers} GB. Expect machine wide stalls until this clears.",
			static_cast<double>(MemoryStats.UsedLocal) / BytesPerGB,
			static_cast<double>(MemoryStats.BudgetLocal) / BytesPerGB,
			static_cast<double>(MemoryStats.DemotedLocal) / BytesPerGB,
			static_cast<double>(Pool.GetGpuMemoryUsedBytes()) / BytesPerGB);
	}

	void FAnimGenOfflineGenerationManager::Tick()
	{
		FAnimGenOfflineWorkerPool* Pool = FAnimGenOfflineModule::GetWorkerPool();
		if (Pool == nullptr)
		{
			return;
		}

		// Pump output and liveness of every pooled worker each frame. Idle warm workers must drain
		// their stdout pipes too, and their silent deaths are detected here.
		Pool->PollAll();

		WarnOnVideoMemoryOverBudget(*Pool);

		if (State == EState::Running)
		{
			if (ActiveWorker == nullptr)
			{
				// Defensive: a running job always has a worker. Fail it rather than hang forever.
				HandleFailedJob(/*bCancelled*/ false, FAnimGenOfflineInferenceOutput());
				return;
			}

			const FAnimGenOfflineWorkerProcess::EStatus Status = ActiveWorker->GetStatus();
			if (Status == FAnimGenOfflineWorkerProcess::EStatus::Running)
			{
				// Let the generator service worker side requests that need the editor process.
				if (UAnimGenOfflinePoseGeneratorEditor* Editor = ActiveEditor.Get())
				{
					Editor->TickInference();
					UpdateWorkerStatusNotification(*ActiveWorker, *Editor);
				}
			}
			else if (bActiveCancellationRequested)
			{
				if (Status == FAnimGenOfflineWorkerProcess::EStatus::Error)
				{
					FAnimGenOfflineInferenceOutput Output;
					ActiveWorker->ReadOutput(Output);
					UE_LOGF(LogAnimGenOffline, Warning, "Worker failed after cancellation was requested: %ls",
						Output.ErrorMessage.IsEmpty() ? TEXT("No error details were available.") : *Output.ErrorMessage);
				}
				ActiveWorker->Acknowledge();
				HandleFailedJob(/*bCancelled*/ true, FAnimGenOfflineInferenceOutput());
			}
			else if (Status == FAnimGenOfflineWorkerProcess::EStatus::Done)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CompleteWorkerOutput);
				FAnimGenOfflineGenerationTiming CompletionTiming(TEXT("AnimGenOffline_CompleteWorkerOutput"));
				FAnimGenOfflineInferenceOutput Output;
				const bool bRead = ActiveWorker->ReadOutput(Output);
				CompletionTiming.RecordStage(TEXT("ReadWorkerOutput"));
				ActiveWorker->Acknowledge();
				if (bRead)
				{
					FinalizeActiveJob(Output);
				}
				else
				{
					HandleFailedJob(/*bCancelled*/ false, FAnimGenOfflineInferenceOutput());
				}
			}
			else if (Status == FAnimGenOfflineWorkerProcess::EStatus::Cancelled)
			{
				ActiveWorker->Acknowledge();
				HandleFailedJob(/*bCancelled*/ true, FAnimGenOfflineInferenceOutput());
			}
			else if (Status == FAnimGenOfflineWorkerProcess::EStatus::Error)
			{
				// Read whatever the worker managed to write, so the generator can surface its error
				// message (for example a missing Hugging Face token) to the user.
				FAnimGenOfflineInferenceOutput Output;
				ActiveWorker->ReadOutput(Output);
				ActiveWorker->Acknowledge();
				HandleFailedJob(/*bCancelled*/ false, Output);
			}
			else
			{
				// Idle while a job is supposedly in flight means the worker was shut down externally
				// (for example the unload model menu). Drop the job silently like a cancellation.
				HandleFailedJob(/*bCancelled*/ true, FAnimGenOfflineInferenceOutput());
			}
		}
		else if (State == EState::Retargeting)
		{
			if (!ActiveRetarget.IsValid() || !ActiveRetarget->Task.IsValid())
			{
				HandleFailedJob(/*bCancelled*/ false, FAnimGenOfflineInferenceOutput());
				return;
			}

			if (ActiveRetarget->Task.IsCompleted())
			{
				FinalizeRetargetTask();
			}
		}

		if (ActiveBatch.IsValid())
		{
			UpdateBatchProgressNotification(*ActiveBatch);
		}

		// A worker busy with a control request, such as a model load a script asked for, takes the next job once that request ends.
		if (State == EState::Idle && PendingQueue.Num() > 0 && !Pool->IsAnyWorkerRunningControlRequest())
		{
			StartNextQueuedJob();
		}

		// The status notification survives across queued jobs, so it only fades once all work is
		// done. StartNextQueuedJob already ran, so idle with an empty queue means genuinely idle.
		if (State == EState::Idle && PendingQueue.Num() == 0)
		{
			DismissWorkerStatusNotification(/*bPhaseFinished*/ true);
		}
	}

	bool FAnimGenOfflineGenerationManager::IsBusy() const
	{
		return State != EState::Idle || PendingQueue.Num() > 0;
	}

	float FAnimGenOfflineGenerationManager::MapInferenceProgress(float PhaseProgress)
	{
		return FMath::Clamp(PhaseProgress, 0.0f, 1.0f) * RetargetStartProgress;
	}

	float FAnimGenOfflineGenerationManager::MapWorkerProgress(float PhaseProgress, EAnimGenOfflineGenerationStage Stage)
	{
		const bool bInferenceStage = Stage == EAnimGenOfflineGenerationStage::Generating
			|| Stage == EAnimGenOfflineGenerationStage::EncodingText;
		return bInferenceStage
			? MapInferenceProgress(PhaseProgress)
			: FMath::Clamp(PhaseProgress, 0.0f, 1.0f);
	}

	float FAnimGenOfflineGenerationManager::MapRetargetProgress(float PhaseProgress)
	{
		return FMath::Lerp(RetargetStartProgress, 1.0f, FMath::Clamp(PhaseProgress, 0.0f, 1.0f));
	}

	float FAnimGenOfflineGenerationManager::GetActiveProgress() const
	{
		if (State == EState::Retargeting && ActiveRetarget.IsValid())
		{
			return MapRetargetProgress(ActiveRetarget->Context->GetProgress());
		}
		return ActiveWorker != nullptr
			? MapWorkerProgress(ActiveWorker->GetProgress(), ResolveWorkerStage(ActiveEditor.Get(), ActiveWorker->GetStatusCode()))
			: 0.0f;
	}

	bool FAnimGenOfflineGenerationManager::IsQueued(const UAnimGenOfflineGeneratorSection* Section) const
	{
		return PendingQueue.ContainsByPredicate(
			[Section](const FRequest& Request)
				{
					return Request.Section.Get() == Section;
				});
	}

	void FAnimGenOfflineGenerationManager::GetQueuedSections(TArray<UAnimGenOfflineGeneratorSection*>& OutSections) const
	{
		OutSections.Reset(PendingQueue.Num());
		for (const FRequest& Request : PendingQueue)
		{
			if (UAnimGenOfflineGeneratorSection* Section = Request.Section.Get())
			{
				OutSections.Add(Section);
			}
		}
	}

	bool FAnimGenOfflineGenerationManager::IsRequestCurrent(const UAnimGenOfflineGeneratorSection* Section) const
	{
		if (Section == nullptr)
		{
			return false;
		}
		if (State != EState::Idle && ActiveSection.Get() == Section)
		{
			return !bActiveCancellationRequested && ActiveSequencer.IsValid() && ActiveInputEditSerial == Section->GetInputEditSerial();
		}
		const FRequest* Queued = PendingQueue.FindByPredicate(
			[Section](const FRequest& Request)
				{
					return Request.Section.Get() == Section;
				});
		return Queued != nullptr && Queued->Sequencer.IsValid();
	}

	EAnimGenOfflineGenerationStage FAnimGenOfflineGenerationManager::ResolveWorkerStage(const UAnimGenOfflinePoseGeneratorEditor* Editor,
	                                                                                   int32 StatusCode)
	{
		if (StatusCode == FAnimGenOfflineWorkerProcess::InitializingStatusCode)
		{
			return EAnimGenOfflineGenerationStage::StartingWorker;
		}
		if (Editor == nullptr)
		{
			return StatusCode == 0 ? EAnimGenOfflineGenerationStage::Generating : EAnimGenOfflineGenerationStage::Preparing;
		}
		return Editor->GetGenerationStage(StatusCode);
	}

	EAnimGenOfflineGenerationStage FAnimGenOfflineGenerationManager::GetGenerationStage(const UAnimGenOfflineGeneratorSection* Section) const
	{
		const bool bIsActive = State != EState::Idle && (Section == nullptr || ActiveSection.Get() == Section);
		if (!bIsActive)
		{
			const bool bWaiting = Section != nullptr ? IsQueued(Section) : PendingQueue.Num() > 0;
			return bWaiting ? EAnimGenOfflineGenerationStage::Queued : EAnimGenOfflineGenerationStage::Idle;
		}
		if (State == EState::Retargeting)
		{
			return EAnimGenOfflineGenerationStage::Retargeting;
		}
		return ResolveWorkerStage(ActiveEditor.Get(), ActiveWorker != nullptr ? ActiveWorker->GetStatusCode() : 0);
	}

	bool FAnimGenOfflineGenerationManager::IsGeneratingFor(const UAnimGenOfflineGeneratorSection* Section) const
	{
		if (Section == nullptr)
		{
			return false;
		}
		if (State != EState::Idle && ActiveSection.Get() == Section)
		{
			return true;
		}
		return IsQueued(Section);
	}

	TOptional<float> FAnimGenOfflineGenerationManager::GetProgress(const UAnimGenOfflineGeneratorSection* Section, uint64* OutJobSerial) const
	{
		if (OutJobSerial != nullptr)
		{
			*OutJobSerial = 0;
		}
		if (Section == nullptr)
		{
			return TOptional<float>();
		}
		if (State != EState::Idle && ActiveSection.Get() == Section)
		{
			if (OutJobSerial != nullptr)
			{
				*OutJobSerial = ActiveJobSerial;
			}
			return GetActiveProgress();
		}
		if (IsQueued(Section))
		{
			return 0.0f;
		}
		return TOptional<float>();
	}

	TOptional<FAnimGenOfflineGenerationManager::FProgressSnapshot> FAnimGenOfflineGenerationManager::GetProgressForSequencer(const ISequencer& Sequencer) const
	{
		const UAnimGenOfflineGeneratorSection* Section = ActiveSection.Get();
		const UMovieSceneSequence* FocusedSequence = Sequencer.GetFocusedMovieSceneSequence();
		if (State == EState::Idle || bActiveCancellationRequested || !Section || !FocusedSequence ||
			ActiveSequencer.Pin().Get() != &Sequencer || Section->GetTypedOuter<UMovieScene>() != FocusedSequence->GetMovieScene())
		{
			return {};
		}

		FProgressSnapshot Snapshot;
		Snapshot.Section = ActiveSection;
		Snapshot.Progress = GetActiveProgress();
		Snapshot.JobSerial = ActiveJobSerial;
		return Snapshot;
	}

	FText FAnimGenOfflineGenerationManager::GetGenerationStatusText() const
	{
		if (State == EState::Retargeting)
		{
			return LOCTEXT("RetargetingAnimationStatus", "Retargeting animation");
		}

		// Gating on Running keeps any stale shared memory value from showing after Done or Error.
		if (State != EState::Running || ActiveWorker == nullptr || !ActiveEditor.IsValid())
		{
			return FText();
		}

		const int32 StatusCode = ActiveWorker->GetStatusCode();
		if (StatusCode == 0)
		{
			return FText();
		}

		const FText StatusText = ActiveEditor->GetStatusText(StatusCode);
		if (StatusText.IsEmpty())
		{
			return FText();
		}

		const FText DetailText = ActiveWorker->GetStatusDetailText();
		if (DetailText.IsEmpty())
		{
			return StatusText;
		}
		return FText::Format(LOCTEXT("GenerationStatusWithDetail", "{0} ({1})"), StatusText, DetailText);
	}

	FText FAnimGenOfflineGenerationManager::GetGenerationPhaseText(
		const UAnimGenOfflineGeneratorSection* Section) const
	{
		if (Section != nullptr && ActiveSection.Get() != Section)
		{
			return FText();
		}
		if (State == EState::Retargeting)
		{
			return LOCTEXT("RetargetingAnimationPhase", "Retargeting animation");
		}
		if (State != EState::Running || ActiveWorker == nullptr || !ActiveEditor.IsValid())
		{
			return FText();
		}

		const int32 StatusCode = ActiveWorker->GetStatusCode();
		if (CachedGenerationPhaseJobSerial != ActiveJobSerial ||
			CachedGenerationPhaseStatusCode != StatusCode)
		{
			CachedGenerationPhaseJobSerial = ActiveJobSerial;
			CachedGenerationPhaseStatusCode = StatusCode;
			CachedGenerationPhaseText = ActiveEditor->GetGenerationPhaseText(StatusCode);
		}
		return CachedGenerationPhaseText;
	}

	void FAnimGenOfflineGenerationManager::Shutdown()
	{
		CancelActive();
		if (ActiveRetarget.IsValid())
		{
			ActiveRetarget->Task.Wait();
		}

		// No further Tick will run, so fade the status notification here rather than waiting for
		// the idle check.
		DismissWorkerStatusNotification(/*bPhaseFinished*/ false);

		// Fade out any batch progress notification so it does not linger past the manager.
		if (ActiveBatch.IsValid() && ActiveBatch->ProgressNotification.IsValid())
		{
			ActiveBatch->ProgressNotification->ExpireAndFadeout();
			ActiveBatch->ProgressNotification.Reset();
		}
		for (const FRequest& Request : PendingQueue)
		{
			if (Request.Batch.IsValid() && Request.Batch->ProgressNotification.IsValid())
			{
				Request.Batch->ProgressNotification->ExpireAndFadeout();
				Request.Batch->ProgressNotification.Reset();
			}
		}

		ClearActive();
		State = EState::Idle;
		PendingQueue.Reset();
	}

	void FAnimGenOfflineGenerationManager::StartNextQueuedJob()
	{
		// Pop and try requests until one starts or the queue empties. Stale (deleted) sections drop out.
		FString FailureReason;
		while (PendingQueue.Num() > 0)
		{
			const FRequest Request = PendingQueue[0];
			PendingQueue.RemoveAt(0);
			if (UAnimGenOfflineGeneratorSection* Section = Request.Section.Get())
			{
				Section->UpdateGenerationWarnings();
				if (!Section->CanGenerateAnimation())
				{
					AccountBatchJobSuperseded(Request.Batch);
					NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Blocked);
					continue;
				}
			}
			FailureReason.Reset();
			if (StartJob(Request, FailureReason))
			{
				return;
			}

			// A batch job that never started still closes its batch slot: a real start failure counts
			// in the report, while a request whose section died just drops from the totals.
			if (Request.Batch.IsValid())
			{
				if (Request.Section.IsValid())
				{
					AccountBatchJobFinished(Request.Batch, /*bSucceeded*/ false, TRange<FFrameNumber>::Empty());
				}
				else
				{
					AccountBatchJobSuperseded(Request.Batch);
				}
			}
			NotifyRequestFinished(Request.Section.Get(), EAnimGenOfflineRequestOutcome::Failed, FailureReason);
		}
	}

	bool FAnimGenOfflineGenerationManager::StartJob(const FRequest& Request, FString& OutFailureReason)
	{
		UAnimGenOfflineGeneratorSection* Section = Request.Section.Get();
		TSharedPtr<ISequencer> Sequencer = Request.Sequencer.Pin();
		if (Section == nullptr || !Sequencer.IsValid() || Section->GetPoseGenerator() == nullptr)
		{
			return false;
		}

		UAnimGenOfflinePoseGeneratorEditor* Editor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section->GetPoseGenerator());
		if (Editor == nullptr || !Editor->SupportsAsyncGeneration())
		{
			return false;
		}

		// Pre-flight hook. User-facing jobs (single interactive or batch) may prompt here, such as a low-memory warning
		// of the generator, so a false is a deliberate cancel with no failure toast.
		if (!Editor->CanStartGeneration(Request.bInteractive || Request.Batch.IsValid()))
		{
			return false;
		}

		USkeletalMesh* GenerationMesh = Editor->ResolveGenerationMesh(*Sequencer);
		USkeleton* GenerationSkeleton = GenerationMesh != nullptr ? GenerationMesh->GetSkeleton() : nullptr;
		if (GenerationSkeleton == nullptr)
		{
			if (Request.bInteractive)
			{
				FAnimGenOfflineEditorHelpers::ShowGenerationFailed();
			}
			return false;
		}

		FString CharacterIdentity;
		FText CharacterError;
		if (!FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*Section, *Sequencer, CharacterError) ||
			!FAnimGenOfflineCharacterContext::GetIdentity(*Section, *Sequencer, CharacterIdentity, CharacterError))
		{
			OutFailureReason = CharacterError.ToString();
			return false;
		}
		FAnimGenOfflineInferenceInput Input;
		const FReferenceSkeleton& RefSkeleton = GenerationSkeleton->GetReferenceSkeleton();
		if (!Editor->GatherInputs(*Section, RefSkeleton, *Sequencer, Input, /*bCanReuseTrajectory*/ !Request.bTrajectoryDirty))
		{
			if (Request.bInteractive)
			{
				FAnimGenOfflineEditorHelpers::ShowGenerationFailed();
			}
			return false;
		}

		if (!FAnimGenOfflineCharacterContext::MatchesIdentity(*Section, *Sequencer, CharacterIdentity))
		{
			return false;
		}

		FAnimGenOfflineWorkerLaunchConfig Config;
		Editor->GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);

		FAnimGenOfflineWorkerPool* Pool = FAnimGenOfflineModule::GetWorkerPool();
		FAnimGenOfflineWorkerProcess* Worker = Pool != nullptr ? Pool->FindOrAddWorker(Config) : nullptr;
		if (Worker == nullptr)
		{
			if (Request.bInteractive)
			{
				FAnimGenOfflineEditorHelpers::ShowGenerationFailed();
			}
			return false;
		}

		if (!Worker->Submit(Config, Input))
		{
			// The manager only starts a job when idle, so the worker should be free here. A failure
			// therefore means the worker could not launch. Drop the request rather than spin on it.
			if (Request.bInteractive)
			{
				FAnimGenOfflineEditorHelpers::ShowGenerationFailed();
			}
			return false;
		}

		// Hold strong references so garbage collection cannot reclaim the editor or mesh while the
		// worker runs, and keep the input for the finalize phase.
		ActiveWorker = Worker;
		ActiveInput = MoveTemp(Input);
		ActiveEditor.Reset(Editor);
		ActiveGenerationMesh.Reset(GenerationMesh);
		ActiveSection = Section;
		ActiveSequencer = Sequencer;
		bActiveInteractive = Request.bInteractive;
		bActiveViewResult = Request.bViewResult;
		ActiveBatch = Request.Batch;
		ActiveInputEditSerial = Section->GetInputEditSerial();
		ActiveCharacterIdentity = MoveTemp(CharacterIdentity);
		ActiveControlRigModeSerial = Request.RequestedControlRigModeSerial;
		ActiveJobSerial++;
		State = EState::Running;
		return true;
	}

	void FAnimGenOfflineGenerationManager::FinalizeActiveJob(const FAnimGenOfflineInferenceOutput& Output)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_FinalizeActiveJob);
		FAnimGenOfflineGenerationTiming Timing(TEXT("AnimGenOffline_FinalizeActiveJob"));

		UAnimGenOfflinePoseGeneratorEditor* Editor = ActiveEditor.Get();
		UAnimGenOfflineGeneratorSection* Section = ActiveSection.Get();
		TSharedPtr<ISequencer> Sequencer = ActiveSequencer.Pin();
		USkeletalMesh* GenerationMesh = ActiveGenerationMesh.Get();
		const bool bInteractive = bActiveInteractive;
		const bool bViewResult = bActiveViewResult;
		const TSharedPtr<FBatchState> Batch = ActiveBatch;
		const uint64 GatheredInputEditSerial = ActiveInputEditSerial;
		const uint64 GatheredModeSerial = ActiveControlRigModeSerial;
		FAnimGenOfflineInferenceInput Input = MoveTemp(ActiveInput);

		// Re-validate the targets survived the async window. A batch job still closes its slot: a dead
		// section drops from the totals, any other lost target counts as a failure.
		if (Editor == nullptr || Section == nullptr || !Sequencer.IsValid() || GenerationMesh == nullptr || GenerationMesh->GetSkeleton() == nullptr)
		{
			if (Section != nullptr)
			{
				AccountBatchJobFinished(Batch, /*bSucceeded*/ false, TRange<FFrameNumber>::Empty());
			}
			else
			{
				AccountBatchJobSuperseded(Batch);
			}
			ClearActive();
			State = EState::Idle;
			NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Failed);
			return;
		}

		const UMovieSceneTrack* OwningTrack = Section->GetTypedOuter<UMovieSceneTrack>();
		if (!OwningTrack || !OwningTrack->HasSection(*Section) ||
			Section->GetInputEditSerial() != GatheredInputEditSerial || Section->GetPoseGenerator() != Editor->GetPoseGenerator() ||
			!FAnimGenOfflineCharacterContext::MatchesIdentity(*Section, *Sequencer, ActiveCharacterIdentity))
		{
			AccountBatchJobSuperseded(Batch);
			ClearActive();
			State = EState::Idle;
			NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Superseded);
			return;
		}

		// Writing the result modifies the section and notifies the sequencer. Flag it so the EdMode's auto-generate ignores
		// those notifications, and stamp the grace window to also cover refresh work the sequencer defers to later ticks.
		bApplyingResult = true;
		ON_SCOPE_EXIT
			{
				bApplyingResult = false;
				LastSuppressionEndFrame = GFrameCounter;
			};

		// Explicit generates (single interactive or batch) transact so undo reverts the written data.
		TUniquePtr<FScopedTransaction> Transaction;
		if (bInteractive || Batch.IsValid())
		{
			Transaction = MakeUnique<FScopedTransaction>(LOCTEXT("GenerateAnimation_Transaction", "Generate Animation"));
		}

		Section->Modify();
		Timing.RecordStage(TEXT("ValidateAndSnapshotSection"));
		if (Editor->GetPoseGenerator() != nullptr)
		{
			Editor->GetPoseGenerator()->SetFlags(RF_Transactional);
			Editor->GetPoseGenerator()->Modify();
		}

		const FReferenceSkeleton& RefSkeleton = GenerationMesh->GetSkeleton()->GetReferenceSkeleton();
		const FAnimGenOfflineFootContactDebugData PreviousFootContactData = Section->GetFootContactDebugData();

		// Finalize each variation through the single-variation path, then store the set on the section with the
		// first variation active. A finalize writes its variation's foot contacts onto the section, so they move
		// into the variation entry right after.
		const int32 NumVariations = FMath::Max(1, Output.NumVariations);
		const int32 BatchSeed = Input.IntParams.FindRef(TEXT("random_seed"));
		TArray<FAnimGenOfflineGeneratedVariation> Variations;
		Variations.SetNum(NumVariations);
		int32 FinalizeResult = 0;

		// True once a failure below logged its own reason, so the summary at the end does not report it a second time.
		bool bFailureReasonLogged = false;
		for (int32 VariationIndex = 0; VariationIndex < NumVariations && FinalizeResult == 0; ++VariationIndex)
		{
			FAnimGenOfflineGenerationTiming VariationTiming(TEXT("AnimGenOffline_FinalizeVariation"), Output.NumFrames, Output.BoneNames.Num());
			const FAnimGenOfflineInferenceOutput VariationOutput = Output.MakeVariationOutput(VariationIndex);
			VariationTiming.RecordStage(TEXT("UnpackVariation"));

			// A packing mismatch surfaces through the variation's own result code, so honor it here
			// instead of handing FinalizeFrameData empty arrays that only incidentally fail.
			if (VariationOutput.ResultCode != 0)
			{
				UE_LOGFMT(LogAnimGenOffline, Error,
					"Failed to unpack variation {VariationIndex}: {ErrorMessage}",
					VariationIndex, VariationOutput.ErrorMessage);
				FinalizeResult = VariationOutput.ResultCode;
				bFailureReasonLogged = true;
				break;
			}

			FinalizeResult = Editor->FinalizeFrameData(*Section, RefSkeleton, Input, VariationOutput, Variations[VariationIndex].FrameData);
			Variations[VariationIndex].FrameData.CharacterIdentity = ActiveCharacterIdentity;
			Variations[VariationIndex].FootContactDebugData = Section->GetFootContactDebugData();
			Variations[VariationIndex].BatchSeed = BatchSeed;
			Variations[VariationIndex].VariationIndex = VariationIndex;
		}

		// Successful finalization must produce playable data before any variation can be committed.
		// Propagate invalid output through the result code so PostGenerate also observes the failure.
		for (int32 VariationIndex = 0; FinalizeResult == 0 && VariationIndex < NumVariations; ++VariationIndex)
		{
			if (!Variations[VariationIndex].FrameData.IsValid())
			{
				UE_LOGFMT(LogAnimGenOffline, Error,
					"Variation {VariationIndex} finalized with a zero result code but without valid frame data.",
					VariationIndex);
				FinalizeResult = -1;
				bFailureReasonLogged = true;
			}
		}

		Timing.RecordStage(TEXT("FinalizeAllVariations"));
		bool bBakeFailed = false;
		if (FinalizeResult == 0)
		{
			TSharedPtr<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> RetargetContext;
			FText RetargetError;
			const EAnimGenOfflineRetargetPreparationResult PreparationResult =
				Editor->PrepareFrameDataRetargetTask(
					*Section,
					*Sequencer,
					Variations[0].FrameData,
					Variations[0].FootContactDebugData,
					RetargetContext,
					RetargetError);
			Timing.RecordStage(TEXT("PrepareRetargetTask"));
			if (PreparationResult == EAnimGenOfflineRetargetPreparationResult::Ready)
			{
				Section->SetFootContactDebugData(PreviousFootContactData);
				if (Transaction.IsValid())
				{
					Transaction->Cancel();
				}
				ActiveWorker = nullptr;
				ActiveRetarget = MakeShared<FAnimGenOfflinePendingRetargetState>();
				ActiveRetarget->Context = RetargetContext;
				ActiveRetarget->Variations = MoveTemp(Variations);
				ActiveRetarget->InitialActiveVariationIndex = Section->GetActiveVariationIndex();
				const TSharedRef<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> TaskContext =
					RetargetContext.ToSharedRef();
				ActiveRetarget->Task = UE::Tasks::Launch(
					UE_SOURCE_LOCATION,
					[TaskContext]()
					{
						ExecuteRetargetTask(TaskContext);
					});
				State = EState::Retargeting;
				return;
			}
			if (PreparationResult == EAnimGenOfflineRetargetPreparationResult::Failed)
			{
				UE_LOGFMT(LogAnimGenOffline, Error,
					"Async generation failed to prepare background retargeting: {Reason}",
					RetargetError.ToString());
				bBakeFailed = true;
				bFailureReasonLogged = true;
			}
		}

		// The bake runs in the editor process, so its outcome says nothing about the worker-side state a
		// generator's PostGenerate() records. It is tracked apart from the finalize result code for that.
		if (FinalizeResult == 0 && !bBakeFailed)
		{
			// Bake before committing variations, moving the previous mirror aside for failure recovery.
			// Use the active variation's contacts rather than those left by the finalization loop.
			FAnimGenOfflineFrameData PreviousFrameData = MoveTemp(Section->GetFrameData());
			Section->SetFrameData(Variations[0].FrameData);
			Section->SetFootContactDebugData(Variations[0].FootContactDebugData);
			if (Editor->ApplyFrameDataToAnimSequence(*Section, GenerationMesh, *Sequencer))
			{
				// The bake retargeted the foot contact marker positions onto the section, so adopt
				// them into the incoming active variation before the commit mirrors that entry back.
				Variations[0].FootContactDebugData = Section->GetFootContactDebugData();
				Section->SetGeneratedVariations(MoveTemp(Variations), /*InActiveVariationIndex*/ 0);
			}
			else
			{
				UE_LOGFMT(LogAnimGenOffline, Error, "Async generation failed to bake the finalized frame data.");
				Section->SetFrameData(MoveTemp(PreviousFrameData));
				bBakeFailed = true;
				bFailureReasonLogged = true;
			}
		}

		const bool bGenerationFailed = FinalizeResult != 0 || bBakeFailed;
		if (bGenerationFailed)
		{
			Section->SetFootContactDebugData(PreviousFootContactData);
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}

		ClearActive();
		State = EState::Idle;
		Editor->PostGenerate(FinalizeResult);
		Timing.RecordStage(TEXT("BakePublishAndPostGenerate"));
		if (bGenerationFailed)
		{
			UE_CLOGFMT(!bFailureReasonLogged, LogAnimGenOffline, Error,
				"Async generation failed while finalizing frame data with result code {ResultCode}.", FinalizeResult);
			if (bInteractive)
			{
				FAnimGenOfflineEditorHelpers::ShowGenerationFailed();
			}
			AccountBatchJobFinished(Batch, /*bSucceeded*/ false, TRange<FFrameNumber>::Empty());
			NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Failed);
			return;
		}

		// Finalize callbacks can author new input. Only mark matching input revisions current.
		if (Section->GetInputEditSerial() == GatheredInputEditSerial)
		{
			Section->SetNeedsRegenerate(false);
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(*Sequencer, *Section, bViewResult, GatheredModeSerial);
			Timing.RecordStage(TEXT("CompleteControlRigGeneration"));
		}

		// A success re-arms the background failure notifications, so the same message surfaces again
		// if the problem returns later in the session.
		NotifiedBackgroundErrors.Reset();

		// A single interactive generate applies the view settings and shows the success toast. Batch jobs report
		// through their batch (view settings once at the end), and live auto-regenerate stays silent entirely.
		if (bInteractive)
		{
			FAnimGenOfflineEditorHelpers::ShowGenerationSucceeded(*Sequencer, *Section);
			Timing.RecordStage(TEXT("PostGenerationViewAndNotification"));
		}
		AccountBatchJobFinished(Batch, /*bSucceeded*/ true, Section->GetRange());
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		Timing.RecordStage(TEXT("BatchAndSequencerNotification"));
		NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Succeeded);
	}

	void FAnimGenOfflineGenerationManager::FinalizeRetargetTask()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_FinalizeRetargetTask);
		FAnimGenOfflineGenerationTiming Timing(TEXT("AnimGenOffline_FinalizeRetargetTask"));

		check(State == EState::Retargeting);
		check(ActiveRetarget.IsValid());
		check(ActiveRetarget->Task.IsCompleted());

		UAnimGenOfflinePoseGeneratorEditor* Editor = ActiveEditor.Get();
		UAnimGenOfflineGeneratorSection* Section = ActiveSection.Get();
		TSharedPtr<ISequencer> Sequencer = ActiveSequencer.Pin();
		const bool bInteractive = bActiveInteractive;
		const bool bViewResult = bActiveViewResult;
		const TSharedPtr<FBatchState> Batch = ActiveBatch;
		const uint64 GatheredInputEditSerial = ActiveInputEditSerial;
		const uint64 GatheredModeSerial = ActiveControlRigModeSerial;
		TSharedPtr<FAnimGenOfflinePendingRetargetState> RetargetState = MoveTemp(ActiveRetarget);

		const UMovieSceneTrack* OwningTrack = Section != nullptr
			? Section->GetTypedOuter<UMovieSceneTrack>()
			: nullptr;
		const bool bTargetsValid =
			Editor != nullptr &&
			Section != nullptr &&
			Sequencer.IsValid() &&
			OwningTrack != nullptr &&
			OwningTrack->HasSection(*Section) &&
			Section->GetInputEditSerial() == GatheredInputEditSerial &&
			Section->GetPoseGenerator() == Editor->GetPoseGenerator() &&
			Section->GetActiveVariationIndex() == RetargetState->InitialActiveVariationIndex &&
			FAnimGenOfflineCharacterContext::MatchesIdentity(*Section, *Sequencer, ActiveCharacterIdentity);

		if (bActiveCancellationRequested || Editor == nullptr || Section == nullptr || !Sequencer.IsValid() || !bTargetsValid)
		{
			EAnimGenOfflineRequestOutcome Outcome = EAnimGenOfflineRequestOutcome::Superseded;
			if (bActiveCancellationRequested)
			{
				Outcome = ActiveCancelOutcome;
			}
			else if (bTargetsValid)
			{
				Outcome = EAnimGenOfflineRequestOutcome::Failed;
			}
			if (bTargetsValid)
			{
				AccountBatchJobFinished(Batch, /*bSucceeded*/ false, TRange<FFrameNumber>::Empty());
			}
			else
			{
				AccountBatchJobSuperseded(Batch);
			}
			ClearActive();
			State = EState::Idle;
			NotifyRequestFinished(Section, Outcome);
			return;
		}

		FText RetargetError;
		UIKRetargeter* CurrentRetargeter = ResolveForwardRetargeter(*Section, *Sequencer, RetargetError);
		if (CurrentRetargeter == nullptr ||
			CurrentRetargeter != RetargetState->Context->Retargeter.Get() ||
			CurrentRetargeter->GetVersion() != RetargetState->Context->RetargeterVersion ||
			CurrentRetargeter->GetOverrideVersion() != RetargetState->Context->RetargeterOverrideVersion)
		{
			AccountBatchJobSuperseded(Batch);
			ClearActive();
			State = EState::Idle;
			NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Superseded);
			return;
		}

		if (!RetargetState->Context->bSucceeded)
		{
			ClearActive();
			State = EState::Idle;
			Editor->PostGenerate(0);
			Timing.RecordStage(TEXT("CleanupAndPostGenerate"));
			UE_LOGFMT(LogAnimGenOffline, Error, "Async generation failed while retargeting frame data.");
			if (bInteractive)
			{
				FAnimGenOfflineEditorHelpers::ShowGenerationFailed();
			}
			AccountBatchJobFinished(Batch, /*bSucceeded*/ false, TRange<FFrameNumber>::Empty());
			NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Failed);
			return;
		}

		bApplyingResult = true;
		ON_SCOPE_EXIT
			{
				bApplyingResult = false;
				LastSuppressionEndFrame = GFrameCounter;
			};

		TUniquePtr<FScopedTransaction> Transaction;
		if (bInteractive || Batch.IsValid())
		{
			Transaction = MakeUnique<FScopedTransaction>(LOCTEXT("GenerateAnimation_Transaction", "Generate Animation"));
		}

		Section->Modify();
		Timing.RecordStage(TEXT("ValidateAndSnapshotSection"));
		if (Editor->GetPoseGenerator() != nullptr)
		{
			Editor->GetPoseGenerator()->SetFlags(RF_Transactional);
			Editor->GetPoseGenerator()->Modify();
		}

		const FAnimGenOfflineFootContactDebugData PreviousFootContactData = Section->GetFootContactDebugData();
		Section->SetFootContactDebugData(RetargetState->Variations[0].FootContactDebugData);
		const bool bBakeSucceeded =
			Editor->CommitFrameDataRetargetTask(*Section, *Sequencer, *RetargetState->Context);
		Timing.RecordStage(TEXT("CommitRetargetedAnimation"));
		if (bBakeSucceeded)
		{
			RetargetState->Variations[0].FrameData = MoveTemp(RetargetState->Context->SourceFrameData);
			RetargetState->Variations[0].FootContactDebugData = Section->GetFootContactDebugData();
			Section->SetGeneratedVariations(MoveTemp(RetargetState->Variations), /*InActiveVariationIndex*/ 0);
			Timing.RecordStage(TEXT("PublishVariations"));
		}
		else
		{
			Section->SetFootContactDebugData(PreviousFootContactData);
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}

		ClearActive();
		State = EState::Idle;
		Editor->PostGenerate(0);
		Timing.RecordStage(TEXT("CleanupAndPostGenerate"));
		if (!bBakeSucceeded)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "Async generation failed while committing retargeted frame data.");
			if (bInteractive)
			{
				FAnimGenOfflineEditorHelpers::ShowGenerationFailed();
			}
			AccountBatchJobFinished(Batch, /*bSucceeded*/ false, TRange<FFrameNumber>::Empty());
			NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Failed);
			return;
		}

		if (Section->GetInputEditSerial() == GatheredInputEditSerial)
		{
			Section->SetNeedsRegenerate(false);
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(*Sequencer, *Section, bViewResult, GatheredModeSerial);
			Timing.RecordStage(TEXT("CompleteControlRigGeneration"));
		}

		NotifiedBackgroundErrors.Reset();
		if (bInteractive)
		{
			FAnimGenOfflineEditorHelpers::ShowGenerationSucceeded(*Sequencer, *Section);
			Timing.RecordStage(TEXT("PostGenerationViewAndNotification"));
		}
		AccountBatchJobFinished(Batch, /*bSucceeded*/ true, Section->GetRange());
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		Timing.RecordStage(TEXT("BatchAndSequencerNotification"));
		NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Succeeded);
	}

	void FAnimGenOfflineGenerationManager::HandleFailedJob(bool bCancelled, const FAnimGenOfflineInferenceOutput& Output)
	{
		const bool bWasInteractive = bActiveInteractive;
		const TSharedPtr<FBatchState> Batch = ActiveBatch;
		UAnimGenOfflinePoseGeneratorEditor* Editor = ActiveEditor.Get();
		const UAnimGenOfflineGeneratorSection* Section = ActiveSection.Get();
		const EAnimGenOfflineRequestOutcome CancelOutcome = ActiveCancelOutcome;
		ClearActive();
		State = EState::Idle;

		// Close the batch slot whatever the cause. A cancel that a newer request superseded already
		// detached the batch before cancelling, so this only counts genuine failures and cancels.
		AccountBatchJobFinished(Batch, /*bSucceeded*/ false, TRange<FFrameNumber>::Empty());

		// A cancellation is expected when an edit superseded the job, so stay silent.
		if (bCancelled)
		{
			NotifyRequestFinished(Section, CancelOutcome);
			return;
		}

		LOG_ANIMGENOFFLINE(Error, TEXT("Async generation failed in the worker process."));
		NotifyRequestFinished(Section, EAnimGenOfflineRequestOutcome::Failed, Output.ErrorMessage);

		// An explicit user generate lets the generator show a specific dialog (for example a missing
		// Hugging Face token) and falls back to the generic failure toast.
		if (bWasInteractive)
		{
			const bool bHandled = Editor != nullptr && Editor->HandleGenerationError(Output);
			if (!bHandled)
			{
				FAnimGenOfflineEditorHelpers::ShowGenerationFailed();
			}
			return;
		}

		// A background auto-regenerate must not pop a modal, but a user-actionable worker error would
		// otherwise fail silently on every edit. Notify and log it, once per distinct message.
		if (!Output.ErrorMessage.IsEmpty() && !NotifiedBackgroundErrors.Contains(Output.ErrorMessage))
		{
			NotifiedBackgroundErrors.Add(Output.ErrorMessage);

			// The message is authored as markdown for the interactive dialog. Strip the bold markers
			// for the plain-text log and notification.
			const FString PlainMessage = Output.ErrorMessage.Replace(TEXT("**"), TEXT(""));
			LOG_ANIMGENOFFLINE(Error, TEXT("%s"), *PlainMessage);

			FString Headline;
			if (!PlainMessage.Split(TEXT("\n"), &Headline, nullptr))
			{
				Headline = PlainMessage;
			}

			FAnimGenOfflineEditorHelpers::ShowNotification(
				LOCTEXT("BackgroundGenerationFailed", "Background animation generation failed"),
				FText::Format(LOCTEXT("BackgroundGenerationFailedSubText", "{0}\nView the log for more details."),
					FText::FromString(Headline)),
				SNotificationItem::CS_Fail,
				0.0f, // Keep it up until dismissed, the error needs user action to resolve.
				FSimpleDelegate::CreateLambda([]()
					{
						FMessageLog("AnimGenOffline").Open();
					}),
				LOCTEXT("BackgroundGenerationFailedShowLog", "Show Log"),
				/*bShowDismissButton*/ true);
		}
	}

	void FAnimGenOfflineGenerationManager::UpdateWorkerStatusNotification(const FAnimGenOfflineWorkerProcess& Worker,
	                                                                      UAnimGenOfflinePoseGeneratorEditor& Editor)
	{
		const int32 StatusCode = Worker.GetStatusCode();
		const bool bLoadPhase = StatusCode != 0
			&& Editor.ShouldShowStatusAsNotification(StatusCode)
			&& !Editor.GetStatusText(StatusCode).IsEmpty();
		if (bLoadPhase)
		{
			const TPair<FName, int32> StatusKey(Editor.GetClass()->GetFName(), StatusCode);
			if (!NotifiedWorkerStatusCodes.Contains(StatusKey))
			{
				NotifiedWorkerStatusCodes.Add(StatusKey);
				const FText Message = Editor.GetStatusNotificationText(StatusCode);
				if (!Message.IsEmpty())
				{
					UE_LOGFMT(LogAnimGenOffline, Display, "{StatusMessage}", Message.ToString());
				}
			}
		}

		if (ActiveBatch.IsValid() && ActiveBatch->ProgressNotification.IsValid())
		{
			if (WorkerStatusNotification.IsValid())
			{
				DismissWorkerStatusNotification(/*bPhaseFinished*/ false);
			}
			return;
		}

		if (!bLoadPhase)
		{
			// No load phase to report. A run that never loads keeps no notification at all, but one
			// that exists already (a load happened this run) switches to the generic generating text
			// and stays alive until the queue drains, so consecutive jobs reuse a single item.
			// A valid notification implies valid content: they are created and released together.
			if (WorkerStatusNotification.IsValid())
			{
				// A drift-driven load bar can sit well below full when the load completes, so snap it
				// full and hold the load title a beat, making the finished load readable before the
				// generating text takes over.
				constexpr double LoadFinishedHoldSeconds = 1.0;
				if (WorkerStatusNotificationCode != 0)
				{
					WorkerStatusNotificationCode = 0;
					WorkerStatusLoadFinishedTimeSeconds = FPlatformTime::Seconds();
					WorkerStatusContent->SetProgressFraction(1.0f);
					return;
				}
				if (FPlatformTime::Seconds() - WorkerStatusLoadFinishedTimeSeconds < LoadFinishedHoldSeconds)
				{
					return;
				}
				if (WorkerStatusLoadFinishedTimeSeconds != 0.0)
				{
					WorkerStatusLoadFinishedTimeSeconds = 0.0;
					WorkerStatusContent->SetTitle(LOCTEXT("WorkerStatusGenerating", "Generating animation"));
					WorkerStatusContent->SetStatus(FText());
				}
				// The bar then tracks live generation progress, which the worker restarted at zero.
				WorkerStatusContent->SetProgressFraction(Worker.GetProgress());
			}
			return;
		}

		if (!WorkerStatusNotification.IsValid())
		{
			WorkerStatusContent = MakeShared<FAnimGenOfflineWorkerStatusContent>(Editor.GetLoadPhaseNotificationTitle());
			FNotificationInfo Info(WorkerStatusContent);
			Info.bFireAndForget = false;
			WorkerStatusNotification = FSlateNotificationManager::Get().AddNotification(Info);
			if (WorkerStatusNotification.IsValid())
			{
				WorkerStatusNotification->SetCompletionState(SNotificationItem::CS_Pending);
			}
		}

		// Content is guaranteed here: either it was just created above or it survived from the last tick.
		if (!WorkerStatusNotification.IsValid())
		{
			return;
		}

		// The composed one-line status header, including the live byte detail.
		WorkerStatusContent->SetStatus(GetGenerationStatusText());

		// The worker reports its own byte-driven load progress through the shared progress slot, so the
		// bar shows the real value. While it is still zero the indeterminate marquee plays instead.
		const float LoadProgress = Worker.GetProgress();
		WorkerStatusContent->SetProgressFraction(LoadProgress > 0.0f
			? TOptional<float>(LoadProgress)
			: TOptional<float>());

		if (WorkerStatusNotificationCode != StatusCode)
		{
			WorkerStatusNotificationCode = StatusCode;

			// A load phase entered from the generating fallback retitles back to the load title.
			WorkerStatusContent->SetTitle(Editor.GetLoadPhaseNotificationTitle());
		}
	}

	void FAnimGenOfflineGenerationManager::DismissWorkerStatusNotification(bool bPhaseFinished)
	{
		WorkerStatusNotificationCode = 0;
		WorkerStatusLoadFinishedTimeSeconds = 0.0;
		// The notification item keeps the content alive through its fadeout.
		WorkerStatusContent.Reset();
		if (!WorkerStatusNotification.IsValid())
		{
			return;
		}
		WorkerStatusNotification->SetCompletionState(bPhaseFinished
			? SNotificationItem::CS_Success
			: SNotificationItem::CS_None);
		WorkerStatusNotification->ExpireAndFadeout();
		WorkerStatusNotification.Reset();
	}

	void FAnimGenOfflineGenerationManager::ClearActive()
	{
		ActiveWorker = nullptr;
		ActiveInput = FAnimGenOfflineInferenceInput();
		ActiveEditor.Reset();
		ActiveGenerationMesh.Reset();
		ActiveRetarget.Reset();
		ActiveSection = nullptr;
		ActiveSequencer = nullptr;
		bActiveInteractive = false;
		bActiveViewResult = false;
		bActiveCancellationRequested = false;
		ActiveCancelOutcome = EAnimGenOfflineRequestOutcome::Canceled;
		ActiveInputEditSerial = 0;
		ActiveCharacterIdentity.Reset();
		ActiveControlRigModeSerial = 0;
		ActiveBatch.Reset();
	}

	void FAnimGenOfflineGenerationManager::NotifyRequestFinished(const UAnimGenOfflineGeneratorSection* Section,
	                                                             EAnimGenOfflineRequestOutcome Outcome,
	                                                             const FString& ErrorMessage)
	{
		if (Section == nullptr || !RequestFinishedEvent.IsBound())
		{
			return;
		}

		FAnimGenOfflineRequestResult Result;
		Result.Section = Section;
		Result.Outcome = Outcome;
		Result.ErrorMessage = ErrorMessage;
		RequestFinishedEvent.Broadcast(Result);
	}

	void FAnimGenOfflineGenerationManager::AccountBatchJobFinished(const TSharedPtr<FBatchState>& Batch,
	                                                               bool bSucceeded,
	                                                               const TRange<FFrameNumber>& SucceededRange)
	{
		if (!Batch.IsValid())
		{
			return;
		}

		Batch->NumRemaining--;
		if (bSucceeded)
		{
			Batch->NumSucceeded++;
			Batch->PlayRange = TRange<FFrameNumber>::Hull(Batch->PlayRange, SucceededRange);
		}
		else
		{
			Batch->NumFailed++;
		}

		if (Batch->NumRemaining <= 0)
		{
			FinishBatch(*Batch);
		}
		else
		{
			UpdateBatchProgressNotification(*Batch);
		}
	}

	void FAnimGenOfflineGenerationManager::AccountBatchJobSuperseded(const TSharedPtr<FBatchState>& Batch)
	{
		if (!Batch.IsValid())
		{
			return;
		}

		Batch->bHadSupersededJobs = true;
		Batch->NumTotal--;
		Batch->NumRemaining--;

		if (Batch->NumRemaining <= 0)
		{
			FinishBatch(*Batch);
		}
		else
		{
			UpdateBatchProgressNotification(*Batch);
		}
	}

	void FAnimGenOfflineGenerationManager::UpdateBatchProgressNotification(FBatchState& Batch) const
	{
		if (!Batch.ProgressNotification.IsValid() || !Batch.ProgressContent.IsValid())
		{
			return;
		}

		const int32 NumDone = Batch.NumTotal - Batch.NumRemaining;
		const float CurrentProgress = ActiveBatch.Get() == &Batch ? GetActiveProgress() : 0.0f;
		const float TotalProgress = Batch.NumTotal > 0
			? (static_cast<float>(NumDone) + CurrentProgress) / static_cast<float>(Batch.NumTotal)
			: 0.0f;

		Batch.ProgressContent->SetTitle(MakeBatchProgressText(Batch));
		Batch.ProgressContent->SetShowTotalProgress(Batch.NumTotal > 1);
		Batch.ProgressContent->SetProgress(TotalProgress, CurrentProgress);
		UpdateBatchPhaseNotification(Batch);
	}

	void FAnimGenOfflineGenerationManager::UpdateBatchPhaseNotification(FBatchState& Batch) const
	{
		if (!Batch.ProgressNotification.IsValid() || !Batch.ProgressContent.IsValid())
		{
			return;
		}

		const bool bRetargetPhase = State == EState::Retargeting;
		const bool bShowTotalProgress = Batch.NumTotal > 1;
		const int32 StatusCode = State == EState::Running && ActiveWorker != nullptr
			? ActiveWorker->GetStatusCode()
			: INDEX_NONE;
		const bool bShowLoadStatus = State == EState::Running && StatusCode != 0 && ActiveEditor.IsValid()
			&& ActiveEditor->ShouldShowStatusAsNotification(StatusCode)
			&& !ActiveEditor->GetStatusText(StatusCode).IsEmpty();
		if (Batch.bHasDisplayedPhase &&
			Batch.DisplayedPhaseJobSerial == ActiveJobSerial &&
			Batch.DisplayedPhaseStatusCode == StatusCode &&
			Batch.bDisplayedRetargetPhase == bRetargetPhase &&
			Batch.bDisplayedTotalProgress == bShowTotalProgress &&
			!bShowLoadStatus)
		{
			return;
		}

		Batch.DisplayedPhaseJobSerial = ActiveJobSerial;
		Batch.DisplayedPhaseStatusCode = StatusCode;
		Batch.bDisplayedRetargetPhase = bRetargetPhase;
		Batch.bDisplayedTotalProgress = bShowTotalProgress;
		Batch.bHasDisplayedPhase = true;
		const bool bInitializing = State == EState::Running && StatusCode == FAnimGenOfflineWorkerProcess::InitializingStatusCode;
		Batch.ProgressContent->SetShowCurrentProgress(!bInitializing);
		Batch.ProgressContent->SetStatus(bShowLoadStatus ? GetGenerationStatusText() : GetGenerationPhaseText(), bShowTotalProgress);
	}

	FText FAnimGenOfflineGenerationManager::MakeBatchProgressText(const FBatchState& Batch)
	{
		if (Batch.NumTotal == 1)
		{
			return LOCTEXT("SingleAnimationProgressText", "Generating animation");
		}

		const int32 NumDone = Batch.NumTotal - Batch.NumRemaining;
		return FText::Format(LOCTEXT("BatchProgressText", "Generating animations ({0} of {1})"),
			FMath::Min(NumDone + 1, Batch.NumTotal),
			Batch.NumTotal);
	}

	void FAnimGenOfflineGenerationManager::FinishBatch(FBatchState& Batch)
	{
		if (Batch.ProgressNotification.IsValid())
		{
			const bool bSucceeded = !Batch.bHadSupersededJobs && Batch.NumTotal > 0 && Batch.NumSucceeded == Batch.NumTotal;
			Batch.ProgressNotification->SetCompletionState(bSucceeded ? SNotificationItem::CS_Success : SNotificationItem::CS_None);
			Batch.ProgressNotification->ExpireAndFadeout();
			Batch.ProgressNotification.Reset();
			Batch.ProgressContent.Reset();
		}

		// Newer requests took over every job, so their reports own the results now.
		if (Batch.NumTotal <= 0)
		{
			return;
		}

		// Apply the rewind/play-range/focus/zoom settings once for the whole batch, spanning the
		// hull of every successfully generated section.
		const TSharedPtr<ISequencer> Sequencer = Batch.Sequencer.Pin();
		if (Batch.NumSucceeded > 0 && Sequencer.IsValid())
		{
			FAnimGenOfflineEditorHelpers::ApplyPostGenerationViewSettings(*Sequencer, Batch.PlayRange);
		}

		const double TotalTimePassed = FPlatformTime::Seconds() - Batch.StartTime;

		FAnimGenOfflineResultsReport Report;
		Report.Header = LOCTEXT("BatchReportHeader", "Animation generation results:");
		Report.DetailLine = FText::Format(LOCTEXT("BatchTimeMessage", "Time Taken: {0} (HH:MM:SS)"),
			FText::FromString(FAnimGenOfflineHelpers::SecondsToTimeString(TotalTimePassed)));
		Report.SeeLogText = LOCTEXT("BatchFailedSeeLog", "See log for more details about failed ones.");
		Report.NumTotal = Batch.NumTotal;
		Report.NumSucceeded = Batch.NumSucceeded;
		Report.NumFailed = Batch.NumFailed;

		// The report always fades out on its own, after the user-configurable duration.
		Report.NotificationDuration = GetDefault<UAnimGenOfflineEditorSettings>()->GetGenerationResultsNotificationDuration();
		ShowResultsReport(Report);
	}
}

#undef LOCTEXT_NAMESPACE
