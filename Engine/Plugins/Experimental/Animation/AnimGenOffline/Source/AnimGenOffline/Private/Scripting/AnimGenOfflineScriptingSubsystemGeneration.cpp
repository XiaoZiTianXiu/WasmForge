// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineScriptingSubsystem.h"

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameTime.h"
#include "Misc/PackageName.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "ReferenceSkeleton.h"
#include "ScopedTransaction.h"
#include "Scripting/AnimGenOfflineScriptingSectionHelpers.h"
#include "Scripting/AnimGenOfflineScriptingUtils.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineScriptingSubsystem"

namespace UE::AnimGenOffline::Scripting::GenerationHelpers
{
	// A display frame this close to a generated frame reads that frame without interpolating.
	constexpr double KeyPositionTolerance = 1.0e-4;

	// Peak speed is measured over this long, so one noisy frame does not count as the top speed.
	constexpr double PeakSpeedWindowSeconds = 0.25;

	// The glide check. The root moves above GlideMinRootSpeed in cm per second, and a stretch of GlideMinSeconds or more in which
	// neither foot plants gets a warning. Real steps plant a foot every few tenths of a second.
	constexpr double GlideMinRootSpeed = 50.0;
	constexpr double GlideMinSeconds = 1.0;

	// A foot plants while it is slower than the larger of the floor and the factor times the root speed. A planted foot steps once it
	// is faster than the larger of the swing floor and the swing factor times the root speed.
	constexpr double PlantedFootSpeedFloor = 20.0;
	constexpr double PlantedFootSpeedFactor = 0.6;
	constexpr double SwingFootSpeedFloor = 40.0;
	constexpr double SwingFootSpeedFactor = 1.2;

	// How one section of a generation report ended. Pending sections are still queued or running.
	enum class ESectionStatus : uint8
	{
		Pending,
		Generated,
		UpToDate,
		Blocked,
		Failed,
		Canceled,
	};

	const TCHAR* LexToString(ESectionStatus Status)
	{
		switch (Status)
		{
		case ESectionStatus::Generated:
			return TEXT("generated");
		case ESectionStatus::UpToDate:
			return TEXT("up_to_date");
		case ESectionStatus::Blocked:
			return TEXT("blocked");
		case ESectionStatus::Failed:
			return TEXT("failed");
		case ESectionStatus::Canceled:
			return TEXT("canceled");
		default:
			return TEXT("pending");
		}
	}

	ESectionStatus ToSectionStatus(EAnimGenOfflineRequestOutcome Outcome)
	{
		switch (Outcome)
		{
		case EAnimGenOfflineRequestOutcome::Succeeded:
			return ESectionStatus::Generated;
		case EAnimGenOfflineRequestOutcome::Blocked:
			return ESectionStatus::Blocked;
		case EAnimGenOfflineRequestOutcome::Canceled:
		case EAnimGenOfflineRequestOutcome::Superseded:
			return ESectionStatus::Canceled;
		default:
			return ESectionStatus::Failed;
		}
	}

	// idle, queued, running or retargeting for a section, or for the whole queue when Section is null.
	const TCHAR* GetStateName(const FAnimGenOfflineGenerationManager& Manager, const UAnimGenOfflineGeneratorSection* Section)
	{
		const UAnimGenOfflineGeneratorSection* ActiveSection = Manager.GetActiveSection();
		if (ActiveSection && (!Section || ActiveSection == Section))
		{
			return Manager.IsRetargeting() ? TEXT("retargeting") : TEXT("running");
		}
		const bool bWaiting = Section ? Manager.IsGeneratingFor(Section) : Manager.IsBusy();
		return bWaiting ? TEXT("queued") : TEXT("idle");
	}

	// The stage of the generation of a section in generator neutral words, or of the whole queue when Section is null.
	const TCHAR* GetStageName(const FAnimGenOfflineGenerationManager& Manager, const UAnimGenOfflineGeneratorSection* Section)
	{
		return LexToString(Manager.GetGenerationStage(Section));
	}

	bool HasGeneratedAnimation(const UAnimGenOfflineGeneratorSection& Section)
	{
		return Section.GetFrameData().IsValid() && Section.GetAnimSequence() != nullptr;
	}

	// The fields that describe the generated animation of a section, shared by the report and the status.
	void AddAnimationFields(FJsonObject& Json, const UAnimGenOfflineGeneratorSection* Section)
	{
		const bool bHasAnimation = Section && HasGeneratedAnimation(*Section);
		Json.SetBoolField(TEXT("has_animation"), bHasAnimation);
		Json.SetField(TEXT("anim_sequence"), MakeJsonObjectPath(bHasAnimation && Section ? Section->GetAnimSequence() : nullptr));
		Json.SetNumberField(TEXT("num_frames"), bHasAnimation && Section ? Section->GetFrameData().GetNumFrames() : 0);
		Json.SetNumberField(TEXT("frame_rate"), bHasAnimation && Section ? Section->GetFrameData().GetFrameRate().AsDecimal() : 0.0);
		Json.SetNumberField(TEXT("num_variations"), Section ? Section->GetNumGeneratedVariations() : 0);
		Json.SetNumberField(TEXT("active_variation"), Section ? Section->GetActiveVariationIndex() : 0);
		Json.SetBoolField(TEXT("needs_regenerate"), Section && Section->GetNeedsRegenerate());
	}

	FString MakePlainErrorText(const FString& Message)
	{
		return Message.Replace(TEXT("**"), TEXT("")).TrimStartAndEnd();
	}

	struct FSectionJob
	{
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
		FString SectionPath;

		// Taken when the job starts, so the report names the character also when the section went away meanwhile.
		SectionHelpers::FSectionIdentity Identity;
		ESectionStatus Status = ESectionStatus::Pending;
		FString Error;
		double StartTimeSeconds = 0.0;
		double Seconds = 0.0;

		// Consecutive ticks the manager no longer knew the pending section, see FGenerationTracker::Tick.
		int32 NumIdleTicks = 0;
		bool bStarted = false;

		// Whether the call of this report asked the manager for the job. A job the call only joined belongs to someone else.
		bool bQueuedByCall = false;
	};

	struct FPendingReport
	{
		TStrongObjectPtr<UAsyncFunctionResultString> Result;
		TArray<FSectionJob> Jobs;
		double StartTimeSeconds = 0.0;

		// FPlatformTime::Seconds() after which the report completes with its jobs still running, or zero for no limit.
		double DeadlineSeconds = 0.0;
	};

	struct FLastResult
	{
		ESectionStatus Status = ESectionStatus::Pending;
		FString Error;
		double TimeSeconds = 0.0;
	};

	// The motion summary of the whole generated animation of a section, or null when the section has none that can be read.
	TSharedPtr<FJsonObject> MakeWholeMotionSummaryJson(const UAnimGenOfflineGeneratorSection* Section);

	// The facts the generator of a section reports about itself, or null when it reports none. Facts of one generator class are asked
	// for once per report and kept in InOutFactsByClass.
	TSharedRef<FJsonValue> MakeGeneratorFactsJson(UAnimGenOfflineGeneratorSection* Section, TArray<TPair<const UClass*, TSharedRef<FJsonValue>>>& InOutFactsByClass)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section ? Section->GetPoseGenerator() : nullptr;
		if (!Generator)
		{
			return MakeShared<FJsonValueNull>();
		}
		const UClass* GeneratorClass = Generator->GetClass();
		for (const TPair<const UClass*, TSharedRef<FJsonValue>>& FactsOfClass : InOutFactsByClass)
		{
			if (FactsOfClass.Key == GeneratorClass)
			{
				return FactsOfClass.Value;
			}
		}
		const UAnimGenOfflinePoseGeneratorEditor* Editor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Generator);
		const TSharedRef<FJsonObject> Facts = MakeShared<FJsonObject>();
		const TSharedRef<FJsonValue> FactsValue = Editor && Editor->AddGenerationReportFacts(*Facts)
			? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueObject>(Facts)) : StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNull>());
		InOutFactsByClass.Emplace(GeneratorClass, FactsValue);
		return FactsValue;
	}

	FString MakeReportJson(const FPendingReport& Report, const FAnimGenOfflineGenerationManager* Manager)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		int32 NumByStatus[6] = {0, 0, 0, 0, 0, 0};
		TArray<TSharedPtr<FJsonValue>> SectionValues;
		SectionValues.Reserve(Report.Jobs.Num());
		TArray<TPair<const UClass*, TSharedRef<FJsonValue>>> FactsByClass;
		for (const FSectionJob& Job : Report.Jobs)
		{
			++NumByStatus[static_cast<int32>(Job.Status)];
			const UAnimGenOfflineGeneratorSection* Section = Job.Section.Get();
			const TSharedRef<FJsonObject> SectionJson = MakeShared<FJsonObject>();
			SectionJson->SetStringField(TEXT("section"), Job.SectionPath);
			SectionHelpers::SetSectionIdentityFields(*SectionJson, Job.Identity);
			const bool bPending = Job.Status == ESectionStatus::Pending;
			SectionJson->SetStringField(TEXT("status"), bPending && Manager ? GetStateName(*Manager, Section) : LexToString(Job.Status));
			SectionJson->SetStringField(TEXT("stage"), bPending && Manager ? GetStageName(*Manager, Section) : TEXT("idle"));
			SectionJson->SetStringField(TEXT("error"), Job.Error);
			AddAnimationFields(*SectionJson, Section);
			SectionJson->SetNumberField(TEXT("seconds"), bPending ? FPlatformTime::Seconds() - Job.StartTimeSeconds : Job.Seconds);

			// A section that holds a current animation reports how it moves, so a script needs no second call to read that.
			const bool bHasCurrentAnimation = Job.Status == ESectionStatus::Generated || Job.Status == ESectionStatus::UpToDate;
			const TSharedPtr<FJsonObject> MotionSummary = bHasCurrentAnimation ? MakeWholeMotionSummaryJson(Section) : nullptr;
			const TArray<TSharedPtr<FJsonValue>>* MotionWarnings = nullptr;
			if (MotionSummary.IsValid())
			{
				SectionJson->SetObjectField(TEXT("motion_summary"), MotionSummary);
				MotionSummary->TryGetArrayField(TEXT("motion_warnings"), MotionWarnings);
			}
			else
			{
				SectionJson->SetField(TEXT("motion_summary"), MakeShared<FJsonValueNull>());
			}

			// The warnings about the generated motion, such as a glide, also stand at the top so a script sees them without opening the summary.
			SectionJson->SetArrayField(TEXT("motion_warnings"), MotionWarnings ? *MotionWarnings : TArray<TSharedPtr<FJsonValue>>());

			// What the generator says about itself once the job ended, such as where its model runs, so no status call is needed after it.
			SectionJson->SetField(TEXT("generator_facts"), bPending ? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNull>())
				: MakeGeneratorFactsJson(Job.Section.Get(), FactsByClass));
			SectionValues.Add(MakeShared<FJsonValueObject>(SectionJson));
		}
		const int32 NumPending = NumByStatus[static_cast<int32>(ESectionStatus::Pending)];
		Json->SetBoolField(TEXT("completed"), NumPending == 0);
		Json->SetNumberField(TEXT("seconds"), FPlatformTime::Seconds() - Report.StartTimeSeconds);
		Json->SetNumberField(TEXT("num_generated"), NumByStatus[static_cast<int32>(ESectionStatus::Generated)]);
		Json->SetNumberField(TEXT("num_up_to_date"), NumByStatus[static_cast<int32>(ESectionStatus::UpToDate)]);
		Json->SetNumberField(TEXT("num_blocked"), NumByStatus[static_cast<int32>(ESectionStatus::Blocked)]);
		Json->SetNumberField(TEXT("num_failed"), NumByStatus[static_cast<int32>(ESectionStatus::Failed)]);
		Json->SetNumberField(TEXT("num_canceled"), NumByStatus[static_cast<int32>(ESectionStatus::Canceled)]);
		Json->SetNumberField(TEXT("num_pending"), NumPending);
		Json->SetArrayField(TEXT("sections"), SectionValues);
		return JsonToString(Json);
	}

	// Completes pending script results when the generation manager reports how their jobs ended or their wait limit passes.
	// The scripting subsystem owns the one instance and shuts it down. It never drives generation itself.
	class FGenerationTracker : public TSharedFromThis<FGenerationTracker>
	{
	public:
		FGenerationTracker() = default;
		FGenerationTracker(const FGenerationTracker&) = delete;
		FGenerationTracker& operator=(const FGenerationTracker&) = delete;

		~FGenerationTracker()
		{
			StopListening();
		}

		// Starts recording how jobs end. Called by every function that reads or starts a generation.
		void Listen(FAnimGenOfflineGenerationManager& Manager)
		{
			if (BoundManager == &Manager || bIsShutDown)
			{
				return;
			}
			BoundManager = &Manager;
			RequestFinishedHandle = Manager.OnRequestFinished().AddRaw(this, &FGenerationTracker::HandleRequestFinished);
		}

		// Ends every pending report so no script keeps waiting, then stops the ticker and the manager callback.
		// A report that arrives afterwards ends at once.
		void Shutdown()
		{
			bIsShutDown = true;

			// Completing a result runs its listeners, which must not find the list being walked.
			TArray<FPendingReport> EndedReports = MoveTemp(Reports);
			Reports.Reset();
			for (FPendingReport& Report : EndedReports)
			{
				CancelPendingJobs(Report, TEXT("the scripting subsystem shut down before the generation finished"));
				Complete(Report);
			}
			LastResults.Empty();
			StopListening();
		}

		void Add(FPendingReport&& Report)
		{
			if (bIsShutDown)
			{
				CancelPendingJobs(Report, TEXT("the scripting subsystem shut down before the generation finished"));
			}
			if (!HasPendingJob(Report))
			{
				Complete(Report);
				return;
			}
			Reports.Add(MoveTemp(Report));
			if (!LogCapture.IsValid())
			{
				LogCapture = MakeUnique<FScopedLogCapture>(LogAnimGenOffline.GetCategoryName());
			}
			if (!TickHandle.IsValid())
			{
				TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FGenerationTracker::Tick));
			}
		}

		// Remembers how the last generation of a section ended, also one that never waited in the queue of the manager.
		void RecordResult(const UAnimGenOfflineGeneratorSection* Section, ESectionStatus Status, const FString& Error)
		{
			if (!Section || bIsShutDown)
			{
				return;
			}
			if (LastResults.Num() >= MaxNumLastResults)
			{
				for (auto ResultIt = LastResults.CreateIterator(); ResultIt; ++ResultIt)
				{
					if (!ResultIt.Key().IsValid())
					{
						ResultIt.RemoveCurrent();
					}
				}
			}
			FLastResult& LastResult = LastResults.FindOrAdd(TWeakObjectPtr<const UAnimGenOfflineGeneratorSection>(Section));
			LastResult.Status = Status;
			LastResult.Error = Error;
			LastResult.TimeSeconds = FPlatformTime::Seconds();
		}

		const FLastResult* FindLastResult(const UAnimGenOfflineGeneratorSection* Section) const
		{
			return LastResults.Find(TWeakObjectPtr<const UAnimGenOfflineGeneratorSection>(Section));
		}

	private:
		// Removes the ticker, the log capture and the callback on the manager. Touches no UObject.
		void StopListening()
		{
			LogCapture.Reset();
			if (TickHandle.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
				TickHandle.Reset();
			}
			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (Manager && Manager == BoundManager && RequestFinishedHandle.IsValid())
			{
				Manager->OnRequestFinished().Remove(RequestFinishedHandle);
			}
			RequestFinishedHandle.Reset();
			BoundManager = nullptr;
		}

		static bool HasPendingJob(const FPendingReport& Report)
		{
			for (const FSectionJob& Job : Report.Jobs)
			{
				if (Job.Status == ESectionStatus::Pending)
				{
					return true;
				}
			}
			return false;
		}

		static void Settle(FSectionJob& Job, ESectionStatus Status, const FString& Error)
		{
			Job.Status = Status;
			Job.Error = Error;
			Job.Seconds = FPlatformTime::Seconds() - Job.StartTimeSeconds;
		}

		static void CancelPendingJobs(FPendingReport& Report, const TCHAR* Reason)
		{
			for (FSectionJob& Job : Report.Jobs)
			{
				if (Job.Status == ESectionStatus::Pending)
				{
					Settle(Job, ESectionStatus::Canceled, Reason);
				}
			}
		}

		static void Complete(const FPendingReport& Report)
		{
			UAsyncFunctionResultString* Result = Report.Result.Get();
			if (!Result)
			{
				return;
			}
			Result->SetValue(MakeReportJson(Report, FAnimGenOfflineModule::GetGenerationManager()));
		}

		// Whether a report that is still waiting has a pending job for the section.
		bool IsAwaited(const UAnimGenOfflineGeneratorSection* Section) const
		{
			for (const FPendingReport& Report : Reports)
			{
				for (const FSectionJob& Job : Report.Jobs)
				{
					if (Job.Status == ESectionStatus::Pending && Job.Section.Get() == Section)
					{
						return true;
					}
				}
			}
			return false;
		}

		void HandleRequestFinished(const FAnimGenOfflineRequestResult& RequestResult)
		{
			const UAnimGenOfflineGeneratorSection* Section = RequestResult.Section.Get();
			const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (!Section || !Manager)
			{
				return;
			}

			// A canceled job whose section was requested again is still queued, so its real result comes later.
			const bool bSucceeded = RequestResult.Outcome == EAnimGenOfflineRequestOutcome::Succeeded;
			if (!bSucceeded && Manager->IsGeneratingFor(Section))
			{
				return;
			}

			FString Error;
			if (!bSucceeded)
			{
				Error = MakePlainErrorText(RequestResult.ErrorMessage);
				if (Error.IsEmpty() && RequestResult.Outcome == EAnimGenOfflineRequestOutcome::Canceled)
				{
					Error = TEXT("the generation was canceled before it finished");
				}
				else if (Error.IsEmpty() && RequestResult.Outcome == EAnimGenOfflineRequestOutcome::Superseded)
				{
					Error = TEXT("the job was dropped because the section inputs or its character changed while it ran");
				}
				else if (Error.IsEmpty() && RequestResult.Outcome == EAnimGenOfflineRequestOutcome::Blocked)
				{
					Error = FString::Printf(TEXT("generation is blocked: %s"), *Section->GetGenerationWarningText().ToString());
				}
				else if (Error.IsEmpty() && RequestResult.Outcome == EAnimGenOfflineRequestOutcome::Failed)
				{
					Error = LogCapture.IsValid() ? LogCapture->GetSummary() : FString();
					if (Error.IsEmpty())
					{
						Error = TEXT("generation failed without an error message, see LogAnimGenOffline in the Output Log");
					}
				}
			}

			const ESectionStatus Status = ToSectionStatus(RequestResult.Outcome);
			for (FPendingReport& Report : Reports)
			{
				for (FSectionJob& Job : Report.Jobs)
				{
					if (Job.Status == ESectionStatus::Pending && Job.Section.Get() == Section)
					{
						Settle(Job, Status, Error);
					}
				}
			}
			RecordResult(Section, Status, Error);

			// Lines logged from here on belong to the next job.
			if (LogCapture.IsValid())
			{
				LogCapture = MakeUnique<FScopedLogCapture>(LogAnimGenOffline.GetCategoryName());
			}
		}

		bool Tick(float DeltaTime)
		{
			// Completing a result runs its listeners, which may shut the subsystem down and with it release this tracker.
			const TSharedRef<FGenerationTracker> KeepAlive = AsShared();
			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			const double CurrentTimeSeconds = FPlatformTime::Seconds();

			// The reports that end leave the list before any of them completes, so a listener that starts a generation
			// or shuts the tracker down never changes a list that is being walked.
			TArray<FPendingReport> FinishedReports;
			TArray<FPendingReport> CanceledReports;
			for (int32 ReportIndex = Reports.Num() - 1; ReportIndex >= 0; --ReportIndex)
			{
				FPendingReport& Report = Reports[ReportIndex];
				for (FSectionJob& Job : Report.Jobs)
				{
					if (Job.Status != ESectionStatus::Pending)
					{
						continue;
					}
					const UAnimGenOfflineGeneratorSection* Section = Job.Section.Get();
					if (!Section)
					{
						Settle(Job, ESectionStatus::Failed, TEXT("the section was deleted while it was generating"));
						continue;
					}
					if (!Manager)
					{
						Settle(Job, ESectionStatus::Failed, TEXT("the AnimGenOffline module was unloaded while the section was generating"));
						continue;
					}
					if (Manager->IsGeneratingFor(Section))
					{
						Job.NumIdleTicks = 0;
						if (!Job.bStarted && Manager->GetActiveSection() == Section)
						{
							Job.bStarted = true;
							Job.StartTimeSeconds = CurrentTimeSeconds;
						}
						continue;
					}

					// The manager always reports how a job ends. This only keeps a missed report from waiting forever.
					if (++Job.NumIdleTicks >= MaxNumIdleTicks)
					{
						Settle(Job, ESectionStatus::Failed, TEXT("the generation request ended without reporting a result"));
					}
				}

				const UAsyncFunctionResultString* Result = Report.Result.Get();
				const bool bCanceled = Result && Result->IsCanceled();
				const bool bStopWaiting = !Result || (Report.DeadlineSeconds > 0.0 && CurrentTimeSeconds >= Report.DeadlineSeconds);
				if (bCanceled)
				{
					CanceledReports.Add(MoveTemp(Report));
					Reports.RemoveAt(ReportIndex);
				}
				else if (bStopWaiting || !HasPendingJob(Report))
				{
					FinishedReports.Add(MoveTemp(Report));
					Reports.RemoveAt(ReportIndex);
				}
			}

			// A call that was canceled takes the jobs it asked for with it, except the ones another call still waits for.
			// A job it only joined was started by someone else and goes on.
			for (FPendingReport& Report : CanceledReports)
			{
				for (const FSectionJob& Job : Report.Jobs)
				{
					const UAnimGenOfflineGeneratorSection* Section = Job.Section.Get();
					if (Job.Status == ESectionStatus::Pending && Job.bQueuedByCall && Section && Manager && !IsAwaited(Section))
					{
						Manager->CancelRequestsFor(Section);
					}
				}
				CancelPendingJobs(Report, TEXT("the call that waited for this generation was canceled"));
				if (UAsyncFunctionResultString* Result = Report.Result.Get())
				{
					Result->SetError(UE::AsyncFunctionResult::CancelError);
				}
			}
			for (const FPendingReport& Report : FinishedReports)
			{
				Complete(Report);
			}

			if (bIsShutDown)
			{
				return false;
			}
			if (Reports.IsEmpty())
			{
				LogCapture.Reset();
				TickHandle.Reset();
				return false;
			}
			return true;
		}

		static constexpr int32 MaxNumIdleTicks = 3;
		static constexpr int32 MaxNumLastResults = 256;

		TArray<FPendingReport> Reports;
		TMap<TWeakObjectPtr<const UAnimGenOfflineGeneratorSection>, FLastResult> LastResults;

		// Warnings and errors logged while the current job runs, quoted when a job fails without a worker message.
		TUniquePtr<FScopedLogCapture> LogCapture;
		FTSTicker::FDelegateHandle TickHandle;
		FDelegateHandle RequestFinishedHandle;
		const FAnimGenOfflineGenerationManager* BoundManager = nullptr;
		bool bIsShutDown = false;
	};

	FAnimGenOfflineGenerationManager* GetListeningManager(FGenerationTracker& Tracker, FString& OutError)
	{
		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (!Manager)
		{
			OutError = TEXT("the AnimGenOffline generation manager is not available");
			return nullptr;
		}
		Tracker.Listen(*Manager);
		return Manager;
	}

	// Why a section cannot generate right now, or true with the editor object that will run the generation.
	bool CanGenerate(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, UAnimGenOfflinePoseGeneratorEditor*& OutEditor,
		FString& OutReason)
	{
		OutEditor = nullptr;
		UAnimGenOfflinePoseGenerator* PoseGenerator = Section.GetPoseGenerator();
		if (!PoseGenerator)
		{
			OutReason = TEXT("the section has no pose generator, set one on the section first");
			return false;
		}
		Section.UpdateGenerationWarnings();
		if (!Section.CanGenerateAnimation())
		{
			OutReason = FString::Printf(TEXT("generation is blocked: %s"), *Section.GetGenerationWarningText().ToString());
			return false;
		}
		UAnimGenOfflinePoseGeneratorEditor* Editor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(PoseGenerator);
		if (!Editor)
		{
			OutReason = FString::Printf(TEXT("no editor is registered for the pose generator class %s"), *PoseGenerator->GetClass()->GetName());
			return false;
		}
		FScopedLogCapture LogCapture;
		if (!Editor->ResolveGenerationMesh(Sequencer))
		{
			OutReason = FString::Printf(TEXT("the character has no usable skeletal mesh. %s"), *LogCapture.GetSummary());
			return false;
		}
		OutEditor = Editor;
		return true;
	}

	// Runs a generator that cannot generate in the background, inline as the Generate button of the section does.
	void GenerateInline(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FSectionJob& Job)
	{
		const UAnimSequence* PreviousAnimSequence = Section.GetAnimSequence();
		FScopedLogCapture LogCapture;
		{
			const TGuardValue<bool> SilentGuard(GIsSilent, true);
			const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
			FAnimGenOfflineEditorHelpers::GenerateAnimation(Sequencer, Section);
		}

		// Every successful bake publishes a new sequence object, a failed one keeps the previous object.
		const bool bGenerated = Section.GetAnimSequence() != PreviousAnimSequence && HasGeneratedAnimation(Section);
		FString Error;
		if (!bGenerated)
		{
			Error = LogCapture.GetSummary();
			if (Error.IsEmpty())
			{
				Error = TEXT("generation failed without an error message, see LogAnimGenOffline in the Output Log");
			}
		}
		Job.Status = bGenerated ? ESectionStatus::Generated : ESectionStatus::Failed;
		Job.Error = Error;
		Job.Seconds = FPlatformTime::Seconds() - Job.StartTimeSeconds;
	}

	UAsyncFunctionResultString* StartGeneration(FGenerationTracker& Tracker, const TCHAR* FunctionName,
		TConstArrayView<UAnimGenOfflineGeneratorSection*> Sections, bool bForce, float MaxWaitSeconds)
	{
		using namespace UE::AsyncFunctionResult;

		const auto MakeError = [FunctionName](const FString& Error)
			{
				return MakeErrorResult<UAsyncFunctionResultString>(FString::Printf(TEXT("%s: %s"), FunctionName, *Error));
			};

		if (Sections.IsEmpty())
		{
			return MakeError(TEXT("no sections were given, pass at least one Generated Animation section"));
		}

		FString Error;
		TArray<UAnimGenOfflineGeneratorSection*> UniqueSections;
		UniqueSections.Reserve(Sections.Num());
		ULevelSequence* Sequence = nullptr;
		for (int32 SectionIndex = 0; SectionIndex < Sections.Num(); ++SectionIndex)
		{
			UAnimGenOfflineGeneratorSection* Section = Sections[SectionIndex];
			if (!Section || !ValidateGeneratorSection(Section, Error))
			{
				return MakeError(FString::Printf(TEXT("section %d is not usable: %s"), SectionIndex, Section ? *Error : TEXT("it is null")));
			}
			ULevelSequence* SectionSequence = FindLevelSequence(Section);
			if (Sequence && SectionSequence != Sequence)
			{
				return MakeError(TEXT("the sections belong to different level sequences, call this once per sequence"));
			}
			Sequence = SectionSequence;
			UniqueSections.AddUnique(Section);
		}

		const TSharedPtr<ISequencer> Sequencer = OpenSequencer(Sequence, Error);
		if (!Sequencer.IsValid())
		{
			return MakeError(Error);
		}
		FAnimGenOfflineGenerationManager* Manager = GetListeningManager(Tracker, Error);
		if (!Manager)
		{
			return MakeError(Error);
		}

		FPendingReport Report;
		Report.Result.Reset(NewObject<UAsyncFunctionResultString>());
		Report.StartTimeSeconds = FPlatformTime::Seconds();
		Report.DeadlineSeconds = MaxWaitSeconds > 0.0f ? Report.StartTimeSeconds + MaxWaitSeconds : 0.0;
		Report.Jobs.Reserve(UniqueSections.Num());

		TArray<UAnimGenOfflineGeneratorSection*> BackgroundSections;
		BackgroundSections.Reserve(UniqueSections.Num());
		for (UAnimGenOfflineGeneratorSection* Section : UniqueSections)
		{
			if (!Section)
			{
				continue;
			}
			FSectionJob& Job = Report.Jobs.AddDefaulted_GetRef();
			Job.Section = Section;
			Job.SectionPath = Section->GetPathName();
			Job.Identity = SectionHelpers::MakeSectionIdentity(*Section);
			Job.StartTimeSeconds = FPlatformTime::Seconds();

			// A job that is queued or runs on the inputs the section has now is waited for as it is. A job that was asked to
			// cancel or that an edit outdated can only end without a result, so the section is requested again below.
			if (!bForce && Manager->IsGeneratingFor(Section) && Manager->IsRequestCurrent(Section))
			{
				continue;
			}
			if (!bForce && !Section->GetNeedsRegenerate())
			{
				Job.Status = ESectionStatus::UpToDate;
				continue;
			}
			UAnimGenOfflinePoseGeneratorEditor* Editor = nullptr;
			if (!Section->HasStartFrame() || !Section->HasEndFrame())
			{
				Job.Status = ESectionStatus::Blocked;
				Job.Error = TEXT("the section has no closed range. Give it a start and an end frame with SetSectionRange first");
			}
			else if (!CanGenerate(*Section, *Sequencer, Editor, Job.Error) || !Editor)
			{
				Job.Status = ESectionStatus::Blocked;
			}
			else if (Editor->SupportsAsyncGeneration())
			{
				BackgroundSections.Add(Section);
				Job.bQueuedByCall = true;
			}
			else
			{
				GenerateInline(*Section, *Sequencer, Job);
			}
			if (Job.Status != ESectionStatus::Pending)
			{
				Tracker.RecordResult(Section, Job.Status, Job.Error);
			}
		}

		if (!BackgroundSections.IsEmpty())
		{
			const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
			Manager->RequestGenerateBatch(BackgroundSections, Sequencer, 0, 0, 0, TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
		}

		// A section the manager did not queue will never report back, so it ends here.
		for (FSectionJob& Job : Report.Jobs)
		{
			const UAnimGenOfflineGeneratorSection* Section = Job.Section.Get();
			if (Job.Status == ESectionStatus::Pending && Section && !Manager->IsGeneratingFor(Section))
			{
				Job.Status = ESectionStatus::Blocked;
				Job.Error = FString::Printf(TEXT("the generation request was not accepted. %s"), *Section->GetGenerationWarningText().ToString());
				Tracker.RecordResult(Section, Job.Status, Job.Error);
			}
		}

		UAsyncFunctionResultString* Result = Report.Result.Get();
		Tracker.Add(MoveTemp(Report));
		return Result;
	}

	// The path a section exports to: its output asset, or its output path text when only that is set.
	FString GetStoredOutputPath(const UAnimGenOfflineGeneratorSection& Section)
	{
		const FSoftObjectPath& OutputAsset = Section.GetExportOutputAssetPath();
		return OutputAsset.IsValid() ? OutputAsset.ToString() : Section.GetOutputAssetPath();
	}

	// GetStoredOutputPath into a string the caller keeps, so a loop over sections does not allocate one per section.
	void GetStoredOutputPath(const UAnimGenOfflineGeneratorSection& Section, FString& OutPath)
	{
		OutPath.Reset();
		const FSoftObjectPath& OutputAsset = Section.GetExportOutputAssetPath();
		if (OutputAsset.IsValid())
		{
			OutputAsset.AppendString(OutPath);
		}
		else
		{
			OutPath.Append(Section.GetOutputAssetPath());
		}
	}

	// Whether the output asset a section stores differs from an object path, in either of the two forms it is stored in.
	bool DiffersFromStoredOutput(const UAnimGenOfflineGeneratorSection& Section, const FString& ObjectPath, FString& ScratchPath)
	{
		ScratchPath.Reset();
		Section.GetExportOutputAssetPath().AppendString(ScratchPath);
		return Section.GetOutputAssetPath() != ObjectPath || ScratchPath != ObjectPath;
	}

	bool SaveAsset(UObject& Asset, FString& OutError)
	{
		UPackage* Package = Asset.GetPackage();
		FString Filename;
		if (!Package || !FPackageName::TryConvertLongPackageNameToFilename(Package->GetName(), Filename, FPackageName::GetAssetPackageExtension()))
		{
			OutError = FString::Printf(TEXT("%s was exported but has no file path to save to"), *Asset.GetPathName());
			return false;
		}
		if (IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename))
		{
			OutError = FString::Printf(TEXT("%s was exported but not saved, because %s is read only. Check the file out or export to another path"),
				*Asset.GetPathName(), *Filename);
			return false;
		}

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		FScopedLogCapture LogCapture;
		if (!UPackage::SavePackage(Package, &Asset, *Filename, SaveArgs))
		{
			OutError = FString::Printf(TEXT("%s was exported but saving %s failed. %s"), *Asset.GetPathName(), *Filename, *LogCapture.GetSummary());
			return false;
		}
		return true;
	}

	// Exports the frame data the section currently holds to ObjectPath through the plugin exporter, without a dialog.
	// bLastFrameIsClosingKey makes the last frame the key that ends the sequence, which is what a range that loops needs.
	UAnimSequence* ExportToPath(UAnimGenOfflineGeneratorSection& Section, const FString& ObjectPath, bool bSave, bool bLastFrameIsClosingKey,
		FString& OutError)
	{
		Section.SetExportOutputAssetPath(FSoftObjectPath(ObjectPath));
		FScopedLogCapture LogCapture;
		bool bExported = false;
		{
			const TGuardValue<bool> SilentGuard(GIsSilent, true);
			const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
			bExported = FAnimGenOfflineEditorHelpers::ExportAnimationSequence(Section, bLastFrameIsClosingKey);
		}
		UAnimSequence* Exported = bExported ? FindObject<UAnimSequence>(nullptr, *ObjectPath) : nullptr;
		if (!Exported)
		{
			OutError = FString::Printf(TEXT("the export to %s failed. %s"), *ObjectPath, *LogCapture.GetSummary());
			return nullptr;
		}
		if (bSave && !SaveAsset(*Exported, OutError))
		{
			return nullptr;
		}
		return Exported;
	}

	// What an export reports about one asset: where it is, whether it is on disk and whether it took the place of an asset.
	TSharedRef<FJsonObject> MakeExportResultJson(const UAnimSequence& Exported, bool bSaved, bool bReplacedExisting)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		const IAnimationDataModel* DataModel = Exported.GetDataModel();
		Json->SetStringField(TEXT("asset"), Exported.GetPathName());
		Json->SetBoolField(TEXT("saved"), bSaved);
		Json->SetBoolField(TEXT("replaced_existing"), bReplacedExisting);
		Json->SetNumberField(TEXT("num_frames"), DataModel ? DataModel->GetNumberOfFrames() : 0);
		Json->SetNumberField(TEXT("num_keys"), DataModel ? DataModel->GetNumberOfKeys() : 0);
		Json->SetNumberField(TEXT("frame_rate"), DataModel ? DataModel->GetFrameRate().AsDecimal() : 0.0);
		Json->SetNumberField(TEXT("duration_seconds"), Exported.GetPlayLength());
		return Json;
	}

	// Checks a section for export and opens its sequence, which the exporter needs to resolve the character.
	bool PrepareExport(UAnimGenOfflineGeneratorSection* Section, FString& OutError)
	{
		const TSharedPtr<ISequencer> Sequencer = OpenSequencerForSection(Section, OutError);
		if (!Sequencer.IsValid() || !Section)
		{
			return false;
		}
		if (!Section->HasStartFrame() || !Section->HasEndFrame())
		{
			OutError = TEXT("the section has no closed range. Give it a start and an end frame with SetSectionRange first");
			return false;
		}
		if (!HasGeneratedAnimation(*Section))
		{
			OutError = MakeNoGeneratedAnimationError();
			return false;
		}
		if (!Section->GetPoseGenerator())
		{
			OutError = TEXT("the section has no pose generator");
			return false;
		}
		return true;
	}

	// Puts the package of a section back to clean when a call that failed was the only thing that marked it dirty.
	struct FScopedSectionDirtyRestore
	{
		explicit FScopedSectionDirtyRestore(const UAnimGenOfflineGeneratorSection& InSection)
			: Package(InSection.GetPackage())
			, bWasDirty(Package && Package->IsDirty())
		{
		}

		void RestoreUnchanged() const
		{
			if (Package && !bWasDirty)
			{
				Package->SetDirtyFlag(false);
			}
		}

		UPackage* Package = nullptr;
		bool bWasDirty = false;
	};

	// Puts the export output of a section back when a function only borrowed it for other asset paths.
	struct FScopedExportOutputRestore
	{
		explicit FScopedExportOutputRestore(UAnimGenOfflineGeneratorSection& InSection)
			: Section(InSection)
			, PreviousOutputAsset(InSection.GetExportOutputAssetPath())
		{
		}

		~FScopedExportOutputRestore()
		{
			Section.SetExportOutputAssetPath(PreviousOutputAsset);
		}

		UAnimGenOfflineGeneratorSection& Section;
		FSoftObjectPath PreviousOutputAsset;
	};

	// Lets the exporter see other frame data than the active variation, and puts the active data back afterwards.
	struct FScopedFrameDataOverride
	{
		explicit FScopedFrameDataOverride(UAnimGenOfflineGeneratorSection& InSection)
			: Section(InSection)
			, ActiveFrameData(MoveTemp(InSection.GetFrameData()))
		{
		}

		~FScopedFrameDataOverride()
		{
			Section.GetFrameData() = MoveTemp(ActiveFrameData);
		}

		UAnimGenOfflineGeneratorSection& Section;
		FAnimGenOfflineFrameData ActiveFrameData;
	};

	// A copy of the frames from StartIndex up to but without EndIndex, with their part of the trajectory.
	FAnimGenOfflineFrameData MakeFrameRange(const FAnimGenOfflineFrameData& Source, int32 StartIndex, int32 EndIndex)
	{
		const int32 NumRangeFrames = EndIndex - StartIndex;
		const int32 NumBones = Source.GetNumBones();
		FAnimGenOfflineFrameData Range(NumRangeFrames, Source.GetBoneNames(), Source.GetFrameRate());
		for (int32 FrameIndex = 0; FrameIndex < NumRangeFrames; ++FrameIndex)
		{
			const TConstArrayView<FTransform> SourceTransforms = Source.GetTransformsForFrame(StartIndex + FrameIndex);
			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				Range.SetBoneTransform(FrameIndex, BoneIndex, SourceTransforms[BoneIndex]);
			}
		}
		const TArray<FTransform>& SourceTrajectory = Source.GetTrajectoryTransforms();
		if (SourceTrajectory.IsValidIndex(EndIndex - 1))
		{
			Range.SetTrajectoryTransforms(TArray<FTransform>(SourceTrajectory.GetData() + StartIndex, NumRangeFrames));
		}
		Range.SetTrajectoryDrivesActor(Source.ShouldTrajectoryDriveActor());
		Range.CharacterIdentity = Source.CharacterIdentity;
		return Range;
	}

	// The baked animation of a section with what is needed to read poses from it without evaluating Sequencer.
	struct FGeneratedAnimation
	{
		const UAnimGenOfflineGeneratorSection* Section = nullptr;
		const UMovieScene* MovieScene = nullptr;
		const IAnimationDataModel* DataModel = nullptr;
		const USkeleton* Skeleton = nullptr;
		FFrameRate FrameRate;
		int32 NumFrames = 0;
		int32 PelvisBoneIndex = 0;

		// The foot bones the glide check reads, INDEX_NONE when the skeleton has no bone the check knows as a foot.
		int32 LeftFootBoneIndex = INDEX_NONE;
		int32 RightFootBoneIndex = INDEX_NONE;
		FVector FacingAxis = FVector::ForwardVector;

		// True when the section plays the animation with its root bone held at the character root.
		bool bAnimateInPlace = false;
	};

	// The pelvis of a skeleton: the bone of the hips effector of the generator, otherwise the bone named pelvis, hips or hip,
	// otherwise the first child of the root bone.
	int32 FindPelvisBoneIndex(const FReferenceSkeleton& RefSkeleton, const UAnimGenOfflinePoseGenerator* PoseGenerator)
	{
		const FName HipsBoneName = PoseGenerator ? PoseGenerator->GetEffectorBoneName(EAnimGenOfflineEffector::Hips) : NAME_None;
		const int32 HipsBoneIndex = HipsBoneName.IsNone() ? INDEX_NONE : RefSkeleton.FindBoneIndex(HipsBoneName);
		if (HipsBoneIndex != INDEX_NONE)
		{
			return HipsBoneIndex;
		}
		static const FName PelvisNames[] = {FName("pelvis"), FName("hips"), FName("hip")};
		for (const FName& PelvisName : PelvisNames)
		{
			const int32 BoneIndex = RefSkeleton.FindBoneIndex(PelvisName);
			if (BoneIndex != INDEX_NONE)
			{
				return BoneIndex;
			}
		}
		return RefSkeleton.GetNum() > 1 ? 1 : 0;
	}

	// The bone of the LeftFoot or RightFoot effector as the generator names it, otherwise a bone with a common foot name, or INDEX_NONE.
	int32 FindFootBoneIndex(const FReferenceSkeleton& RefSkeleton, const UAnimGenOfflinePoseGenerator* PoseGenerator, EAnimGenOfflineEffector FootEffector)
	{
		const bool bLeft = FootEffector == EAnimGenOfflineEffector::LeftFoot;
		const FName EffectorBoneName = PoseGenerator ? PoseGenerator->GetEffectorBoneName(FootEffector) : NAME_None;
		const int32 EffectorBoneIndex = EffectorBoneName.IsNone() ? INDEX_NONE : RefSkeleton.FindBoneIndex(EffectorBoneName);
		if (EffectorBoneIndex != INDEX_NONE)
		{
			return EffectorBoneIndex;
		}
		static const FName LeftFootNames[] = {FName("foot_l"), FName("leftfoot"), FName("l_foot"), FName("left_foot"), FName("foot_left")};
		static const FName RightFootNames[] = {FName("foot_r"), FName("rightfoot"), FName("r_foot"), FName("right_foot"), FName("foot_right")};
		const TConstArrayView<FName> FootNames = bLeft ? TConstArrayView<FName>(LeftFootNames) : TConstArrayView<FName>(RightFootNames);
		for (const FName& FootName : FootNames)
		{
			const int32 BoneIndex = RefSkeleton.FindBoneIndex(FootName);
			if (BoneIndex != INDEX_NONE)
			{
				return BoneIndex;
			}
		}
		return INDEX_NONE;
	}

	bool FindGeneratedAnimation(const UAnimGenOfflineGeneratorSection* Section, FGeneratedAnimation& OutAnimation, FString& OutError)
	{
		if (!ValidateGeneratorSection(Section, OutError) || !Section)
		{
			return false;
		}
		if (!Section->HasStartFrame() || !Section->HasEndFrame())
		{
			OutError = TEXT("the section has no closed range. Give it a start and an end frame with SetSectionRange first");
			return false;
		}
		const UAnimSequence* AnimSequence = Section->GetAnimSequence();
		if (!AnimSequence || !HasGeneratedAnimation(*Section))
		{
			OutError = MakeNoGeneratedAnimationError();
			return false;
		}
		const IAnimationDataModel* DataModel = AnimSequence->GetDataModel();
		const USkeleton* Skeleton = AnimSequence->GetSkeleton();
		if (!DataModel || !Skeleton || DataModel->GetNumberOfKeys() < 1 || Skeleton->GetReferenceSkeleton().GetNum() < 1)
		{
			OutError = TEXT("the generated animation of the section holds no frames, generate it again");
			return false;
		}
		const UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
		OutAnimation.Section = Section;
		OutAnimation.MovieScene = FindMovieScene(Section);
		OutAnimation.DataModel = DataModel;
		OutAnimation.Skeleton = Skeleton;
		OutAnimation.FrameRate = DataModel->GetFrameRate();

		// The baked sequence pads its end with one more key than the generated frames, which is not a frame of its own.
		OutAnimation.NumFrames = FMath::Min(DataModel->GetNumberOfKeys(), Section->GetFrameData().GetNumFrames());
		OutAnimation.PelvisBoneIndex = FindPelvisBoneIndex(Skeleton->GetReferenceSkeleton(), PoseGenerator);
		OutAnimation.LeftFootBoneIndex = FindFootBoneIndex(Skeleton->GetReferenceSkeleton(), PoseGenerator, EAnimGenOfflineEffector::LeftFoot);
		OutAnimation.RightFootBoneIndex = FindFootBoneIndex(Skeleton->GetReferenceSkeleton(), PoseGenerator, EAnimGenOfflineEffector::RightFoot);
		OutAnimation.FacingAxis = PoseGenerator ? PoseGenerator->GetModelFacingAxis() : FVector::ForwardVector;
		OutAnimation.bAnimateInPlace = PoseGenerator && PoseGenerator->GetAnimateInPlace();
		return OutAnimation.MovieScene != nullptr && OutAnimation.NumFrames > 0;
	}

	// The display rate frame of the sequence at a frame position of the generated animation.
	double KeyPositionToDisplayFrame(const FGeneratedAnimation& Animation, double KeyPosition)
	{
		const UMovieScene* MovieScene = Animation.MovieScene;
		if (!MovieScene || !Animation.Section)
		{
			return 0.0;
		}
		const FFrameTime StartDisplayTime = FFrameRate::TransformTime(FFrameTime(Animation.Section->GetInclusiveStartFrame()),
			MovieScene->GetTickResolution(), MovieScene->GetDisplayRate());
		return StartDisplayTime.AsDecimal() + (KeyPosition / Animation.FrameRate.AsDecimal()) * MovieScene->GetDisplayRate().AsDecimal();
	}

	// Maps a display rate frame of the sequence to a frame position of the generated animation, which may lie between frames.
	// bIsRangeEnd accepts the frame right after the last generated frame, where a range that covers the whole animation ends.
	bool DisplayFrameToKeyPosition(const FGeneratedAnimation& Animation, int32 DisplayFrame, bool bIsRangeEnd, double& OutKeyPosition, FString& OutError)
	{
		const UMovieScene* MovieScene = Animation.MovieScene;
		FFrameNumber Tick;
		if (!MovieScene || !Animation.Section || !DisplayFrameToTick(MovieScene, DisplayFrame, Tick, OutError))
		{
			return false;
		}
		const double Seconds = MovieScene->GetTickResolution().AsSeconds(FFrameTime(Tick - Animation.Section->GetInclusiveStartFrame()));
		double KeyPosition = Seconds * Animation.FrameRate.AsDecimal();
		const double LastKeyPosition = static_cast<double>(bIsRangeEnd ? Animation.NumFrames : Animation.NumFrames - 1);
		if (KeyPosition < -KeyPositionTolerance || KeyPosition > LastKeyPosition + KeyPositionTolerance)
		{
			OutError = FString::Printf(TEXT("frame %d lies outside the generated animation, which covers the frames %d to %d"), DisplayFrame,
				FMath::CeilToInt32(KeyPositionToDisplayFrame(Animation, 0.0) - KeyPositionTolerance),
				FMath::FloorToInt32(KeyPositionToDisplayFrame(Animation, LastKeyPosition) + KeyPositionTolerance));
			return false;
		}
		KeyPosition = FMath::Clamp(KeyPosition, 0.0, LastKeyPosition);
		const double NearestKey = FMath::RoundToDouble(KeyPosition);
		OutKeyPosition = FMath::Abs(KeyPosition - NearestKey) <= KeyPositionTolerance ? NearestKey : KeyPosition;
		return true;
	}

	// The last display frame a read accepts, at or just before the end of the last generated frame, where end_frame_exclusive lies.
	int32 GetLastAcceptedDisplayFrame(const FGeneratedAnimation& Animation)
	{
		return FMath::FloorToInt32(KeyPositionToDisplayFrame(Animation, static_cast<double>(Animation.NumFrames)) + KeyPositionTolerance);
	}

	// The error for a frame outside the animation, with the frame convention of the reads and the frames that are valid.
	FString MakeFrameOutsideAnimationError(const FGeneratedAnimation& Animation, int32 DisplayFrame)
	{
		const int32 FirstFrame = FMath::CeilToInt32(KeyPositionToDisplayFrame(Animation, 0.0) - KeyPositionTolerance);
		const int32 LastFrame = FMath::FloorToInt32(KeyPositionToDisplayFrame(Animation, static_cast<double>(Animation.NumFrames - 1)) + KeyPositionTolerance);
		return FString::Printf(
			TEXT("frame %d lies outside the generated animation, which covers the frames %d to %d (start_frame to last_frame, both read). A frame is read as given and an end frame is included. Frame %d right after the last generated frame, where results put end_frame_exclusive, is accepted as well and stands for the last generated frame"),
			DisplayFrame, FirstFrame, LastFrame, GetLastAcceptedDisplayFrame(Animation));
	}

	// Maps a display frame like DisplayFrameToKeyPosition and also takes a frame after the last generated frame, up to the end
	// of its frame time where end_frame_exclusive lies, as that last frame. bOutWasExclusiveEnd tells it happened.
	bool ResolveReadKeyPosition(const FGeneratedAnimation& Animation, int32 DisplayFrame, double& OutKeyPosition, bool& bOutWasExclusiveEnd, FString& OutError)
	{
		bOutWasExclusiveEnd = false;
		double KeyPosition = 0.0;
		FString RangeError;
		if (!DisplayFrameToKeyPosition(Animation, DisplayFrame, true, KeyPosition, RangeError))
		{
			OutError = Animation.MovieScene && Animation.Section ? MakeFrameOutsideAnimationError(Animation, DisplayFrame) : RangeError;
			return false;
		}
		const double LastKeyPosition = static_cast<double>(Animation.NumFrames - 1);
		if (KeyPosition > LastKeyPosition + KeyPositionTolerance)
		{
			bOutWasExclusiveEnd = true;
			KeyPosition = LastKeyPosition;
		}
		OutKeyPosition = KeyPosition;
		return true;
	}

	// Poses read from the baked animation at a list of frame positions. Root holds the world transform of the root bone as the
	// section shows it, and the bone transforms are relative to that root, so a world transform is their product.
	struct FSampledPoses
	{
		TArray<double> KeyPositions;
		TArray<int32> BoneIndices;
		TArray<FTransform> RootTransforms;

		// World yaw in degrees of the direction the hips face, per sample.
		TArray<double> FacingYaws;

		// One row of BoneIndices.Num() transforms per sample.
		TArray<FTransform> BoneTransforms;

		// The rotation of each bone against its parent, one row per sample. Only filled when bSampleLocalRotations is set.
		TArray<FQuat> LocalRotations;
		bool bSampleLocalRotations = false;

		const FTransform& GetBoneTransform(int32 SampleIndex, int32 RequestedBoneIndex) const
		{
			return BoneTransforms[SampleIndex * BoneIndices.Num() + RequestedBoneIndex];
		}

		const FQuat& GetLocalRotation(int32 SampleIndex, int32 RequestedBoneIndex) const
		{
			return LocalRotations[SampleIndex * BoneIndices.Num() + RequestedBoneIndex];
		}
	};

	double GetYawDegrees(const FVector& Direction)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
	}

	// The transform of a bone track at a frame position, blended between the two frames around it.
	FTransform SampleBoneTrack(TConstArrayView<FTransform> Track, const FTransform& ReferenceTransform, double KeyPosition)
	{
		if (Track.IsEmpty())
		{
			return ReferenceTransform;
		}
		const int32 Key = FMath::Clamp(FMath::FloorToInt32(KeyPosition), 0, Track.Num() - 1);
		const int32 NextKey = FMath::Min(Key + 1, Track.Num() - 1);
		const double Alpha = KeyPosition - static_cast<double>(Key);
		if (Alpha <= 0.0 || NextKey == Key)
		{
			return Track[Key];
		}
		return FTransform(FQuat::Slerp(Track[Key].GetRotation(), Track[NextKey].GetRotation(), Alpha),
			FMath::Lerp(Track[Key].GetTranslation(), Track[NextKey].GetTranslation(), Alpha),
			FMath::Lerp(Track[Key].GetScale3D(), Track[NextKey].GetScale3D(), Alpha));
	}

	void SamplePoses(const FGeneratedAnimation& Animation, FSampledPoses& InOutPoses)
	{
		const USkeleton* Skeleton = Animation.Skeleton;
		const UAnimGenOfflineGeneratorSection* Section = Animation.Section;
		if (!Skeleton || !Section || !Animation.DataModel)
		{
			return;
		}
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
		const int32 NumSamples = InOutPoses.KeyPositions.Num();
		const int32 NumRequestedBones = InOutPoses.BoneIndices.Num();

		// The requested bones and the pelvis with their parents up to the root, parents first as the skeleton orders them.
		const int32 PelvisBoneIndex = RefSkeleton.IsValidIndex(Animation.PelvisBoneIndex) ? Animation.PelvisBoneIndex : 0;
		TArray<bool> IsBoneNeeded;
		IsBoneNeeded.Init(false, RefSkeleton.GetNum());
		for (int32 RequestedIndex = 0; RequestedIndex <= NumRequestedBones; ++RequestedIndex)
		{
			const int32 FirstBoneIndex = RequestedIndex < NumRequestedBones ? InOutPoses.BoneIndices[RequestedIndex] : PelvisBoneIndex;
			for (int32 BoneIndex = FirstBoneIndex; BoneIndex != INDEX_NONE && !IsBoneNeeded[BoneIndex]; BoneIndex = RefSkeleton.GetParentIndex(BoneIndex))
			{
				IsBoneNeeded[BoneIndex] = true;
			}
		}
		IsBoneNeeded[0] = true;

		// The facing axis as the pelvis carries it in the reference pose, where the character faces along that axis.
		FQuat PelvisReferenceRotation = FQuat::Identity;
		for (int32 BoneIndex = PelvisBoneIndex; BoneIndex != INDEX_NONE; BoneIndex = RefSkeleton.GetParentIndex(BoneIndex))
		{
			PelvisReferenceRotation = RefPose[BoneIndex].GetRotation() * PelvisReferenceRotation;
		}
		const FVector PelvisFacingAxis = PelvisReferenceRotation.UnrotateVector(Animation.FacingAxis);

		// Each needed bone track is read once in full, so reading a frame from it allocates nothing and searches no track.
		TArray<int32> NeededBones;
		TArray<int32> SlotOfBone;
		TArray<TArray<FTransform>> Tracks;
		SlotOfBone.Init(INDEX_NONE, RefSkeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			if (IsBoneNeeded[BoneIndex])
			{
				SlotOfBone[BoneIndex] = NeededBones.Add(BoneIndex);
			}
		}
		Tracks.SetNum(NeededBones.Num());
		for (int32 Slot = 0; Slot < NeededBones.Num(); ++Slot)
		{
			const FName BoneName = RefSkeleton.GetBoneName(NeededBones[Slot]);
			if (Animation.DataModel->IsValidBoneTrackName(BoneName))
			{
				Animation.DataModel->GetBoneTrackTransforms(BoneName, Tracks[Slot]);
			}
		}

		const TArray<FTransform>& Trajectory = Section->GetFrameData().GetTrajectoryTransforms();
		InOutPoses.RootTransforms.SetNum(NumSamples);
		InOutPoses.FacingYaws.SetNum(NumSamples);
		InOutPoses.BoneTransforms.SetNum(NumSamples * NumRequestedBones);
		InOutPoses.LocalRotations.SetNum(InOutPoses.bSampleLocalRotations ? NumSamples * NumRequestedBones : 0);
		TArray<FTransform> RootRelativeTransforms;
		TArray<FQuat> LocalRotations;
		RootRelativeTransforms.SetNum(NeededBones.Num());
		LocalRotations.SetNum(NeededBones.Num());
		for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
		{
			const double KeyPosition = InOutPoses.KeyPositions[SampleIndex];

			// The trajectory is the world transform of the character at each generated frame.
			FTransform CharacterTransform = FTransform::Identity;
			if (!Trajectory.IsEmpty())
			{
				const int32 Key = FMath::Clamp(FMath::FloorToInt32(KeyPosition), 0, Trajectory.Num() - 1);
				const int32 NextKey = FMath::Min(Key + 1, Trajectory.Num() - 1);
				CharacterTransform = Trajectory[Key];
				CharacterTransform.BlendWith(Trajectory[NextKey], KeyPosition - static_cast<double>(Key));
				CharacterTransform.NormalizeRotation();
			}
			const FTransform RootTrackTransform = SampleBoneTrack(Tracks[0], RefPose[0], KeyPosition);
			InOutPoses.RootTransforms[SampleIndex] = (Animation.bAnimateInPlace ? FTransform::Identity : RootTrackTransform) * CharacterTransform;

			RootRelativeTransforms[0] = FTransform::Identity;
			LocalRotations[0] = RootTrackTransform.GetRotation();
			for (int32 Slot = 1; Slot < NeededBones.Num(); ++Slot)
			{
				const int32 BoneIndex = NeededBones[Slot];
				const int32 ParentSlot = SlotOfBone[RefSkeleton.GetParentIndex(BoneIndex)];
				const FTransform LocalTransform = SampleBoneTrack(Tracks[Slot], RefPose[BoneIndex], KeyPosition);
				LocalRotations[Slot] = LocalTransform.GetRotation();
				RootRelativeTransforms[Slot] = LocalTransform * RootRelativeTransforms[ParentSlot];
			}
			for (int32 RequestedBoneIndex = 0; RequestedBoneIndex < NumRequestedBones; ++RequestedBoneIndex)
			{
				const int32 Slot = SlotOfBone[InOutPoses.BoneIndices[RequestedBoneIndex]];
				InOutPoses.BoneTransforms[SampleIndex * NumRequestedBones + RequestedBoneIndex] = RootRelativeTransforms[Slot];
				if (InOutPoses.bSampleLocalRotations)
				{
					InOutPoses.LocalRotations[SampleIndex * NumRequestedBones + RequestedBoneIndex] = LocalRotations[Slot];
				}
			}
			const FQuat PelvisWorldRotation = (RootRelativeTransforms[SlotOfBone[PelvisBoneIndex]] * InOutPoses.RootTransforms[SampleIndex]).GetRotation();
			InOutPoses.FacingYaws[SampleIndex] = GetYawDegrees(PelvisWorldRotation.RotateVector(PelvisFacingAxis));
		}
	}

	// Finds the bones a script named on the skeleton of the animation. Fails with the bone names the skeleton has.
	bool ResolveBoneNames(const FGeneratedAnimation& Animation, TConstArrayView<FName> BoneNames, TArray<int32>& OutBoneIndices,
		TArray<FName>& OutBoneNames, FString& OutError)
	{
		if (!Animation.Skeleton)
		{
			return false;
		}
		const FReferenceSkeleton& RefSkeleton = Animation.Skeleton->GetReferenceSkeleton();
		OutBoneIndices.Reserve(OutBoneIndices.Num() + BoneNames.Num());
		OutBoneNames.Reserve(OutBoneNames.Num() + BoneNames.Num());
		for (const FName& BoneName : BoneNames)
		{
			const int32 BoneIndex = RefSkeleton.FindBoneIndex(BoneName);
			if (BoneIndex == INDEX_NONE)
			{
				constexpr int32 MaxNumListedBones = 60;
				TArray<FString> ListedNames;
				ListedNames.Reserve(MaxNumListedBones);
				for (int32 ListedBoneIndex = 0; ListedBoneIndex < RefSkeleton.GetNum() && ListedBoneIndex < MaxNumListedBones; ++ListedBoneIndex)
				{
					ListedNames.Add(RefSkeleton.GetBoneName(ListedBoneIndex).ToString());
				}
				OutError = FString::Printf(TEXT("the skeleton %s has no bone named %s. It has %d bones, starting with: %s"),
					*Animation.Skeleton->GetName(), *BoneName.ToString(), RefSkeleton.GetNum(), *FString::Join(ListedNames, TEXT(", ")));
				return false;
			}
			OutBoneIndices.Add(BoneIndex);
			OutBoneNames.Add(RefSkeleton.GetBoneName(BoneIndex));
		}
		return true;
	}

	// The world location of the root at every generated frame, which speeds and distances are measured on.
	void SampleRootLocations(const FGeneratedAnimation& Animation, TArray<FVector>& OutLocations)
	{
		FSampledPoses Poses;
		Poses.KeyPositions.SetNum(Animation.NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < Animation.NumFrames; ++FrameIndex)
		{
			Poses.KeyPositions[FrameIndex] = static_cast<double>(FrameIndex);
		}
		SamplePoses(Animation, Poses);
		OutLocations.SetNum(Poses.RootTransforms.Num());
		for (int32 FrameIndex = 0; FrameIndex < Poses.RootTransforms.Num(); ++FrameIndex)
		{
			OutLocations[FrameIndex] = Poses.RootTransforms[FrameIndex].GetLocation();
		}
	}

	// Horizontal speed of the root at a frame position in cm per second, measured from one frame before it to one frame after it.
	double CalcRootSpeed(TConstArrayView<FVector> RootLocations, double KeyPosition, double FrameRate)
	{
		if (RootLocations.Num() < 2)
		{
			return 0.0;
		}
		const double LastPosition = static_cast<double>(RootLocations.Num() - 1);
		const double Positions[] = {FMath::Clamp(KeyPosition - 1.0, 0.0, LastPosition), FMath::Clamp(KeyPosition + 1.0, 0.0, LastPosition)};
		FVector Locations[2];
		for (int32 EndIndex = 0; EndIndex < 2; ++EndIndex)
		{
			const int32 Key = FMath::Clamp(FMath::FloorToInt32(Positions[EndIndex]), 0, RootLocations.Num() - 1);
			const int32 NextKey = FMath::Min(Key + 1, RootLocations.Num() - 1);
			Locations[EndIndex] = FMath::Lerp(RootLocations[Key], RootLocations[NextKey], Positions[EndIndex] - static_cast<double>(Key));
		}
		const double Span = Positions[1] - Positions[0];
		return Span > UE_DOUBLE_SMALL_NUMBER ? FVector::Dist2D(Locations[0], Locations[1]) * FrameRate / Span : 0.0;
	}

	// Seam velocities are measured over about one stride of a walk unless a script asks for another window, so the phase of the step
	// at either end does not decide them.
	constexpr double DefaultSeamVelocityWindowSeconds = 1.0;

	// The edge speeds of a seam are measured over this short window right at each end, where the phase of the step shows.
	constexpr double SeamEdgeWindowSeconds = 0.1;

	// The edge window in frames: SeamEdgeWindowSeconds rounded to whole frames, at least one, at most half of SpanFrames.
	int32 CalcSeamEdgeWindowFrames(double FrameRate, int32 NumFrames, double SpanFrames)
	{
		const int32 MaxWindowFrames = FMath::Max(FMath::Min(FMath::FloorToInt32(SpanFrames * 0.5), NumFrames - 1), 1);
		return FMath::Clamp(FMath::RoundToInt32(FrameRate * SeamEdgeWindowSeconds), 1, MaxWindowFrames);
	}

	// A requested seam velocity window must be zero for the default or a positive number of seconds.
	bool ValidateSeamVelocityWindow(float RequestedSeconds, FString& OutError)
	{
		if (!FMath::IsFinite(RequestedSeconds) || RequestedSeconds < 0.0f)
		{
			OutError = FString::Printf(
				TEXT("VelocityWindowSeconds is %f. Pass 0 for the default window of %.1f s, or the positive number of seconds to measure the root velocity over"),
				RequestedSeconds, DefaultSeamVelocityWindowSeconds);
			return false;
		}
		return true;
	}

	// The seam velocity window in frames, at most every frame after the first. The default for zero seconds also keeps to half of
	// SpanFrames, the frames between the two ends, so the windows at the two ends do not overlap.
	int32 CalcSeamWindowFrames(float RequestedSeconds, double FrameRate, int32 NumFrames, double SpanFrames)
	{
		const bool bDefaultWindow = !(RequestedSeconds > 0.0f);
		const double WindowSeconds = bDefaultWindow ? DefaultSeamVelocityWindowSeconds : static_cast<double>(RequestedSeconds);
		double MaxWindowFrames = static_cast<double>(FMath::Max(NumFrames - 1, 1));
		if (bDefaultWindow)
		{
			MaxWindowFrames = FMath::Min(MaxWindowFrames, FMath::Max(FMath::FloorToDouble(SpanFrames * 0.5), 1.0));
		}
		return FMath::Clamp(FMath::RoundToInt32(FMath::Min(FrameRate * WindowSeconds, MaxWindowFrames)), 1, FMath::Max(NumFrames - 1, 1));
	}

	// Writes the window the seam velocities were measured over and the one that was asked for, null for the default.
	void SetSeamWindowFields(FJsonObject& Json, float RequestedSeconds, int32 NumWindowFrames, double FrameRate)
	{
		Json.SetNumberField(TEXT("velocity_window_seconds"), FrameRate > 0.0 ? static_cast<double>(NumWindowFrames) / FrameRate : 0.0);
		Json.SetNumberField(TEXT("velocity_window_frames"), NumWindowFrames);
		if (RequestedSeconds > 0.0f)
		{
			Json.SetNumberField(TEXT("requested_velocity_window_seconds"), RequestedSeconds);
		}
		else
		{
			Json.SetField(TEXT("requested_velocity_window_seconds"), MakeShared<FJsonValueNull>());
		}
	}

	// The root location at a frame position, blended between the two frames around it.
	FVector SampleRootLocation(TConstArrayView<FVector> RootLocations, double KeyPosition)
	{
		if (RootLocations.IsEmpty())
		{
			return FVector::ZeroVector;
		}
		const double Position = FMath::Clamp(KeyPosition, 0.0, static_cast<double>(RootLocations.Num() - 1));
		const int32 Key = FMath::Clamp(FMath::FloorToInt32(Position), 0, RootLocations.Num() - 1);
		const int32 NextKey = FMath::Min(Key + 1, RootLocations.Num() - 1);
		return FMath::Lerp(RootLocations[Key], RootLocations[NextKey], Position - static_cast<double>(Key));
	}

	// The frame positions of a window of WindowFrames frames after KeyPosition, or before it with bBefore, in NumPositions frames.
	// A window that would leave the animation is measured on the other side. False when it spans no time.
	bool CalcVelocityWindow(int32 NumPositions, double KeyPosition, double WindowFrames, bool bBefore, double& OutStartPosition, double& OutEndPosition)
	{
		if (NumPositions < 2 || !(WindowFrames > 0.0))
		{
			return false;
		}
		const double LastPosition = static_cast<double>(NumPositions - 1);
		bool bMeasureBefore = bBefore;
		if (bMeasureBefore && KeyPosition - WindowFrames < -KeyPositionTolerance)
		{
			bMeasureBefore = false;
		}
		else if (!bMeasureBefore && KeyPosition + WindowFrames > LastPosition + KeyPositionTolerance)
		{
			bMeasureBefore = true;
		}
		OutStartPosition = FMath::Clamp(bMeasureBefore ? KeyPosition - WindowFrames : KeyPosition, 0.0, LastPosition);
		OutEndPosition = FMath::Clamp(bMeasureBefore ? KeyPosition : KeyPosition + WindowFrames, 0.0, LastPosition);
		return OutEndPosition - OutStartPosition > UE_DOUBLE_SMALL_NUMBER;
	}

	// The horizontal root velocity in cm per second over WindowFrames frames after a frame position, or before it with bBefore.
	// A window that would leave the animation is measured on the other side of the frame.
	FVector CalcRootVelocity(TConstArrayView<FVector> RootLocations, double KeyPosition, double WindowFrames, bool bBefore, double FrameRate)
	{
		double StartPosition = 0.0;
		double EndPosition = 0.0;
		if (!CalcVelocityWindow(RootLocations.Num(), KeyPosition, WindowFrames, bBefore, StartPosition, EndPosition))
		{
			return FVector::ZeroVector;
		}
		FVector Step = SampleRootLocation(RootLocations, EndPosition) - SampleRootLocation(RootLocations, StartPosition);
		Step.Z = 0.0;
		return Step * (FrameRate / (EndPosition - StartPosition));
	}

	// A horizontal velocity split along a facing yaw: forward, right (positive toward world Y of a character facing X) and speed.
	FVector2D GetVelocityInFacingSpace(const FVector& Velocity, double FacingYawDegrees)
	{
		const double FacingRadians = FMath::DegreesToRadians(FacingYawDegrees);
		const FVector Forward(FMath::Cos(FacingRadians), FMath::Sin(FacingRadians), 0.0);
		const FVector Right(-Forward.Y, Forward.X, 0.0);
		return FVector2D(FVector::DotProduct(Velocity, Forward), FVector::DotProduct(Velocity, Right));
	}

	TSharedRef<FJsonObject> MakeSeamVelocityJson(const FVector& Velocity, const FVector2D& LocalVelocity, const TCHAR* ForwardName, const TCHAR* RightName)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(ForwardName, LocalVelocity.X);
		Json->SetNumberField(RightName, LocalVelocity.Y);
		Json->SetNumberField(TEXT("speed"), Velocity.Size2D());
		Json->SetObjectField(TEXT("world"), MakeJsonVector(Velocity));
		return Json;
	}

	// The difference of two speeds in percent of the faster one.
	double CalcSpeedDifferencePercent(double FirstSpeed, double SecondSpeed)
	{
		const double FasterSpeed = FMath::Max(FirstSpeed, SecondSpeed);
		return FasterSpeed > UE_DOUBLE_KINDA_SMALL_NUMBER ? 100.0 * FMath::Abs(SecondSpeed - FirstSpeed) / FasterSpeed : 0.0;
	}

	// Writes the stride window speed fields of two velocities, each also under its stride_ name: speed_difference is the second minus
	// the first, its percent is of the faster one.
	void SetSeamSpeedFields(FJsonObject& Json, const FVector& FirstVelocity, const FVector& SecondVelocity, const FVector2D& FirstLocal,
		const FVector2D& SecondLocal, const TCHAR* FirstName, const TCHAR* SecondName)
	{
		const double FirstSpeed = FirstVelocity.Size2D();
		const double SecondSpeed = SecondVelocity.Size2D();
		const double DifferencePercent = CalcSpeedDifferencePercent(FirstSpeed, SecondSpeed);
		Json.SetNumberField(FirstName, FirstSpeed);
		Json.SetNumberField(SecondName, SecondSpeed);
		Json.SetNumberField(TEXT("speed_difference"), SecondSpeed - FirstSpeed);
		Json.SetNumberField(TEXT("speed_difference_percent"), DifferencePercent);
		Json.SetNumberField(FString(TEXT("stride_")) + FirstName, FirstSpeed);
		Json.SetNumberField(FString(TEXT("stride_")) + SecondName, SecondSpeed);
		Json.SetNumberField(TEXT("stride_speed_difference"), SecondSpeed - FirstSpeed);
		Json.SetNumberField(TEXT("stride_speed_difference_percent"), DifferencePercent);
		Json.SetNumberField(TEXT("velocity_difference"), (SecondLocal - FirstLocal).Size());
	}

	// Writes the edge speed fields: the horizontal pelvis speeds over the short edge window leaving the first end and arriving at the
	// second, named edge_ plus FirstName and SecondName, their difference and its percent of the faster one.
	void SetSeamEdgeFields(FJsonObject& Json, double FirstSpeed, double SecondSpeed, const TCHAR* FirstName, const TCHAR* SecondName,
		int32 NumEdgeFrames, double FrameRate, FName PelvisBoneName)
	{
		Json.SetNumberField(TEXT("edge_window_seconds"), FrameRate > 0.0 ? static_cast<double>(NumEdgeFrames) / FrameRate : 0.0);
		Json.SetNumberField(TEXT("edge_window_frames"), NumEdgeFrames);
		Json.SetStringField(TEXT("edge_speed_bone"), PelvisBoneName.ToString());
		Json.SetNumberField(FString(TEXT("edge_")) + FirstName, FirstSpeed);
		Json.SetNumberField(FString(TEXT("edge_")) + SecondName, SecondSpeed);
		Json.SetNumberField(TEXT("edge_speed_difference"), SecondSpeed - FirstSpeed);
		Json.SetNumberField(TEXT("edge_speed_difference_percent"), CalcSpeedDifferencePercent(FirstSpeed, SecondSpeed));
	}

	// Writes the frame range of a read that covers the generated frames FirstFrameIndex to LastFrameIndex, both included.
	// In these results end_frame is the last frame that was read, and end_frame_exclusive is the display frame right after it.
	void SetAnimationFrameRange(FJsonObject& Json, const FGeneratedAnimation& Animation, int32 FirstFrameIndex, int32 LastFrameIndex)
	{
		SetJsonFrameRange(Json, KeyPositionToDisplayFrame(Animation, static_cast<double>(FirstFrameIndex)),
			KeyPositionToDisplayFrame(Animation, static_cast<double>(LastFrameIndex)),
			KeyPositionToDisplayFrame(Animation, static_cast<double>(LastFrameIndex + 1)), false);
	}

	// Horizontal speed in cm per second at every sample, from the sample before to the sample after, one sided at the ends.
	void CalcSampleSpeeds(TConstArrayView<FVector> Locations, double FrameRate, TArray<double>& OutSpeeds)
	{
		const int32 NumSamples = Locations.Num();
		OutSpeeds.SetNumZeroed(NumSamples);
		for (int32 SampleIndex = 0; SampleIndex < NumSamples && NumSamples > 1; ++SampleIndex)
		{
			const int32 FirstIndex = FMath::Max(SampleIndex - 1, 0);
			const int32 LastIndex = FMath::Min(SampleIndex + 1, NumSamples - 1);
			OutSpeeds[SampleIndex] = FVector::Dist2D(Locations[FirstIndex], Locations[LastIndex]) * FrameRate / static_cast<double>(LastIndex - FirstIndex);
		}
	}

	// Counts the steps of both feet and adds an AnimGenOffline.PossibleGlide warning for each moving stretch in which neither foot plants
	// for GlideMinSeconds. Poses hold the pelvis, the left and the right foot. Returns the steps of both feet.
	int32 AddGlideWarnings(const FGeneratedAnimation& Animation, const FSampledPoses& Poses, int32 FirstFrameIndex, TArray<TSharedPtr<FJsonValue>>& OutWarnings)
	{
		const int32 NumSamples = Poses.RootTransforms.Num();
		const double FrameRate = Animation.FrameRate.AsDecimal();
		if (NumSamples < 2 || Poses.BoneIndices.Num() < 3 || Poses.BoneTransforms.Num() != NumSamples * Poses.BoneIndices.Num() || !(FrameRate > 0.0))
		{
			return 0;
		}

		constexpr int32 NumFeet = 2;
		TArray<FVector> Locations;
		TArray<double> RootSpeeds;
		TArray<double> FootSpeeds[NumFeet];
		Locations.SetNumUninitialized(NumSamples);
		for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
		{
			Locations[SampleIndex] = Poses.RootTransforms[SampleIndex].GetLocation();
		}
		CalcSampleSpeeds(Locations, FrameRate, RootSpeeds);
		for (int32 FootIndex = 0; FootIndex < NumFeet; ++FootIndex)
		{
			for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
			{
				Locations[SampleIndex] = (Poses.GetBoneTransform(SampleIndex, FootIndex + 1) * Poses.RootTransforms[SampleIndex]).GetLocation();
			}
			CalcSampleSpeeds(Locations, FrameRate, FootSpeeds[FootIndex]);
		}

		int32 StepCount = 0;
		bool bWasPlanted[NumFeet] = {false, false};
		const int32 MinGlideSamples = FMath::Max(FMath::CeilToInt32(GlideMinSeconds * FrameRate - KeyPositionTolerance), 1);
		int32 GlideStartIndex = INDEX_NONE;
		double SumRootSpeed = 0.0;
		double SumFootSpeeds[NumFeet] = {0.0, 0.0};
		int32 GlideSteps = 0;

		// The sample after the last one closes a stretch that is still open.
		for (int32 SampleIndex = 0; SampleIndex <= NumSamples; ++SampleIndex)
		{
			bool bGlides = false;
			int32 SampleSteps = 0;
			if (SampleIndex < NumSamples)
			{
				const double RootSpeed = RootSpeeds[SampleIndex];
				bool bAnyPlanted = false;
				for (int32 FootIndex = 0; FootIndex < NumFeet; ++FootIndex)
				{
					const double FootSpeed = FootSpeeds[FootIndex][SampleIndex];
					if (FootSpeed < FMath::Max(PlantedFootSpeedFloor, PlantedFootSpeedFactor * RootSpeed))
					{
						bWasPlanted[FootIndex] = true;
						bAnyPlanted = true;
					}
					else if (bWasPlanted[FootIndex] && FootSpeed > FMath::Max(SwingFootSpeedFloor, SwingFootSpeedFactor * RootSpeed))
					{
						bWasPlanted[FootIndex] = false;
						++SampleSteps;
					}
				}
				StepCount += SampleSteps;
				bGlides = RootSpeed >= GlideMinRootSpeed && !bAnyPlanted;
			}
			if (bGlides)
			{
				GlideStartIndex = GlideStartIndex == INDEX_NONE ? SampleIndex : GlideStartIndex;
				GlideSteps += SampleSteps;
				SumRootSpeed += RootSpeeds[SampleIndex];
				for (int32 FootIndex = 0; FootIndex < NumFeet; ++FootIndex)
				{
					SumFootSpeeds[FootIndex] += FootSpeeds[FootIndex][SampleIndex];
				}
				continue;
			}
			const int32 NumGlideSamples = GlideStartIndex == INDEX_NONE ? 0 : SampleIndex - GlideStartIndex;
			if (NumGlideSamples > 0 && NumGlideSamples >= MinGlideSamples && SumRootSpeed > 0.0)
			{
				const double Seconds = static_cast<double>(NumGlideSamples) / FrameRate;
				const double AverageSpeed = SumRootSpeed / NumGlideSamples;
				const double LeftRatio = SumFootSpeeds[0] / SumRootSpeed;
				const double RightRatio = SumFootSpeeds[1] / SumRootSpeed;
				const int32 StartFrame = FMath::FloorToInt32(
					KeyPositionToDisplayFrame(Animation, static_cast<double>(FirstFrameIndex + GlideStartIndex)) + KeyPositionTolerance);
				const int32 EndFrame = FMath::CeilToInt32(
					KeyPositionToDisplayFrame(Animation, static_cast<double>(FirstFrameIndex + SampleIndex - 1)) - KeyPositionTolerance);
				const TSharedRef<FJsonObject> WarningJson = MakeShared<FJsonObject>();
				WarningJson->SetStringField(TEXT("code"), TEXT("AnimGenOffline.PossibleGlide"));
				WarningJson->SetStringField(TEXT("message"), FString::Printf(
					TEXT("Between frames %d and %d (%.1f s) the root moves at %.0f cm/s but neither foot plants. The feet move along at %.0f and %.0f percent of the root speed, so the character likely glides instead of stepping. Look at the motion, then generate again with another seed (seed_property of the pose generator) or with inputs that follow the path less strictly or ask for less speed."),
					StartFrame, EndFrame, Seconds, AverageSpeed, 100.0 * LeftRatio, 100.0 * RightRatio));
				WarningJson->SetBoolField(TEXT("blocks_generation"), false);
				WarningJson->SetNumberField(TEXT("start_frame"), StartFrame);
				WarningJson->SetNumberField(TEXT("end_frame"), EndFrame);
				WarningJson->SetNumberField(TEXT("seconds"), Seconds);
				WarningJson->SetNumberField(TEXT("average_speed"), AverageSpeed);
				WarningJson->SetNumberField(TEXT("left_foot_speed_ratio"), LeftRatio);
				WarningJson->SetNumberField(TEXT("right_foot_speed_ratio"), RightRatio);
				WarningJson->SetNumberField(TEXT("step_count"), GlideSteps);
				OutWarnings.Add(MakeShared<FJsonValueObject>(WarningJson));
			}
			GlideStartIndex = INDEX_NONE;
			SumRootSpeed = 0.0;
			SumFootSpeeds[0] = 0.0;
			SumFootSpeeds[1] = 0.0;
			GlideSteps = 0;
		}
		return StepCount;
	}

	// How the root and the pelvis move over the generated frames FirstFrameIndex to LastFrameIndex, both included.
	// Returns an empty object when the animation cannot be read.
	TSharedRef<FJsonObject> MakeMotionSummaryJson(const FGeneratedAnimation& Animation, int32 FirstFrameIndex, int32 LastFrameIndex, bool bWholeAnimation)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		const USkeleton* Skeleton = Animation.Skeleton;
		const UAnimGenOfflineGeneratorSection* Section = Animation.Section;
		if (!Skeleton || !Section || !Animation.DataModel || FirstFrameIndex < 0 || LastFrameIndex < FirstFrameIndex)
		{
			return Json;
		}
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();

		const int32 NumFrames = LastFrameIndex - FirstFrameIndex + 1;
		const bool bHasFeet = RefSkeleton.IsValidIndex(Animation.LeftFootBoneIndex) && RefSkeleton.IsValidIndex(Animation.RightFootBoneIndex)
			&& Animation.LeftFootBoneIndex != Animation.RightFootBoneIndex;
		FSampledPoses Poses;
		Poses.BoneIndices.Add(Animation.PelvisBoneIndex);
		if (bHasFeet)
		{
			Poses.BoneIndices.Add(Animation.LeftFootBoneIndex);
			Poses.BoneIndices.Add(Animation.RightFootBoneIndex);
		}
		Poses.KeyPositions.SetNum(NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			Poses.KeyPositions[FrameIndex] = static_cast<double>(FirstFrameIndex + FrameIndex);
		}
		SamplePoses(Animation, Poses);
		if (Poses.RootTransforms.Num() != NumFrames || Poses.FacingYaws.Num() != NumFrames || Poses.BoneTransforms.Num() != NumFrames * Poses.BoneIndices.Num())
		{
			return Json;
		}

		const double FrameRate = Animation.FrameRate.AsDecimal();

		// Path length up to each frame, so the distance over any stretch is one subtraction.
		TArray<double> PathLengths;
		PathLengths.SetNumZeroed(NumFrames);
		double NetHeadingChange = 0.0;
		double PelvisMinHeight = Poses.GetBoneTransform(0, 0).GetLocation().Z;
		double PelvisMaxHeight = PelvisMinHeight;
		for (int32 FrameIndex = 1; FrameIndex < NumFrames; ++FrameIndex)
		{
			const FVector Step = Poses.RootTransforms[FrameIndex].GetLocation() - Poses.RootTransforms[FrameIndex - 1].GetLocation();
			PathLengths[FrameIndex] = PathLengths[FrameIndex - 1] + Step.Size2D();
			NetHeadingChange += FMath::FindDeltaAngleDegrees(Poses.FacingYaws[FrameIndex - 1], Poses.FacingYaws[FrameIndex]);
			const double PelvisHeight = Poses.GetBoneTransform(FrameIndex, 0).GetLocation().Z;
			PelvisMinHeight = FMath::Min(PelvisMinHeight, PelvisHeight);
			PelvisMaxHeight = FMath::Max(PelvisMaxHeight, PelvisHeight);
		}

		const int32 NumWindowFrames = FMath::Clamp(FMath::RoundToInt32(FrameRate * PeakSpeedWindowSeconds), 1, FMath::Max(NumFrames - 1, 1));
		double PeakSpeed = 0.0;
		double LowestSpeed = NumFrames > NumWindowFrames ? TNumericLimits<double>::Max() : 0.0;
		for (int32 FrameIndex = NumWindowFrames; FrameIndex < NumFrames; ++FrameIndex)
		{
			const double WindowSpeed = (PathLengths[FrameIndex] - PathLengths[FrameIndex - NumWindowFrames]) * FrameRate / static_cast<double>(NumWindowFrames);
			PeakSpeed = FMath::Max(PeakSpeed, WindowSpeed);
			LowestSpeed = FMath::Min(LowestSpeed, WindowSpeed);
		}

		const FVector StartLocation = Poses.RootTransforms[0].GetLocation();
		const FVector EndLocation = Poses.RootTransforms[NumFrames - 1].GetLocation();
		const FVector NetDisplacement = EndLocation - StartLocation;
		const double StartFacingRadians = FMath::DegreesToRadians(Poses.FacingYaws[0]);
		const FVector StartFacing(FMath::Cos(StartFacingRadians), FMath::Sin(StartFacingRadians), 0.0);
		const FVector StartRight(-StartFacing.Y, StartFacing.X, 0.0);
		const double TravelDistance = PathLengths[NumFrames - 1];
		const double TravelSeconds = static_cast<double>(NumFrames - 1) / FrameRate;

		Json->SetStringField(TEXT("section"), Section->GetPathName());
		Json->SetBoolField(TEXT("is_whole_animation"), bWholeAnimation);
		Json->SetNumberField(TEXT("num_frames"), NumFrames);
		Json->SetNumberField(TEXT("frame_rate"), FrameRate);
		Json->SetNumberField(TEXT("duration_seconds"), bWholeAnimation ? static_cast<double>(NumFrames) / FrameRate : TravelSeconds);
		SetAnimationFrameRange(*Json, Animation, FirstFrameIndex, LastFrameIndex);
		Json->SetObjectField(TEXT("start_location"), MakeJsonVector(StartLocation));
		Json->SetObjectField(TEXT("end_location"), MakeJsonVector(EndLocation));
		Json->SetObjectField(TEXT("net_displacement"), MakeJsonVector(NetDisplacement));
		Json->SetNumberField(TEXT("net_distance"), NetDisplacement.Size2D());
		Json->SetNumberField(TEXT("travel_distance"), TravelDistance);
		Json->SetNumberField(TEXT("average_speed"), TravelSeconds > 0.0 ? TravelDistance / TravelSeconds : 0.0);
		Json->SetNumberField(TEXT("peak_speed"), PeakSpeed);
		Json->SetNumberField(TEXT("lowest_speed"), LowestSpeed);
		Json->SetNumberField(TEXT("start_facing_yaw"), Poses.FacingYaws[0]);
		Json->SetNumberField(TEXT("end_facing_yaw"), Poses.FacingYaws[NumFrames - 1]);

		// The signed sum of the facing turns from frame to frame, positive to the right. Two quarter turns read 180 and a full spin 360.
		Json->SetNumberField(TEXT("net_heading_change"), NetHeadingChange);
		Json->SetNumberField(TEXT("travel_yaw"), GetYawDegrees(NetDisplacement));
		Json->SetNumberField(TEXT("forward_distance"), FVector::DotProduct(NetDisplacement, StartFacing));
		Json->SetNumberField(TEXT("right_distance"), FVector::DotProduct(NetDisplacement, StartRight));
		Json->SetStringField(TEXT("pelvis_bone"), RefSkeleton.GetBoneName(Poses.BoneIndices[0]).ToString());
		Json->SetNumberField(TEXT("pelvis_start_height"), Poses.GetBoneTransform(0, 0).GetLocation().Z);
		Json->SetNumberField(TEXT("pelvis_end_height"), Poses.GetBoneTransform(NumFrames - 1, 0).GetLocation().Z);
		Json->SetNumberField(TEXT("pelvis_min_height"), PelvisMinHeight);
		Json->SetNumberField(TEXT("pelvis_max_height"), PelvisMaxHeight);

		// Steps and the glide check need both feet. Without them the step count is null and nothing is checked.
		TArray<TSharedPtr<FJsonValue>> MotionWarnings;
		TArray<TSharedPtr<FJsonValue>> FootBoneValues;
		if (bHasFeet)
		{
			const int32 StepCount = AddGlideWarnings(Animation, Poses, FirstFrameIndex, MotionWarnings);
			FootBoneValues.Add(MakeShared<FJsonValueString>(RefSkeleton.GetBoneName(Animation.LeftFootBoneIndex).ToString()));
			FootBoneValues.Add(MakeShared<FJsonValueString>(RefSkeleton.GetBoneName(Animation.RightFootBoneIndex).ToString()));
			Json->SetNumberField(TEXT("step_count"), StepCount);
		}
		else
		{
			Json->SetField(TEXT("step_count"), MakeShared<FJsonValueNull>());
		}
		Json->SetArrayField(TEXT("foot_bones"), FootBoneValues);
		Json->SetArrayField(TEXT("motion_warnings"), MotionWarnings);
		return Json;
	}

	TSharedPtr<FJsonObject> MakeWholeMotionSummaryJson(const UAnimGenOfflineGeneratorSection* Section)
	{
		FGeneratedAnimation Animation;
		FString IgnoredError;
		if (!Section || !FindGeneratedAnimation(Section, Animation, IgnoredError) || !Animation.Skeleton || Animation.NumFrames < 1)
		{
			return nullptr;
		}
		const TSharedRef<FJsonObject> Summary = MakeMotionSummaryJson(Animation, 0, Animation.NumFrames - 1, true);
		return Summary->Values.IsEmpty() ? TSharedPtr<FJsonObject>() : TSharedPtr<FJsonObject>(Summary);
	}

#if WITH_DEV_AUTOMATION_TESTS
	// Lets the teardown test drive a second subsystem instance, which no script may do.
	bool bAllowOtherSubsystemInstancesForTests = false;
#endif

	// Whether Subsystem is the instance the editor owns. Only that instance is shut down by the editor, which is what ends the
	// results a generation leaves pending, so every other instance is refused.
	bool ValidateEditorInstance(const UAnimGenOfflineScriptingSubsystem* Subsystem, FString& OutError)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (bAllowOtherSubsystemInstancesForTests)
		{
			return true;
		}
#endif
		if (Subsystem && GEditor && GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() == Subsystem)
		{
			return true;
		}
		OutError = TEXT("this object is not the scripting subsystem of the editor. Get that one with unreal.get_editor_subsystem(unreal.AnimGenOfflineScriptingSubsystem)");
		return false;
	}

	// Display frames that differ by less than this are the same frame, which tells a rounded range from the one that was asked for.
	constexpr double DisplayFrameTolerance = 1.0e-3;
}

UE::AnimGenOffline::Scripting::GenerationHelpers::FGenerationTracker& UAnimGenOfflineScriptingSubsystem::GetOrCreateGenerationTracker()
{
	if (!GenerationTracker.IsValid())
	{
		GenerationTracker = MakeShared<UE::AnimGenOffline::Scripting::GenerationHelpers::FGenerationTracker>();
		if (bIsDeinitialized)
		{
			// Nothing shuts this tracker down any more, so it ends every report it is given at once.
			GenerationTracker->Shutdown();
		}
	}
	return *GenerationTracker;
}

void UAnimGenOfflineScriptingSubsystem::ShutdownGenerationTracker()
{
	if (GenerationTracker.IsValid())
	{
		GenerationTracker->Shutdown();
		GenerationTracker.Reset();
	}
}

UAsyncFunctionResultString* UAnimGenOfflineScriptingSubsystem::GenerateAnimationsAsync(const TArray<UAnimGenOfflineGeneratorSection*>& Sections,
	bool bForce, float MaxWaitSeconds)
{
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;
	using namespace UE::AsyncFunctionResult;

	FString Error;
	if (!ValidateEditorInstance(this, Error))
	{
		return MakeErrorResult<UAsyncFunctionResultString>(FString::Printf(TEXT("GenerateAnimationsAsync: %s"), *Error));
	}
	return StartGeneration(GetOrCreateGenerationTracker(), TEXT("GenerateAnimationsAsync"), Sections, bForce, MaxWaitSeconds);
}

UAsyncFunctionResultString* UAnimGenOfflineScriptingSubsystem::GenerateAllAnimationsAsync(ULevelSequence* Sequence, bool bForce, float MaxWaitSeconds)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;
	using namespace UE::AsyncFunctionResult;

	FString Error;
	if (!ValidateEditorInstance(this, Error))
	{
		return MakeErrorResult<UAsyncFunctionResultString>(FString::Printf(TEXT("GenerateAllAnimationsAsync: %s"), *Error));
	}
	if (!Sequence)
	{
		return MakeErrorResult<UAsyncFunctionResultString>(TEXT("GenerateAllAnimationsAsync: the level sequence is null"));
	}
	TArray<UAnimGenOfflineGeneratorSection*> Sections;
	FindGeneratorSections(Sequence, Sections);
	if (Sections.IsEmpty())
	{
		return MakeErrorResult<UAsyncFunctionResultString>(FString::Printf(
			TEXT("GenerateAllAnimationsAsync: %s has no Generated Animation sections, add a character first"), *Sequence->GetPathName()));
	}
	return StartGeneration(GetOrCreateGenerationTracker(), TEXT("GenerateAllAnimationsAsync"), Sections, bForce, MaxWaitSeconds);
}

FString UAnimGenOfflineScriptingSubsystem::GetGenerationStatus(UAnimGenOfflineGeneratorSection* Section)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	const FAnimGenOfflineGenerationManager* Manager = ValidateEditorInstance(this, Error)
		? GetListeningManager(GetOrCreateGenerationTracker(), Error) : nullptr;
	if (!Manager || (Section && !ValidateGeneratorSection(Section, Error)))
	{
		RaiseScriptError(TEXT("GetGenerationStatus"), Error);
		return FString();
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	const UAnimGenOfflineGeneratorSection* ActiveSection = Manager->GetActiveSection();
	const UAnimGenOfflineGeneratorSection* ReportedSection = Section ? Section : ActiveSection;
	uint64 JobSerial = 0;
	const TOptional<float> Progress = Manager->GetProgress(ReportedSection, &JobSerial);
	const bool bIsActive = ReportedSection && ReportedSection == ActiveSection;
	Json->SetField(TEXT("section"), MakeJsonObjectPath(Section));
	Json->SetStringField(TEXT("state"), GetStateName(*Manager, Section));
	Json->SetStringField(TEXT("stage"), GetStageName(*Manager, Section));
	Json->SetNumberField(TEXT("progress"), Progress.Get(0.0f));
	Json->SetStringField(TEXT("phase"), ReportedSection ? Manager->GetGenerationPhaseText(ReportedSection).ToString() : FString());
	Json->SetStringField(TEXT("status_text"), bIsActive ? Manager->GetGenerationStatusText().ToString() : FString());
	Json->SetNumberField(TEXT("job_serial"), static_cast<double>(JobSerial));
	Json->SetBoolField(TEXT("is_busy"), Manager->IsBusy());
	Json->SetField(TEXT("active_section"), MakeJsonObjectPath(ActiveSection));

	TArray<UAnimGenOfflineGeneratorSection*> QueuedSections;
	Manager->GetQueuedSections(QueuedSections);
	TArray<TSharedPtr<FJsonValue>> QueuedValues;
	QueuedValues.Reserve(QueuedSections.Num());
	for (const UAnimGenOfflineGeneratorSection* QueuedSection : QueuedSections)
	{
		QueuedValues.Add(MakeJsonObjectPath(QueuedSection));
	}
	Json->SetArrayField(TEXT("queued_sections"), QueuedValues);
	if (!Section)
	{
		return JsonToString(Json);
	}

	// A job that is no longer current was asked to cancel or was outdated by an edit, so it ends without a result.
	// Null means the section has no job.
	if (Manager->IsGeneratingFor(Section))
	{
		Json->SetBoolField(TEXT("job_is_current"), Manager->IsRequestCurrent(Section));
	}
	else
	{
		Json->SetField(TEXT("job_is_current"), MakeShared<FJsonValueNull>());
	}

	// Gathering the warnings also brings the warnings of the section up to date, which can_generate reads.
	TArray<SectionHelpers::FStatusWarning> Warnings;
	SectionHelpers::GatherStatusWarnings(*Section, Warnings);
	AddAnimationFields(*Json, Section);
	Json->SetBoolField(TEXT("can_generate"), Section->CanGenerateAnimation());
	Json->SetArrayField(TEXT("warnings"), SectionHelpers::MakeStatusWarningsJson(Warnings));

	if (const FLastResult* LastResult = GetOrCreateGenerationTracker().FindLastResult(Section))
	{
		const TSharedRef<FJsonObject> LastResultJson = MakeShared<FJsonObject>();
		LastResultJson->SetStringField(TEXT("status"), LexToString(LastResult->Status));
		LastResultJson->SetStringField(TEXT("error"), LastResult->Error);
		LastResultJson->SetNumberField(TEXT("seconds_ago"), FPlatformTime::Seconds() - LastResult->TimeSeconds);
		Json->SetObjectField(TEXT("last_result"), LastResultJson);
	}
	else
	{
		Json->SetField(TEXT("last_result"), MakeShared<FJsonValueNull>());
	}
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GetSequenceGenerationStatus(ULevelSequence* Sequence)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;
	const TCHAR* FunctionName = TEXT("GetSequenceGenerationStatus");

	FString Error;
	const FAnimGenOfflineGenerationManager* Manager = ValidateEditorInstance(this, Error)
		? GetListeningManager(GetOrCreateGenerationTracker(), Error) : nullptr;
	if (!Manager)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (!Sequence)
	{
		RaiseScriptError(FunctionName, TEXT("Sequence is None. Pass a level sequence asset"));
		return FString();
	}

	// Every section is read as GetGenerationStatus reads it, without the warnings, which bring a section up to date and so are no pure read.
	TArray<UAnimGenOfflineGeneratorSection*> Sections;
	FindGeneratorSections(Sequence, Sections);
	const FGenerationTracker& Tracker = GetOrCreateGenerationTracker();
	int32 NumIdle = 0;
	int32 NumQueued = 0;
	int32 NumRunning = 0;
	int32 NumWithAnimation = 0;
	int32 NumNeedsRegenerate = 0;
	int32 NumUpToDate = 0;
	double SumPendingProgress = 0.0;
	TArray<TSharedPtr<FJsonValue>> SectionValues;
	SectionValues.Reserve(Sections.Num());
	for (const UAnimGenOfflineGeneratorSection* Section : Sections)
	{
		if (!Section)
		{
			continue;
		}
		const TCHAR* State = GetStateName(*Manager, Section);
		const bool bQueued = FCString::Strcmp(State, TEXT("queued")) == 0;
		const bool bIdle = FCString::Strcmp(State, TEXT("idle")) == 0;
		const bool bHasAnimation = HasGeneratedAnimation(*Section);
		const bool bNeedsRegenerate = Section->GetNeedsRegenerate();
		const double Progress = bIdle ? 0.0 : static_cast<double>(Manager->GetProgress(Section).Get(0.0f));
		NumIdle += bIdle ? 1 : 0;
		NumQueued += bQueued ? 1 : 0;
		NumRunning += !bIdle && !bQueued ? 1 : 0;
		NumWithAnimation += bHasAnimation ? 1 : 0;
		NumNeedsRegenerate += bNeedsRegenerate ? 1 : 0;
		NumUpToDate += bIdle && bHasAnimation && !bNeedsRegenerate ? 1 : 0;
		SumPendingProgress += bIdle ? 0.0 : Progress;

		const TSharedRef<FJsonObject> SectionJson = MakeShared<FJsonObject>();
		SectionJson->SetStringField(TEXT("section"), Section->GetPathName());
		SectionHelpers::SetSectionIdentityFields(*SectionJson, SectionHelpers::MakeSectionIdentity(*Section));
		SectionJson->SetStringField(TEXT("state"), State);
		SectionJson->SetStringField(TEXT("stage"), GetStageName(*Manager, Section));
		SectionJson->SetNumberField(TEXT("progress"), Progress);
		SectionJson->SetBoolField(TEXT("has_animation"), bHasAnimation);
		SectionJson->SetBoolField(TEXT("needs_regenerate"), bNeedsRegenerate);
		SectionJson->SetBoolField(TEXT("is_up_to_date"), bIdle && bHasAnimation && !bNeedsRegenerate);
		if (const FLastResult* LastResult = Tracker.FindLastResult(Section))
		{
			const TSharedRef<FJsonObject> LastResultJson = MakeShared<FJsonObject>();
			LastResultJson->SetStringField(TEXT("status"), LexToString(LastResult->Status));
			LastResultJson->SetStringField(TEXT("error"), LastResult->Error);
			SectionJson->SetObjectField(TEXT("last_result"), LastResultJson);
		}
		else
		{
			SectionJson->SetField(TEXT("last_result"), MakeShared<FJsonValueNull>());
		}
		SectionValues.Add(MakeShared<FJsonValueObject>(SectionJson));
	}

	// The sequence runs while one of its sections runs, and waits while one of them only waits in the queue.
	const int32 NumPending = NumQueued + NumRunning;
	const TCHAR* SequenceState = NumRunning > 0 ? TEXT("running") : (NumQueued > 0 ? TEXT("queued") : TEXT("idle"));
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("sequence"), Sequence->GetPathName());
	Json->SetStringField(TEXT("state"), SequenceState);
	Json->SetNumberField(TEXT("num_sections"), SectionValues.Num());
	Json->SetNumberField(TEXT("num_idle"), NumIdle);
	Json->SetNumberField(TEXT("num_queued"), NumQueued);
	Json->SetNumberField(TEXT("num_running"), NumRunning);
	Json->SetNumberField(TEXT("num_with_animation"), NumWithAnimation);
	Json->SetNumberField(TEXT("num_needs_regenerate"), NumNeedsRegenerate);
	Json->SetNumberField(TEXT("num_up_to_date"), NumUpToDate);
	const bool bAllUpToDate = !SectionValues.IsEmpty() && NumUpToDate == SectionValues.Num();
	Json->SetBoolField(TEXT("all_up_to_date"), bAllUpToDate);
	Json->SetNumberField(TEXT("progress"), NumPending > 0 ? SumPendingProgress / NumPending : (bAllUpToDate ? 1.0 : 0.0));
	Json->SetBoolField(TEXT("is_busy"), Manager->IsBusy());
	Json->SetField(TEXT("active_section"), MakeJsonObjectPath(Manager->GetActiveSection()));
	Json->SetArrayField(TEXT("sections"), SectionValues);
	return JsonToString(Json);
}

void UAnimGenOfflineScriptingSubsystem::CancelGeneration(UAnimGenOfflineGeneratorSection* Section)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	// A section that was removed from its track can still have a job, so only a deleted section is refused.
	FString Error;
	FAnimGenOfflineGenerationManager* Manager = ValidateEditorInstance(this, Error)
		? GetListeningManager(GetOrCreateGenerationTracker(), Error) : nullptr;
	if (Manager && Section && !IsValid(Section))
	{
		Error = TEXT("the section was deleted");
	}
	if (!Manager || !Error.IsEmpty())
	{
		RaiseScriptError(TEXT("CancelGeneration"), Error);
		return;
	}
	if (Section)
	{
		Manager->CancelRequestsFor(Section);
	}
	else
	{
		Manager->CancelAll();
	}
}

void UAnimGenOfflineScriptingSubsystem::ClearAnimation(UAnimGenOfflineGeneratorSection* Section)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	if (!Section || !IsValid(Section))
	{
		Error = Section ? TEXT("the section was deleted") : TEXT("the section is null. Pass a Generated Animation section, such as the one AddCharacter returns");
	}
	else if (!Section->HasStartFrame() || !Section->HasEndFrame())
	{
		// The Sequencer that shows the section evaluates it after the clear, and the evaluation asserts on a range without bounds.
		Error = TEXT("the section has no closed range. Give it a start and an end frame with SetSectionRange first");
	}
	if (!Error.IsEmpty() || !Section || !ValidateEditorInstance(this, Error) || !GetListeningManager(GetOrCreateGenerationTracker(), Error))
	{
		RaiseScriptError(TEXT("ClearAnimation"), Error);
		return;
	}
	{
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		FAnimGenOfflineEditorHelpers::ClearAnimation(*Section);
	}

	// A Sequencer that shows the section has to evaluate again to drop the cleared pose.
	const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
	const UMovieSceneSequence* FocusedSequence = Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
	if (Sequencer.IsValid() && FocusedSequence && FocusedSequence->GetMovieScene() == FindMovieScene(Section))
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}
}

void UAnimGenOfflineScriptingSubsystem::SetActiveVariation(UAnimGenOfflineGeneratorSection* Section, int32 VariationIndex)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;

	FString Error;
	const TSharedPtr<ISequencer> Sequencer = OpenSequencerForSection(Section, Error);
	if (!Sequencer.IsValid() || !Section)
	{
		RaiseScriptError(TEXT("SetActiveVariation"), Error);
		return;
	}
	// Switching bakes the variation onto the character over the range of the section, which needs both of its bounds.
	if (!Section->HasStartFrame() || !Section->HasEndFrame())
	{
		RaiseScriptError(TEXT("SetActiveVariation"),
			TEXT("the section has no closed range. Give it a start and an end frame with SetSectionRange first"));
		return;
	}
	const int32 NumVariations = Section->GetNumGeneratedVariations();
	if (NumVariations == 0)
	{
		RaiseScriptError(TEXT("SetActiveVariation"), GenerationHelpers::HasGeneratedAnimation(*Section)
			? FString(TEXT("the animation of the section has no stored variations to switch between, its pose generator made a single animation"))
			: MakeNoGeneratedAnimationError());
		return;
	}
	if (VariationIndex < 0 || VariationIndex >= NumVariations)
	{
		RaiseScriptError(TEXT("SetActiveVariation"), FString::Printf(
			TEXT("variation %d does not exist, the section has %d variations with the indices 0 to %d"), VariationIndex, NumVariations, NumVariations - 1));
		return;
	}

	FScopedLogCapture LogCapture;
	{
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);
		FAnimGenOfflineEditorHelpers::SetActiveVariation(*Sequencer, *Section, VariationIndex);
	}
	if (Section->GetActiveVariationIndex() != VariationIndex || Section->GetBakedVariationIndex() != VariationIndex)
	{
		RaiseScriptError(TEXT("SetActiveVariation"), FString::Printf(TEXT("variation %d could not be baked onto the character. %s"),
			VariationIndex, *LogCapture.GetSummary()));
	}
}

FString UAnimGenOfflineScriptingSubsystem::ExportAnimation(UAnimGenOfflineGeneratorSection* Section, const FString& OutputAssetPath, bool bSave)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	if (!PrepareExport(Section, Error) || !Section)
	{
		RaiseScriptError(TEXT("ExportAnimation"), Error);
		return FString();
	}
	const FSoftObjectPath PreviousOutputAsset = Section->GetExportOutputAssetPath();
	const FString RequestedPath = OutputAssetPath.TrimStartAndEnd().IsEmpty() ? GetStoredOutputPath(*Section) : OutputAssetPath;
	if (RequestedPath.IsEmpty())
	{
		RaiseScriptError(TEXT("ExportAnimation"),
			TEXT("the section has no output asset, pass OutputAssetPath such as /Game/Animations/Walk"));
		return FString();
	}
	FString ObjectPath;
	bool bReplacesAsset = false;
	if (!ResolveAnimSequenceExportPath(RequestedPath, bSave, ObjectPath, Error, &bReplacesAsset))
	{
		RaiseScriptError(TEXT("ExportAnimation"), Error);
		return FString();
	}

	// The section only records an undo step when the export gives it another output asset. That edit is no generation input,
	// so it must not mark the animation as outdated.
	const bool bChangesOutputAsset = PreviousOutputAsset.ToString() != ObjectPath || Section->GetOutputAssetPath() != ObjectPath;
	const FScopedSectionDirtyRestore DirtyRestore(*Section);
	TOptional<FScopedAutoGenerateSuppression> AutoGenerateSuppression;
	TOptional<SectionHelpers::FScriptingTransaction> Transaction;
	if (bChangesOutputAsset)
	{
		AutoGenerateSuppression.Emplace();
		Transaction.Emplace(LOCTEXT("SetExportOutputAsset", "Set Export Output Asset"));
		Section->Modify();
	}
	const UAnimSequence* Exported = ExportToPath(*Section, ObjectPath, bSave, false, Error);
	if (!Exported)
	{
		if (bChangesOutputAsset)
		{
			// The section is as it was, so the sequence must not look edited either.
			Section->SetExportOutputAssetPath(PreviousOutputAsset);
			Transaction->CancelUnchanged();
			DirtyRestore.RestoreUnchanged();
		}
		RaiseScriptError(TEXT("ExportAnimation"), Error);
		return FString();
	}
	return JsonToString(MakeExportResultJson(*Exported, bSave, bReplacesAsset));
}

FString UAnimGenOfflineScriptingSubsystem::ExportAllVariations(UAnimGenOfflineGeneratorSection* Section,
	const FString& OutputAssetPathPrefix, bool bSave)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	if (!PrepareExport(Section, Error) || !Section)
	{
		RaiseScriptError(TEXT("ExportAllVariations"), Error);
		return FString();
	}
	FString Prefix = OutputAssetPathPrefix.TrimStartAndEnd();
	if (Prefix.IsEmpty())
	{
		Prefix = GetStoredOutputPath(*Section);
	}
	int32 DotIndex = INDEX_NONE;
	if (Prefix.FindChar(TEXT('.'), DotIndex))
	{
		Prefix.LeftInline(DotIndex);
	}
	if (Prefix.IsEmpty())
	{
		RaiseScriptError(TEXT("ExportAllVariations"),
			TEXT("the section has no output asset, pass OutputAssetPathPrefix such as /Game/Animations/Walk"));
		return FString();
	}

	// A generator that stores no variations still has its one animation, which exports as variation zero.
	const TArray<FAnimGenOfflineGeneratedVariation>& Variations = Section->GetGeneratedVariations();
	const int32 NumExports = FMath::Max(Variations.Num(), 1);
	TArray<FString> ObjectPaths;
	TArray<bool> ReplacesAsset;
	ObjectPaths.SetNum(NumExports);
	ReplacesAsset.Init(false, NumExports);
	for (int32 VariationIndex = 0; VariationIndex < NumExports; ++VariationIndex)
	{
		if (!ResolveAnimSequenceExportPath(FString::Printf(TEXT("%s_%d"), *Prefix, VariationIndex), bSave, ObjectPaths[VariationIndex], Error,
			&ReplacesAsset[VariationIndex]))
		{
			RaiseScriptError(TEXT("ExportAllVariations"), Error);
			return FString();
		}
	}

	const FScopedExportOutputRestore OutputRestore(*Section);
	TArray<TSharedPtr<FJsonValue>> AssetValues;
	AssetValues.Reserve(NumExports);
	for (int32 VariationIndex = 0; VariationIndex < NumExports; ++VariationIndex)
	{
		const UAnimSequence* Exported = nullptr;
		if (Variations.IsValidIndex(VariationIndex))
		{
			const FScopedFrameDataOverride FrameDataOverride(*Section);
			Section->GetFrameData() = Variations[VariationIndex].FrameData;
			Exported = ExportToPath(*Section, ObjectPaths[VariationIndex], bSave, false, Error);
		}
		else
		{
			Exported = ExportToPath(*Section, ObjectPaths[VariationIndex], bSave, false, Error);
		}
		if (!Exported)
		{
			RaiseScriptError(TEXT("ExportAllVariations"), FString::Printf(TEXT("variation %d: %s. %d variations were exported before it"),
				VariationIndex, *Error, AssetValues.Num()));
			return FString();
		}
		const TSharedRef<FJsonObject> AssetJson = MakeExportResultJson(*Exported, bSave, ReplacesAsset[VariationIndex]);
		AssetJson->SetNumberField(TEXT("variation_index"), VariationIndex);
		AssetJson->SetNumberField(TEXT("variation"), VariationIndex);
		AssetValues.Add(MakeShared<FJsonValueObject>(AssetJson));
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("num_exported"), AssetValues.Num());
	Json->SetArrayField(TEXT("assets"), AssetValues);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::ExportAnimationRange(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame, int32 EndFrame,
	const FString& OutputAssetPath, bool bSave)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	FString ObjectPath;
	FGeneratedAnimation Animation;
	bool bReplacesAsset = false;
	if (!PrepareExport(Section, Error) || !Section || !FindGeneratedAnimation(Section, Animation, Error)
		|| !ResolveAnimSequenceExportPath(OutputAssetPath, bSave, ObjectPath, Error, &bReplacesAsset))
	{
		RaiseScriptError(TEXT("ExportAnimationRange"), Error);
		return FString();
	}

	// The exporter reads the frame data of the section, whose frames line up with the frames of the baked animation.
	Animation.NumFrames = Section->GetFrameData().GetNumFrames();
	Animation.FrameRate = Section->GetFrameData().GetFrameRate();
	double StartKeyPosition = 0.0;
	double EndKeyPosition = 0.0;
	if (!DisplayFrameToKeyPosition(Animation, StartFrame, false, StartKeyPosition, Error)
		|| !DisplayFrameToKeyPosition(Animation, EndFrame, true, EndKeyPosition, Error))
	{
		RaiseScriptError(TEXT("ExportAnimationRange"), Error);
		return FString();
	}
	const int32 StartIndex = FMath::RoundToInt32(StartKeyPosition);
	const int32 EndIndex = FMath::RoundToInt32(EndKeyPosition);
	if (EndIndex <= StartIndex)
	{
		RaiseScriptError(TEXT("ExportAnimationRange"), FString::Printf(
			TEXT("the range %d to %d holds no frames, EndFrame must be at least one generated frame after StartFrame"), StartFrame, EndFrame));
		return FString();
	}

	// The pose at EndFrame closes the last frame of the range, so the asset ends exactly on it and a range between two equal
	// poses loops without a held frame. A range that ends where the animation ends has no such pose and holds its last frame.
	const bool bHasClosingKey = EndIndex < Animation.NumFrames;
	const FScopedExportOutputRestore OutputRestore(*Section);
	const FScopedFrameDataOverride FrameDataOverride(*Section);
	Section->GetFrameData() = MakeFrameRange(FrameDataOverride.ActiveFrameData, StartIndex, bHasClosingKey ? EndIndex + 1 : EndIndex);
	const UAnimSequence* Exported = ExportToPath(*Section, ObjectPath, bSave, bHasClosingKey, Error);
	if (!Exported)
	{
		RaiseScriptError(TEXT("ExportAnimationRange"), Error);
		return FString();
	}
	// The range is made of whole generated frames, so at a display rate that differs from the rate of the generator it can
	// start and end between the display frames that were asked for. The result reports the frames it really holds.
	const double ExportedStartFrame = KeyPositionToDisplayFrame(Animation, static_cast<double>(StartIndex));
	const double ExportedEndFrame = KeyPositionToDisplayFrame(Animation, static_cast<double>(EndIndex));
	const int32 LastPoseIndex = bHasClosingKey ? EndIndex : EndIndex - 1;
	const TSharedRef<FJsonObject> Json = MakeExportResultJson(*Exported, bSave, bReplacesAsset);
	SetJsonFrameRange(*Json, ExportedStartFrame, KeyPositionToDisplayFrame(Animation, static_cast<double>(LastPoseIndex)),
		KeyPositionToDisplayFrame(Animation, static_cast<double>(LastPoseIndex + 1)), !bHasClosingKey);
	Json->SetNumberField(TEXT("requested_start_frame"), StartFrame);
	Json->SetNumberField(TEXT("requested_end_frame"), EndFrame);
	Json->SetBoolField(TEXT("rounded"), !FMath::IsNearlyEqual(ExportedStartFrame, static_cast<double>(StartFrame), DisplayFrameTolerance)
		|| !FMath::IsNearlyEqual(ExportedEndFrame, static_cast<double>(EndFrame), DisplayFrameTolerance));
	Json->SetBoolField(TEXT("has_closing_key"), bHasClosingKey);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::ExportAllAnimations(ULevelSequence* Sequence, bool bSave)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	const TSharedPtr<ISequencer> Sequencer = OpenSequencer(Sequence, Error);
	if (!Sequencer.IsValid() || !Sequence)
	{
		RaiseScriptError(TEXT("ExportAllAnimations"), Error);
		return FString();
	}

	// An export stores the object path of its asset on the section. A section whose stored path has another form changes,
	// which is recorded as one undo step for the whole batch and does not mark any animation as outdated.
	TArray<UAnimGenOfflineGeneratorSection*> Sections;
	FindGeneratorSections(Sequence, Sections);
	bool bChangesAnySection = false;
	FString StoredPath;
	FString ObjectPath;
	FString ScratchPath;
	FString Reason;
	for (const UAnimGenOfflineGeneratorSection* Section : Sections)
	{
		if (!Section || !Section->HasStartFrame() || !Section->HasEndFrame())
		{
			continue;
		}
		GetStoredOutputPath(*Section, StoredPath);
		ObjectPath.Reset();
		Reason.Reset();
		bChangesAnySection |= !StoredPath.IsEmpty() && ResolveAnimSequenceExportPath(StoredPath, false, ObjectPath, Reason)
			&& DiffersFromStoredOutput(*Section, ObjectPath, ScratchPath);
	}
	TOptional<FScopedAutoGenerateSuppression> AutoGenerateSuppression;
	TOptional<SectionHelpers::FScriptingTransaction> Transaction;
	if (bChangesAnySection)
	{
		AutoGenerateSuppression.Emplace();
		Transaction.Emplace(LOCTEXT("SyncExportOutputAssets", "Set Export Output Assets"));
	}

	int32 NumExported = 0;
	int32 NumSkipped = 0;
	int32 NumFailed = 0;
	TArray<TSharedPtr<FJsonValue>> SectionValues;
	SectionValues.Reserve(Sections.Num());
	for (UAnimGenOfflineGeneratorSection* Section : Sections)
	{
		if (!Section)
		{
			continue;
		}
		const TSharedRef<FJsonObject> SectionJson = MakeShared<FJsonObject>();
		SectionJson->SetStringField(TEXT("section"), Section->GetPathName());
		const UAnimSequence* Exported = nullptr;
		bool bReplacesAsset = false;
		bool bSkipped = true;
		GetStoredOutputPath(*Section, StoredPath);
		ObjectPath.Reset();
		Reason.Reset();
		if (!Section->HasStartFrame() || !Section->HasEndFrame())
		{
			Reason = TEXT("no_closed_range");
		}
		else if (!Section->GetIncludeInBatchExport())
		{
			Reason = TEXT("excluded_from_batch_export");
		}
		else if (StoredPath.IsEmpty())
		{
			Reason = TEXT("no_output_asset");
		}
		else if (!ResolveAnimSequenceExportPath(StoredPath, bSave, ObjectPath, Reason, &bReplacesAsset))
		{
			bSkipped = false;
		}
		else
		{
			if (bChangesAnySection && DiffersFromStoredOutput(*Section, ObjectPath, ScratchPath))
			{
				Section->Modify();
				Section->SetExportOutputAssetPath(FSoftObjectPath(ObjectPath));
			}
			switch (FAnimGenOfflineEditorHelpers::GetBatchExportSkipReason(*Section))
			{
			case EAnimGenOfflineBatchExportSkipReason::None:
				bSkipped = false;
				Exported = ExportToPath(*Section, ObjectPath, bSave, false, Reason);
				break;
			case EAnimGenOfflineBatchExportSkipReason::ExcludedFromBatchExport:
				Reason = TEXT("excluded_from_batch_export");
				break;
			case EAnimGenOfflineBatchExportSkipReason::NotGenerated:
				Reason = TEXT("not_generated");
				break;
			case EAnimGenOfflineBatchExportSkipReason::RequiresMainMeshBake:
				Reason = TEXT("requires_main_mesh_bake");
				break;
			default:
				Reason = TEXT("no_output_asset");
				break;
			}
		}
		NumExported += Exported ? 1 : 0;
		NumSkipped += bSkipped ? 1 : 0;
		NumFailed += !Exported && !bSkipped ? 1 : 0;
		const TCHAR* FinishedStatus = Exported ? TEXT("exported") : TEXT("failed");
		SectionJson->SetStringField(TEXT("status"), bSkipped ? TEXT("skipped") : FinishedStatus);
		SectionJson->SetField(TEXT("asset"), MakeJsonObjectPath(Exported));
		SectionJson->SetBoolField(TEXT("saved"), Exported && bSave);
		SectionJson->SetBoolField(TEXT("replaced_existing"), Exported && bReplacesAsset);
		SectionJson->SetStringField(TEXT("reason"), Reason);
		SectionValues.Add(MakeShared<FJsonValueObject>(SectionJson));
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("num_exported"), NumExported);
	Json->SetNumberField(TEXT("num_skipped"), NumSkipped);
	Json->SetNumberField(TEXT("num_failed"), NumFailed);
	Json->SetArrayField(TEXT("sections"), SectionValues);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GetGeneratedBoneTransforms(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames,
	const TArray<FName>& BoneNames, bool bWorldSpace)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	FGeneratedAnimation Animation;
	if (!FindGeneratedAnimation(Section, Animation, Error) || !Animation.Skeleton || !Section)
	{
		RaiseScriptError(TEXT("GetGeneratedBoneTransforms"), Error);
		return FString();
	}
	const FReferenceSkeleton& RefSkeleton = Animation.Skeleton->GetReferenceSkeleton();

	FSampledPoses Poses;
	TArray<FName> ResolvedBoneNames;
	if (BoneNames.IsEmpty())
	{
		Poses.BoneIndices.Add(Animation.PelvisBoneIndex);
		ResolvedBoneNames.Add(RefSkeleton.GetBoneName(Animation.PelvisBoneIndex));
	}
	if (!ResolveBoneNames(Animation, BoneNames, Poses.BoneIndices, ResolvedBoneNames, Error))
	{
		RaiseScriptError(TEXT("GetGeneratedBoneTransforms"), Error);
		return FString();
	}

	if (Frames.IsEmpty())
	{
		Poses.KeyPositions.SetNum(Animation.NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < Animation.NumFrames; ++FrameIndex)
		{
			Poses.KeyPositions[FrameIndex] = static_cast<double>(FrameIndex);
		}
	}
	else
	{
		Poses.KeyPositions.SetNum(Frames.Num());
		bool bWasExclusiveEnd = false;
		for (int32 FrameIndex = 0; FrameIndex < Frames.Num(); ++FrameIndex)
		{
			if (!ResolveReadKeyPosition(Animation, Frames[FrameIndex], Poses.KeyPositions[FrameIndex], bWasExclusiveEnd, Error))
			{
				RaiseScriptError(TEXT("GetGeneratedBoneTransforms"), Error);
				return FString();
			}
		}
	}
	SamplePoses(Animation, Poses);
	TArray<FVector> RootLocations;
	SampleRootLocations(Animation, RootLocations);

	const UMovieScene* MovieScene = Animation.MovieScene;
	const double FrameRate = Animation.FrameRate.AsDecimal();
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("section"), Section->GetPathName());
	Json->SetStringField(TEXT("space"), bWorldSpace ? TEXT("world") : TEXT("root"));
	Json->SetNumberField(TEXT("frame_rate"), FrameRate);
	Json->SetNumberField(TEXT("num_frames"), Animation.NumFrames);
	SetAnimationFrameRange(*Json, Animation, 0, Animation.NumFrames - 1);
	Json->SetNumberField(TEXT("display_rate"), MovieScene ? MovieScene->GetDisplayRate().AsDecimal() : 0.0);
	Json->SetField(TEXT("skeleton"), MakeJsonObjectPath(Animation.Skeleton));
	Json->SetArrayField(TEXT("bone_names"), MakeJsonNameArray(ResolvedBoneNames));

	TArray<FString> BoneNameTexts;
	BoneNameTexts.Reserve(ResolvedBoneNames.Num());
	for (const FName& ResolvedBoneName : ResolvedBoneNames)
	{
		BoneNameTexts.Add(ResolvedBoneName.ToString());
	}
	TArray<TSharedPtr<FJsonValue>> FrameValues;
	FrameValues.Reserve(Poses.KeyPositions.Num());
	for (int32 SampleIndex = 0; SampleIndex < Poses.KeyPositions.Num(); ++SampleIndex)
	{
		const double KeyPosition = Poses.KeyPositions[SampleIndex];
		const FTransform& RootTransform = Poses.RootTransforms[SampleIndex];
		const TSharedRef<FJsonObject> FrameJson = MakeShared<FJsonObject>();
		FrameJson->SetNumberField(TEXT("frame"), KeyPositionToDisplayFrame(Animation, KeyPosition));
		FrameJson->SetNumberField(TEXT("time"), KeyPosition / FrameRate);
		FrameJson->SetObjectField(TEXT("root"), MakeJsonTransform(RootTransform));
		FrameJson->SetNumberField(TEXT("facing_yaw"), Poses.FacingYaws[SampleIndex]);
		FrameJson->SetNumberField(TEXT("speed"), CalcRootSpeed(RootLocations, KeyPosition, FrameRate));
		const TSharedRef<FJsonObject> BonesJson = MakeShared<FJsonObject>();
		for (int32 RequestedBoneIndex = 0; RequestedBoneIndex < BoneNameTexts.Num(); ++RequestedBoneIndex)
		{
			const FTransform& RootRelativeTransform = Poses.GetBoneTransform(SampleIndex, RequestedBoneIndex);
			BonesJson->SetObjectField(BoneNameTexts[RequestedBoneIndex],
				MakeJsonTransform(bWorldSpace ? RootRelativeTransform * RootTransform : RootRelativeTransform));
		}
		FrameJson->SetObjectField(TEXT("bones"), BonesJson);
		FrameValues.Add(MakeShared<FJsonValueObject>(FrameJson));
	}
	Json->SetArrayField(TEXT("frames"), FrameValues);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GetGeneratedMotionSummary(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame, int32 EndFrame)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	FGeneratedAnimation Animation;
	if (!FindGeneratedAnimation(Section, Animation, Error) || !Animation.Skeleton || !Section)
	{
		RaiseScriptError(TEXT("GetGeneratedMotionSummary"), Error);
		return FString();
	}

	// Equal frames, the defaults, read the whole animation. Otherwise the window runs from StartFrame to EndFrame, both read.
	// An end after the last generated frame, such as the end_frame_exclusive of the section, stands for that frame.
	const bool bWholeAnimation = StartFrame == EndFrame;
	int32 FirstFrameIndex = 0;
	int32 LastFrameIndex = Animation.NumFrames - 1;
	bool bEndWasExclusive = false;
	if (!bWholeAnimation)
	{
		double StartKeyPosition = 0.0;
		double EndKeyPosition = 0.0;
		bool bStartWasExclusive = false;
		if (!ResolveReadKeyPosition(Animation, StartFrame, StartKeyPosition, bStartWasExclusive, Error)
			|| !ResolveReadKeyPosition(Animation, EndFrame, EndKeyPosition, bEndWasExclusive, Error))
		{
			RaiseScriptError(TEXT("GetGeneratedMotionSummary"), Error);
			return FString();
		}
		FirstFrameIndex = FMath::RoundToInt32(StartKeyPosition);
		LastFrameIndex = FMath::Min(FMath::RoundToInt32(EndKeyPosition), Animation.NumFrames - 1);
		if (LastFrameIndex <= FirstFrameIndex)
		{
			RaiseScriptError(TEXT("GetGeneratedMotionSummary"), FString::Printf(
				TEXT("the window %d to %d holds no motion, EndFrame must be at least one generated frame after StartFrame. Both frames are read. Pass no frames to read the whole animation"),
				StartFrame, EndFrame));
			return FString();
		}
	}

	const TSharedRef<FJsonObject> Json = MakeMotionSummaryJson(Animation, FirstFrameIndex, LastFrameIndex, bWholeAnimation);
	if (Json->Values.IsEmpty())
	{
		RaiseScriptError(TEXT("GetGeneratedMotionSummary"), TEXT("the generated animation of the section could not be read, generate it again"));
		return FString();
	}
	if (bWholeAnimation)
	{
		Json->SetField(TEXT("requested_start_frame"), MakeShared<FJsonValueNull>());
		Json->SetField(TEXT("requested_end_frame"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Json->SetNumberField(TEXT("requested_start_frame"), StartFrame);
		Json->SetNumberField(TEXT("requested_end_frame"), EndFrame);
	}
	Json->SetBoolField(TEXT("end_frame_was_exclusive"), bEndWasExclusive);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GetGeneratedPoseDifference(UAnimGenOfflineGeneratorSection* Section, int32 FrameA, int32 FrameB,
	const TArray<FName>& BoneNames, float VelocityWindowSeconds)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;

	FString Error;
	FGeneratedAnimation Animation;
	if (!FindGeneratedAnimation(Section, Animation, Error) || !Animation.Skeleton || !Animation.DataModel || !Section)
	{
		RaiseScriptError(TEXT("GetGeneratedPoseDifference"), Error);
		return FString();
	}
	const double FrameRate = Animation.FrameRate.AsDecimal();
	if (!ValidateSeamVelocityWindow(VelocityWindowSeconds, Error))
	{
		RaiseScriptError(TEXT("GetGeneratedPoseDifference"), Error);
		return FString();
	}
	const FReferenceSkeleton& RefSkeleton = Animation.Skeleton->GetReferenceSkeleton();

	// The pelvis is always read first. Without bone names every animated bone below the root is compared.
	FSampledPoses Poses;
	TArray<FName> ResolvedBoneNames;
	Poses.bSampleLocalRotations = true;
	Poses.BoneIndices.Add(Animation.PelvisBoneIndex);
	ResolvedBoneNames.Add(RefSkeleton.GetBoneName(Animation.PelvisBoneIndex));
	if (BoneNames.IsEmpty())
	{
		for (int32 BoneIndex = 1; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			if (Animation.DataModel->IsValidBoneTrackName(RefSkeleton.GetBoneName(BoneIndex)))
			{
				Poses.BoneIndices.Add(BoneIndex);
				ResolvedBoneNames.Add(RefSkeleton.GetBoneName(BoneIndex));
			}
		}
	}
	else if (!ResolveBoneNames(Animation, BoneNames, Poses.BoneIndices, ResolvedBoneNames, Error))
	{
		RaiseScriptError(TEXT("GetGeneratedPoseDifference"), Error);
		return FString();
	}
	Poses.KeyPositions.SetNum(2);
	bool bFrameAWasExclusiveEnd = false;
	bool bFrameBWasExclusiveEnd = false;
	if (!ResolveReadKeyPosition(Animation, FrameA, Poses.KeyPositions[0], bFrameAWasExclusiveEnd, Error)
		|| !ResolveReadKeyPosition(Animation, FrameB, Poses.KeyPositions[1], bFrameBWasExclusiveEnd, Error))
	{
		RaiseScriptError(TEXT("GetGeneratedPoseDifference"), Error);
		return FString();
	}
	SamplePoses(Animation, Poses);
	if (Poses.RootTransforms.Num() != 2 || Poses.FacingYaws.Num() != 2 || Poses.BoneTransforms.Num() != 2 * Poses.BoneIndices.Num())
	{
		RaiseScriptError(TEXT("GetGeneratedPoseDifference"), TEXT("the generated animation of the section could not be read, generate it again"));
		return FString();
	}

	const FTransform& RootA = Poses.RootTransforms[0];
	const FTransform& RootB = Poses.RootTransforms[1];
	double MaxRotationDifference = 0.0;
	double SumRotationDifference = 0.0;
	double MaxPositionDifference = 0.0;
	double SumPositionDifference = 0.0;
	double MaxWorldPositionDifference = 0.0;
	int32 MaxRotationBone = INDEX_NONE;
	int32 MaxPositionBone = INDEX_NONE;
	int32 NumComparedBones = 0;
	const TSharedRef<FJsonObject> BonesJson = MakeShared<FJsonObject>();
	for (int32 RequestedBoneIndex = 1; RequestedBoneIndex < Poses.BoneIndices.Num(); ++RequestedBoneIndex)
	{
		const FTransform& BoneA = Poses.GetBoneTransform(0, RequestedBoneIndex);
		const FTransform& BoneB = Poses.GetBoneTransform(1, RequestedBoneIndex);
		const double RotationDifference = FMath::RadiansToDegrees(
			Poses.GetLocalRotation(0, RequestedBoneIndex).AngularDistance(Poses.GetLocalRotation(1, RequestedBoneIndex)));
		const double PositionDifference = FVector::Dist(BoneA.GetLocation(), BoneB.GetLocation());
		const double WorldPositionDifference = FVector::Dist((BoneA * RootA).GetLocation(), (BoneB * RootB).GetLocation());
		const TSharedRef<FJsonObject> BoneJson = MakeShared<FJsonObject>();
		BoneJson->SetNumberField(TEXT("rotation_difference"), RotationDifference);
		BoneJson->SetNumberField(TEXT("position_difference"), PositionDifference);
		BoneJson->SetNumberField(TEXT("world_position_difference"), WorldPositionDifference);
		BonesJson->SetObjectField(ResolvedBoneNames[RequestedBoneIndex].ToString(), BoneJson);

		// The root bone turns and moves with the travel of the character, so it is reported apart and not as a pose difference.
		if (Poses.BoneIndices[RequestedBoneIndex] == 0)
		{
			continue;
		}
		++NumComparedBones;
		SumRotationDifference += RotationDifference;
		SumPositionDifference += PositionDifference;
		MaxWorldPositionDifference = FMath::Max(MaxWorldPositionDifference, WorldPositionDifference);
		if (RotationDifference > MaxRotationDifference || MaxRotationBone == INDEX_NONE)
		{
			MaxRotationDifference = RotationDifference;
			MaxRotationBone = RequestedBoneIndex;
		}
		if (PositionDifference > MaxPositionDifference || MaxPositionBone == INDEX_NONE)
		{
			MaxPositionDifference = PositionDifference;
			MaxPositionBone = RequestedBoneIndex;
		}
	}

	const FTransform& PelvisA = Poses.GetBoneTransform(0, 0);
	const FTransform& PelvisB = Poses.GetBoneTransform(1, 0);
	const FVector RootTranslation = RootB.GetLocation() - RootA.GetLocation();
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("section"), Section->GetPathName());
	Json->SetNumberField(TEXT("frame_a"), KeyPositionToDisplayFrame(Animation, Poses.KeyPositions[0]));
	Json->SetNumberField(TEXT("frame_b"), KeyPositionToDisplayFrame(Animation, Poses.KeyPositions[1]));
	Json->SetNumberField(TEXT("num_bones"), NumComparedBones);
	Json->SetNumberField(TEXT("max_rotation_difference"), MaxRotationDifference);
	Json->SetNumberField(TEXT("mean_rotation_difference"), NumComparedBones > 0 ? SumRotationDifference / NumComparedBones : 0.0);
	Json->SetStringField(TEXT("max_rotation_bone"), ResolvedBoneNames.IsValidIndex(MaxRotationBone) ? ResolvedBoneNames[MaxRotationBone].ToString() : FString());
	Json->SetNumberField(TEXT("max_position_difference"), MaxPositionDifference);
	Json->SetNumberField(TEXT("mean_position_difference"), NumComparedBones > 0 ? SumPositionDifference / NumComparedBones : 0.0);
	Json->SetStringField(TEXT("max_position_bone"), ResolvedBoneNames.IsValidIndex(MaxPositionBone) ? ResolvedBoneNames[MaxPositionBone].ToString() : FString());
	Json->SetNumberField(TEXT("max_world_position_difference"), MaxWorldPositionDifference);
	Json->SetStringField(TEXT("pelvis_bone"), ResolvedBoneNames[0].ToString());
	Json->SetNumberField(TEXT("pelvis_height_a"), PelvisA.GetLocation().Z);
	Json->SetNumberField(TEXT("pelvis_height_b"), PelvisB.GetLocation().Z);
	Json->SetNumberField(TEXT("pelvis_height_difference"), PelvisB.GetLocation().Z - PelvisA.GetLocation().Z);
	Json->SetNumberField(TEXT("pelvis_world_height_difference"), (PelvisB * RootB).GetLocation().Z - (PelvisA * RootA).GetLocation().Z);
	Json->SetObjectField(TEXT("root_translation"), MakeJsonVector(RootTranslation));
	Json->SetNumberField(TEXT("root_distance"), RootTranslation.Size2D());
	Json->SetNumberField(TEXT("root_yaw_difference"), FMath::FindDeltaAngleDegrees(RootA.Rotator().Yaw, RootB.Rotator().Yaw));
	Json->SetNumberField(TEXT("facing_yaw_difference"), FMath::FindDeltaAngleDegrees(Poses.FacingYaws[0], Poses.FacingYaws[1]));
	Json->SetNumberField(TEXT("requested_frame_a"), FrameA);
	Json->SetNumberField(TEXT("requested_frame_b"), FrameB);
	Json->SetBoolField(TEXT("frame_a_was_exclusive_end"), bFrameAWasExclusiveEnd);
	Json->SetBoolField(TEXT("frame_b_was_exclusive_end"), bFrameBWasExclusiveEnd);

	// The earlier frame is measured over the window after it, the later one over the window before it. For the ends of a loop that is
	// the velocity leaving the start and the one arriving at the end, each split along the facing there.
	TArray<FVector> RootLocations;
	SampleRootLocations(Animation, RootLocations);
	const int32 NumWindowFrames = CalcSeamWindowFrames(VelocityWindowSeconds, FrameRate, Animation.NumFrames,
		FMath::Abs(Poses.KeyPositions[1] - Poses.KeyPositions[0]));
	const bool bAIsEarlier = Poses.KeyPositions[0] <= Poses.KeyPositions[1];
	const FVector VelocityA = CalcRootVelocity(RootLocations, Poses.KeyPositions[0], static_cast<double>(NumWindowFrames), !bAIsEarlier, FrameRate);
	const FVector VelocityB = CalcRootVelocity(RootLocations, Poses.KeyPositions[1], static_cast<double>(NumWindowFrames), bAIsEarlier, FrameRate);
	const FVector2D LocalVelocityA = GetVelocityInFacingSpace(VelocityA, Poses.FacingYaws[0]);
	const FVector2D LocalVelocityB = GetVelocityInFacingSpace(VelocityB, Poses.FacingYaws[1]);
	SetSeamWindowFields(*Json, VelocityWindowSeconds, NumWindowFrames, FrameRate);
	Json->SetObjectField(TEXT("root_velocity_a"), MakeSeamVelocityJson(VelocityA, LocalVelocityA, TEXT("forward"), TEXT("right")));
	Json->SetObjectField(TEXT("root_velocity_b"), MakeSeamVelocityJson(VelocityB, LocalVelocityB, TEXT("forward"), TEXT("right")));
	SetSeamSpeedFields(*Json, VelocityA, VelocityB, LocalVelocityA, LocalVelocityB, TEXT("speed_a"), TEXT("speed_b"));

	// The edge speeds take the world pelvis over the short window on the same sides, so a change of pace within a stride shows.
	const int32 NumEdgeFrames = CalcSeamEdgeWindowFrames(FrameRate, Animation.NumFrames, FMath::Abs(Poses.KeyPositions[1] - Poses.KeyPositions[0]));
	FSampledPoses EdgePoses;
	EdgePoses.BoneIndices.Add(Animation.PelvisBoneIndex);
	EdgePoses.KeyPositions.SetNumZeroed(4);
	bool bHasEdgeWindows[2];
	bHasEdgeWindows[0] = CalcVelocityWindow(Animation.NumFrames, Poses.KeyPositions[0], static_cast<double>(NumEdgeFrames), !bAIsEarlier,
		EdgePoses.KeyPositions[0], EdgePoses.KeyPositions[1]);
	bHasEdgeWindows[1] = CalcVelocityWindow(Animation.NumFrames, Poses.KeyPositions[1], static_cast<double>(NumEdgeFrames), bAIsEarlier,
		EdgePoses.KeyPositions[2], EdgePoses.KeyPositions[3]);
	SamplePoses(Animation, EdgePoses);
	double EdgeSpeeds[2] = {0.0, 0.0};
	if (EdgePoses.RootTransforms.Num() == 4 && EdgePoses.BoneTransforms.Num() == 4)
	{
		for (int32 EndIndex = 0; EndIndex < 2; ++EndIndex)
		{
			const int32 StartSample = 2 * EndIndex;
			const double Span = EdgePoses.KeyPositions[StartSample + 1] - EdgePoses.KeyPositions[StartSample];
			if (!bHasEdgeWindows[EndIndex] || Span <= UE_DOUBLE_SMALL_NUMBER)
			{
				continue;
			}
			const FVector StartLocation = (EdgePoses.GetBoneTransform(StartSample, 0) * EdgePoses.RootTransforms[StartSample]).GetLocation();
			const FVector EndLocation = (EdgePoses.GetBoneTransform(StartSample + 1, 0) * EdgePoses.RootTransforms[StartSample + 1]).GetLocation();
			EdgeSpeeds[EndIndex] = FVector::Dist2D(StartLocation, EndLocation) * FrameRate / Span;
		}
	}
	SetSeamEdgeFields(*Json, EdgeSpeeds[0], EdgeSpeeds[1], TEXT("speed_a"), TEXT("speed_b"), NumEdgeFrames, FrameRate, ResolvedBoneNames[0]);
	Json->SetObjectField(TEXT("bones"), BonesJson);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GetAnimationLoopSeam(UAnimSequence* AnimSequence, float VelocityWindowSeconds)
{
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;
	const TCHAR* FunctionName = TEXT("GetAnimationLoopSeam");

	if (!AnimSequence)
	{
		RaiseScriptError(FunctionName, TEXT("AnimSequence is None. Pass an Anim Sequence asset, such as the asset ExportAnimationRange returns"));
		return FString();
	}
	const IAnimationDataModel* DataModel = AnimSequence->GetDataModel();
	const USkeleton* Skeleton = AnimSequence->GetSkeleton();
	if (!DataModel || !Skeleton || Skeleton->GetReferenceSkeleton().GetNum() < 1)
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("%s has no animation data or no skeleton to read"), *AnimSequence->GetPathName()));
		return FString();
	}
	const int32 NumKeys = DataModel->GetNumberOfKeys();
	const double FrameRate = DataModel->GetFrameRate().AsDecimal();
	if (NumKeys < 2 || !(FrameRate > 0.0))
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("%s has %d keys at %.3f frames per second, a seam needs at least two keys"),
			*AnimSequence->GetPathName(), NumKeys, FrameRate));
		return FString();
	}
	FString WindowError;
	if (!ValidateSeamVelocityWindow(VelocityWindowSeconds, WindowError))
	{
		RaiseScriptError(FunctionName, WindowError);
		return FString();
	}
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
	const int32 LastKey = NumKeys - 1;
	const int32 NumWindowFrames = CalcSeamWindowFrames(VelocityWindowSeconds, FrameRate, NumKeys, static_cast<double>(LastKey));
	const FFrameNumber FirstKeyNumber(0);
	const FFrameNumber LastKeyNumber(LastKey);

	// The root bone carries the travel of an export. A root without a track stays at its reference pose and does not move.
	const FName RootBoneName = RefSkeleton.GetBoneName(0);
	TArray<FTransform> RootTrack;
	if (DataModel->IsValidBoneTrackName(RootBoneName))
	{
		DataModel->GetBoneTrackTransforms(RootBoneName, RootTrack);
	}
	const bool bRootIsAnimated = RootTrack.Num() == NumKeys;
	if (!bRootIsAnimated)
	{
		RootTrack.Init(RefPose[0], NumKeys);
	}
	TArray<FVector> RootLocations;
	RootLocations.SetNumUninitialized(NumKeys);
	for (int32 KeyIndex = 0; KeyIndex < NumKeys; ++KeyIndex)
	{
		RootLocations[KeyIndex] = RootTrack[KeyIndex].GetLocation();
	}

	// The asset holds no facing axis, so the velocities are split along the X and Y axes of the root bone at each end.
	const FVector StartVelocity = CalcRootVelocity(RootLocations, 0.0, static_cast<double>(NumWindowFrames), false, FrameRate);
	const FVector EndVelocity = CalcRootVelocity(RootLocations, static_cast<double>(LastKey), static_cast<double>(NumWindowFrames), true, FrameRate);
	const FVector StartRootVelocity = RootTrack[0].GetRotation().UnrotateVector(StartVelocity);
	const FVector EndRootVelocity = RootTrack[LastKey].GetRotation().UnrotateVector(EndVelocity);
	const FVector2D StartLocalVelocity(StartRootVelocity.X, StartRootVelocity.Y);
	const FVector2D EndLocalVelocity(EndRootVelocity.X, EndRootVelocity.Y);

	// The pose at the first key against the pose at the last key, by the rotation of every animated bone below the root against its parent.
	double MaxRotationDifference = 0.0;
	double SumRotationDifference = 0.0;
	int32 MaxRotationBone = INDEX_NONE;
	int32 NumComparedBones = 0;
	for (int32 BoneIndex = 1; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
	{
		const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
		if (!DataModel->IsValidBoneTrackName(BoneName))
		{
			continue;
		}
		const FQuat FirstRotation = DataModel->GetBoneTrackTransform(BoneName, FirstKeyNumber).GetRotation();
		const FQuat LastRotation = DataModel->GetBoneTrackTransform(BoneName, LastKeyNumber).GetRotation();
		const double RotationDifference = FMath::RadiansToDegrees(FirstRotation.AngularDistance(LastRotation));
		++NumComparedBones;
		SumRotationDifference += RotationDifference;
		if (RotationDifference > MaxRotationDifference || MaxRotationBone == INDEX_NONE)
		{
			MaxRotationDifference = RotationDifference;
			MaxRotationBone = BoneIndex;
		}
	}

	// The height of the pelvis above the root at both ends, through the bones between them.
	const int32 PelvisBoneIndex = FindPelvisBoneIndex(RefSkeleton, nullptr);
	FTransform FirstPelvis = FTransform::Identity;
	FTransform LastPelvis = FTransform::Identity;
	for (int32 BoneIndex = PelvisBoneIndex; BoneIndex > 0; BoneIndex = RefSkeleton.GetParentIndex(BoneIndex))
	{
		const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
		const bool bHasTrack = DataModel->IsValidBoneTrackName(BoneName);
		FirstPelvis = FirstPelvis * (bHasTrack ? DataModel->GetBoneTrackTransform(BoneName, FirstKeyNumber) : RefPose[BoneIndex]);
		LastPelvis = LastPelvis * (bHasTrack ? DataModel->GetBoneTrackTransform(BoneName, LastKeyNumber) : RefPose[BoneIndex]);
	}

	// The edge speeds take the pelvis in the space of the asset over the short window right after the first and before the last key.
	const IAnimationDataModel& Model = *DataModel;
	const auto GetPelvisLocation = [&Model, &RefSkeleton, &RefPose, &RootTrack, PelvisBoneIndex](int32 Key)
		{
			const FFrameNumber KeyNumber(Key);
			FTransform Pelvis = FTransform::Identity;
			for (int32 BoneIndex = PelvisBoneIndex; BoneIndex > 0; BoneIndex = RefSkeleton.GetParentIndex(BoneIndex))
			{
				const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
				Pelvis = Pelvis * (Model.IsValidBoneTrackName(BoneName) ? Model.GetBoneTrackTransform(BoneName, KeyNumber) : RefPose[BoneIndex]);
			}
			return (Pelvis * RootTrack[Key]).GetLocation();
		};
	const int32 NumEdgeFrames = CalcSeamEdgeWindowFrames(FrameRate, NumKeys, static_cast<double>(LastKey));
	const double EdgeSeconds = static_cast<double>(NumEdgeFrames) / FrameRate;
	const double StartEdgeSpeed = FVector::Dist2D(GetPelvisLocation(0), GetPelvisLocation(NumEdgeFrames)) / EdgeSeconds;
	const double EndEdgeSpeed = FVector::Dist2D(GetPelvisLocation(LastKey - NumEdgeFrames), GetPelvisLocation(LastKey)) / EdgeSeconds;

	// An export that ends where its animation ends holds its last pose, so the last key repeats the one before it and the end slows.
	bool bLastKeyRepeatsPrevious = RootTrack[LastKey].Equals(RootTrack[LastKey - 1], UE_KINDA_SMALL_NUMBER);
	const FFrameNumber PreviousKeyNumber(LastKey - 1);
	for (int32 BoneIndex = 1; BoneIndex < RefSkeleton.GetNum() && bLastKeyRepeatsPrevious; ++BoneIndex)
	{
		const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
		if (Model.IsValidBoneTrackName(BoneName)
			&& !Model.GetBoneTrackTransform(BoneName, LastKeyNumber).Equals(Model.GetBoneTrackTransform(BoneName, PreviousKeyNumber), UE_KINDA_SMALL_NUMBER))
		{
			bLastKeyRepeatsPrevious = false;
		}
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("animation"), AnimSequence->GetPathName());
	Json->SetField(TEXT("skeleton"), MakeJsonObjectPath(Skeleton));
	Json->SetNumberField(TEXT("num_keys"), NumKeys);
	Json->SetNumberField(TEXT("frame_rate"), FrameRate);
	Json->SetNumberField(TEXT("duration_seconds"), AnimSequence->GetPlayLength());
	Json->SetStringField(TEXT("root_bone"), RootBoneName.ToString());
	Json->SetBoolField(TEXT("root_is_animated"), bRootIsAnimated);
	SetSeamWindowFields(*Json, VelocityWindowSeconds, NumWindowFrames, FrameRate);
	Json->SetObjectField(TEXT("root_velocity_start"), MakeSeamVelocityJson(StartVelocity, StartLocalVelocity, TEXT("x"), TEXT("y")));
	Json->SetObjectField(TEXT("root_velocity_end"), MakeSeamVelocityJson(EndVelocity, EndLocalVelocity, TEXT("x"), TEXT("y")));
	SetSeamSpeedFields(*Json, StartVelocity, EndVelocity, StartLocalVelocity, EndLocalVelocity, TEXT("speed_start"), TEXT("speed_end"));
	SetSeamEdgeFields(*Json, StartEdgeSpeed, EndEdgeSpeed, TEXT("speed_start"), TEXT("speed_end"), NumEdgeFrames, FrameRate,
		RefSkeleton.GetBoneName(PelvisBoneIndex));
	Json->SetBoolField(TEXT("last_key_repeats_previous"), bLastKeyRepeatsPrevious);
	Json->SetNumberField(TEXT("root_travel"), FVector::Dist2D(RootLocations[0], RootLocations[LastKey]));
	Json->SetNumberField(TEXT("root_yaw_change"), FMath::FindDeltaAngleDegrees(RootTrack[0].Rotator().Yaw, RootTrack[LastKey].Rotator().Yaw));
	Json->SetNumberField(TEXT("num_bones"), NumComparedBones);
	Json->SetNumberField(TEXT("max_rotation_difference"), MaxRotationDifference);
	Json->SetNumberField(TEXT("mean_rotation_difference"), NumComparedBones > 0 ? SumRotationDifference / NumComparedBones : 0.0);
	Json->SetStringField(TEXT("max_rotation_bone"), RefSkeleton.IsValidIndex(MaxRotationBone) ? RefSkeleton.GetBoneName(MaxRotationBone).ToString() : FString());
	Json->SetStringField(TEXT("pelvis_bone"), RefSkeleton.GetBoneName(PelvisBoneIndex).ToString());
	Json->SetNumberField(TEXT("pelvis_height_start"), FirstPelvis.GetLocation().Z);
	Json->SetNumberField(TEXT("pelvis_height_end"), LastPelvis.GetLocation().Z);
	Json->SetNumberField(TEXT("pelvis_height_difference"), LastPelvis.GetLocation().Z - FirstPelvis.GetLocation().Z);
	return JsonToString(Json);
}

namespace UE::AnimGenOffline::Scripting::GenerationHelpers
{
	// Whether the keys of the channels snap to exactly the given grid frames, which the stored targets of those channels name.
	bool DoKeysMatchStoredFrames(TConstArrayView<FMovieSceneAudioTriggerChannel*> Channels, const SectionHelpers::FTargetGrid& Grid,
		TConstArrayView<int32> StoredFrameIndices)
	{
		TSet<int32> KeyFrameIndices;
		for (const FMovieSceneAudioTriggerChannel* Channel : Channels)
		{
			if (!Channel)
			{
				continue;
			}
			for (const FFrameNumber& KeyTime : Channel->GetTimes())
			{
				const int32 FrameIndex = Grid.FindFrameIndex(KeyTime);
				if (FrameIndex != INDEX_NONE)
				{
					KeyFrameIndices.Add(FrameIndex);
				}
			}
		}
		if (KeyFrameIndices.Num() != StoredFrameIndices.Num())
		{
			return false;
		}
		for (const int32 StoredFrameIndex : StoredFrameIndices)
		{
			if (!KeyFrameIndices.Contains(StoredFrameIndex))
			{
				return false;
			}
		}
		return true;
	}

	// Whether the stored targets describe the frames the target keys are on now. Keys edited outside the scripting functions
	// leave them behind until the next target function or generation.
	bool AreTargetKeysStored(UAnimGenOfflinePoseGenerator& Generator, const SectionHelpers::FTargetGrid& Grid, const FAnimGenOfflineTargetPoseData& Data)
	{
		if (!Data.PendingRecaptureTicks.IsEmpty())
		{
			return false;
		}
		TArray<int32> StoredFrameIndices;
		StoredFrameIndices.Reserve(FMath::Max(Data.PoseKeyframes.Num(), Data.TransformKeyframes.Num()));
		for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Data.PoseKeyframes)
		{
			StoredFrameIndices.Add(Keyframe.FrameIndex);
		}
		TArray<FMovieSceneAudioTriggerChannel*> Channels;
		SectionHelpers::GatherPoseTargetChannels(Generator, Channels);
		if (!DoKeysMatchStoredFrames(Channels, Grid, StoredFrameIndices))
		{
			return false;
		}
		StoredFrameIndices.Reset();
		for (const FAnimGenOfflineTargetTransformKeyframe& Keyframe : Data.TransformKeyframes)
		{
			StoredFrameIndices.Add(Keyframe.FrameIndex);
		}
		Channels.Reset();
		Channels.Add(Generator.GetTargetTransformChannel());
		return DoKeysMatchStoredFrames(Channels, Grid, StoredFrameIndices);
	}

	// The frame position in the baked animation of a grid frame of the targets, or a negative number when the animation
	// does not reach that frame.
	double GridFrameToKeyPosition(const FGeneratedAnimation& Animation, const SectionHelpers::FTargetGrid& Grid, int32 GridFrameIndex)
	{
		if (!Animation.Section || !Grid.FrameNumbers.IsValidIndex(GridFrameIndex))
		{
			return -1.0;
		}
		const double Seconds = Grid.TickResolution.AsSeconds(FFrameTime(Grid.FrameNumbers[GridFrameIndex] - Animation.Section->GetInclusiveStartFrame()));
		const double KeyPosition = Seconds * Animation.FrameRate.AsDecimal();
		const double LastKeyPosition = static_cast<double>(Animation.NumFrames - 1);
		if (KeyPosition < -KeyPositionTolerance || KeyPosition > LastKeyPosition + KeyPositionTolerance)
		{
			return -1.0;
		}
		const double NearestKey = FMath::RoundToDouble(KeyPosition);
		return FMath::Abs(KeyPosition - NearestKey) <= KeyPositionTolerance ? NearestKey : FMath::Clamp(KeyPosition, 0.0, LastKeyPosition);
	}
}

FString UAnimGenOfflineScriptingSubsystem::GetTargetErrors(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame, int32 EndFrame)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;
	const TCHAR* FunctionName = TEXT("GetTargetErrors");

	// Equal frames, as the defaults are, read every target. Otherwise only the targets from StartFrame to EndFrame are read.
	const bool bAllTargets = StartFrame == EndFrame;
	if (EndFrame < StartFrame)
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the window %d to %d holds no frame, EndFrame must not lie before StartFrame. Pass no frames to read every target"), StartFrame, EndFrame));
		return FString();
	}

	FString Error;
	FGeneratedAnimation Animation;
	if (!FindGeneratedAnimation(Section, Animation, Error) || !Animation.Skeleton || !Section)
	{
		RaiseScriptError(FunctionName, Error.IsEmpty() ? FString(TEXT("the generated animation of the section could not be read, generate it again")) : Error);
		return FString();
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	SectionHelpers::FSectionContext Context;
	SectionHelpers::FTargetGrid Grid;
	if (!SectionHelpers::OpenSection(Section, false, Context, Error) || !Context.Sequencer.IsValid() || !Context.MovieScene
		|| !SectionHelpers::BuildTargetGrid(*Section, *Context.MovieScene, *Generator, Grid, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	ISequencer& Sequencer = *Context.Sequencer;
	const UMovieScene* MovieScene = Context.MovieScene;
	const FAnimGenOfflineTargetPoseData& Data = Section->GetTargetPoseData();
	const FReferenceSkeleton& RefSkeleton = Animation.Skeleton->GetReferenceSkeleton();

	// Every stored bone the baked animation has is read once. A stored bone it lacks is skipped and counted.
	FSampledPoses Poses;
	TArray<int32> RequestedIndexOfStoredBone;
	const int32 NumStoredBones = Data.PoseKeyframes.IsEmpty() ? 0 : Data.BoneNames.Num();
	int32 NumSkippedBones = 0;
	RequestedIndexOfStoredBone.Init(INDEX_NONE, NumStoredBones);
	Poses.BoneIndices.Reserve(NumStoredBones + 1);
	for (int32 StoredBoneIndex = 0; StoredBoneIndex < NumStoredBones; ++StoredBoneIndex)
	{
		const int32 AnimationBoneIndex = RefSkeleton.FindBoneIndex(Data.BoneNames[StoredBoneIndex]);
		if (AnimationBoneIndex == INDEX_NONE)
		{
			++NumSkippedBones;
			continue;
		}
		RequestedIndexOfStoredBone[StoredBoneIndex] = Poses.BoneIndices.Add(AnimationBoneIndex);
	}

	// The stored bone of each effector, found the way a capture finds it: the effector bone of the generator on the character.
	const TConstArrayView<EAnimGenOfflineEffector> EffectorValues = GetEffectorValues();
	const UEnum* EffectorEnum = StaticEnum<EAnimGenOfflineEffector>();
	TArray<int32, TInlineAllocator<8>> EffectorStoredBoneIndices;
	TArray<FString, TInlineAllocator<8>> EffectorNames;
	for (const EAnimGenOfflineEffector Effector : EffectorValues)
	{
		const FName GenerationBoneName = Generator->GetEffectorBoneName(Effector);
		const FName CharacterBoneName = GenerationBoneName.IsNone() ? FName() : ResolveCharacterBoneName(*Section, Sequencer, GenerationBoneName);
		const int32 StoredBoneIndex = CharacterBoneName.IsNone() ? INDEX_NONE : Data.BoneNames.IndexOfByKey(CharacterBoneName);
		EffectorStoredBoneIndices.Add(StoredBoneIndex < NumStoredBones ? StoredBoneIndex : INDEX_NONE);
		EffectorNames.Add(EffectorEnum ? EffectorEnum->GetNameStringByValue(static_cast<int64>(Effector)) : FString());
	}

	// A target transform sits under the hips at root height and faces the way the hips turned against the reference pose.
	// The generated character is measured the same way, on the reference pose of the character mesh when it has the bone.
	const FName GenerationHipsName = Generator->GetEffectorBoneName(EAnimGenOfflineEffector::Hips);
	const FName CharacterHipsName = GenerationHipsName.IsNone() ? FName() : ResolveCharacterBoneName(*Section, Sequencer, GenerationHipsName);
	const int32 HipsBoneIndex = CharacterHipsName.IsNone() ? INDEX_NONE : RefSkeleton.FindBoneIndex(CharacterHipsName);
	const int32 PlacementBoneIndex = HipsBoneIndex != INDEX_NONE ? HipsBoneIndex : 0;
	const FName PlacementBoneName = RefSkeleton.GetBoneName(PlacementBoneIndex);
	const int32 PlacementRequestedIndex = Poses.BoneIndices.Add(PlacementBoneIndex);
	const USkeletalMesh* CharacterMesh = GetCharacterSkeletalMesh(*Section, Sequencer);
	const FReferenceSkeleton& PlacementSkeleton = CharacterMesh && CharacterMesh->GetRefSkeleton().FindBoneIndex(PlacementBoneName) != INDEX_NONE
		? CharacterMesh->GetRefSkeleton() : RefSkeleton;
	const TArray<FTransform>& PlacementRefPose = PlacementSkeleton.GetRefBonePose();
	FQuat ReferencePlacementRotation = FQuat::Identity;
	for (int32 BoneIndex = PlacementSkeleton.FindBoneIndex(PlacementBoneName); PlacementRefPose.IsValidIndex(BoneIndex);
		BoneIndex = PlacementSkeleton.GetParentIndex(BoneIndex))
	{
		ReferencePlacementRotation = PlacementRefPose[BoneIndex].GetRotation() * ReferencePlacementRotation;
	}

	// One sample of the baked animation per target the animation reaches. The pose targets come first.
	const int32 NumPoseTargets = Data.PoseKeyframes.Num();
	const int32 NumTransformTargets = Data.TransformKeyframes.Num();
	TArray<int32> SampleIndices;
	SampleIndices.Init(INDEX_NONE, NumPoseTargets + NumTransformTargets);
	Poses.KeyPositions.Reserve(NumPoseTargets + NumTransformTargets);
	int32 NumTargetsOutsideAnimation = 0;
	for (int32 TargetIndex = 0; TargetIndex < NumPoseTargets + NumTransformTargets; ++TargetIndex)
	{
		const int32 GridFrameIndex = TargetIndex < NumPoseTargets
			? Data.PoseKeyframes[TargetIndex].FrameIndex : Data.TransformKeyframes[TargetIndex - NumPoseTargets].FrameIndex;
		if (!Grid.FrameNumbers.IsValidIndex(GridFrameIndex))
		{
			continue;
		}
		const int32 TargetFrame = TickToDisplayFrame(MovieScene, Grid.FrameNumbers[GridFrameIndex]);
		if (!bAllTargets && (TargetFrame < StartFrame || TargetFrame > EndFrame))
		{
			continue;
		}
		const double KeyPosition = GridFrameToKeyPosition(Animation, Grid, GridFrameIndex);
		if (KeyPosition < 0.0)
		{
			++NumTargetsOutsideAnimation;
			continue;
		}
		SampleIndices[TargetIndex] = Poses.KeyPositions.Add(KeyPosition);
	}
	if (!Poses.KeyPositions.IsEmpty())
	{
		SamplePoses(Animation, Poses);
	}

	double MaxEffectorPositionError = 0.0;
	double MaxFullBodyPositionError = 0.0;
	double MaxTransformPositionError = 0.0;
	TArray<TSharedPtr<FJsonValue>> PoseValues;
	PoseValues.Reserve(NumPoseTargets);
	for (int32 TargetIndex = 0; TargetIndex < NumPoseTargets; ++TargetIndex)
	{
		const int32 SampleIndex = SampleIndices[TargetIndex];
		const FAnimGenOfflineTargetPoseKeyframe& Keyframe = Data.PoseKeyframes[TargetIndex];
		if (!Poses.RootTransforms.IsValidIndex(SampleIndex) || !Grid.FrameNumbers.IsValidIndex(Keyframe.FrameIndex))
		{
			continue;
		}
		const FTransform& RootTransform = Poses.RootTransforms[SampleIndex];
		const int32 NumKeyBones = FMath::Min3(Keyframe.BonePositions.Num(), Keyframe.BoneRotations.Num(), NumStoredBones);
		const TSharedRef<FJsonObject> TargetJson = MakeShared<FJsonObject>();
		TargetJson->SetNumberField(TEXT("frame"), TickToDisplayFrame(MovieScene, Grid.FrameNumbers[Keyframe.FrameIndex]));
		TargetJson->SetBoolField(TEXT("is_full_body"), Keyframe.bIsFullBodyTarget);

		// An effector whose bone is missing in the stored pose or in the baked animation cannot be compared and reads null.
		const TSharedRef<FJsonObject> EffectorsJson = MakeShared<FJsonObject>();
		for (int32 EffectorIndex = 0; EffectorIndex < EffectorValues.Num(); ++EffectorIndex)
		{
			if (!EnumHasAnyFlags(Keyframe.Effectors, EffectorValues[EffectorIndex]))
			{
				continue;
			}
			const int32 StoredBoneIndex = EffectorStoredBoneIndices[EffectorIndex];
			const int32 RequestedIndex = StoredBoneIndex >= 0 && StoredBoneIndex < NumKeyBones ? RequestedIndexOfStoredBone[StoredBoneIndex] : INDEX_NONE;
			if (RequestedIndex == INDEX_NONE)
			{
				EffectorsJson->SetField(EffectorNames[EffectorIndex], MakeShared<FJsonValueNull>());
				continue;
			}
			const FTransform GeneratedBone = Poses.GetBoneTransform(SampleIndex, RequestedIndex) * RootTransform;
			const double PositionError = FVector::Dist(FVector(Keyframe.BonePositions[StoredBoneIndex]), GeneratedBone.GetLocation());
			const double RotationError = FMath::RadiansToDegrees(FQuat(Keyframe.BoneRotations[StoredBoneIndex]).AngularDistance(GeneratedBone.GetRotation()));
			MaxEffectorPositionError = FMath::Max(MaxEffectorPositionError, PositionError);
			const TSharedRef<FJsonObject> EffectorJson = MakeShared<FJsonObject>();
			EffectorJson->SetStringField(TEXT("bone"), Data.BoneNames[StoredBoneIndex].ToString());
			EffectorJson->SetNumberField(TEXT("position_error"), PositionError);
			EffectorJson->SetNumberField(TEXT("rotation_error"), RotationError);
			EffectorsJson->SetObjectField(EffectorNames[EffectorIndex], EffectorJson);
		}
		TargetJson->SetObjectField(TEXT("effectors"), EffectorsJson);

		if (Keyframe.bIsFullBodyTarget)
		{
			double MaxPositionError = 0.0;
			double SumPositionError = 0.0;
			int32 WorstStoredBoneIndex = INDEX_NONE;
			int32 NumComparedBones = 0;
			for (int32 StoredBoneIndex = 0; StoredBoneIndex < NumKeyBones; ++StoredBoneIndex)
			{
				const int32 RequestedIndex = RequestedIndexOfStoredBone[StoredBoneIndex];
				if (RequestedIndex == INDEX_NONE)
				{
					continue;
				}
				const FVector GeneratedLocation = RootTransform.TransformPosition(Poses.GetBoneTransform(SampleIndex, RequestedIndex).GetLocation());
				const double PositionError = FVector::Dist(FVector(Keyframe.BonePositions[StoredBoneIndex]), GeneratedLocation);
				++NumComparedBones;
				SumPositionError += PositionError;
				if (PositionError > MaxPositionError || WorstStoredBoneIndex == INDEX_NONE)
				{
					MaxPositionError = PositionError;
					WorstStoredBoneIndex = StoredBoneIndex;
				}
			}
			MaxFullBodyPositionError = FMath::Max(MaxFullBodyPositionError, MaxPositionError);
			const TSharedRef<FJsonObject> FullBodyJson = MakeShared<FJsonObject>();
			FullBodyJson->SetNumberField(TEXT("max_position_error"), MaxPositionError);
			FullBodyJson->SetNumberField(TEXT("mean_position_error"), NumComparedBones > 0 ? SumPositionError / NumComparedBones : 0.0);
			FullBodyJson->SetStringField(TEXT("worst_bone"), Data.BoneNames.IsValidIndex(WorstStoredBoneIndex) ? Data.BoneNames[WorstStoredBoneIndex].ToString() : FString());
			FullBodyJson->SetNumberField(TEXT("num_bones"), NumComparedBones);
			TargetJson->SetObjectField(TEXT("full_body"), FullBodyJson);
		}
		else
		{
			TargetJson->SetField(TEXT("full_body"), MakeShared<FJsonValueNull>());
		}
		PoseValues.Add(MakeShared<FJsonValueObject>(TargetJson));
	}

	TArray<TSharedPtr<FJsonValue>> TransformValues;
	TransformValues.Reserve(NumTransformTargets);
	for (int32 TargetIndex = 0; TargetIndex < NumTransformTargets; ++TargetIndex)
	{
		const int32 SampleIndex = SampleIndices[NumPoseTargets + TargetIndex];
		const FAnimGenOfflineTargetTransformKeyframe& Keyframe = Data.TransformKeyframes[TargetIndex];
		if (!Poses.RootTransforms.IsValidIndex(SampleIndex) || !Grid.FrameNumbers.IsValidIndex(Keyframe.FrameIndex))
		{
			continue;
		}
		const FTransform& RootTransform = Poses.RootTransforms[SampleIndex];
		const FTransform PlacementTransform = Poses.GetBoneTransform(SampleIndex, PlacementRequestedIndex) * RootTransform;
		const FTransform GeneratedTarget = MakeVisualTargetTransform(RootTransform, PlacementTransform, ReferencePlacementRotation);
		const double PositionError = FVector::Dist2D(Keyframe.Transform.GetLocation(), GeneratedTarget.GetLocation());
		const double HeadingError = FMath::Abs(FMath::FindDeltaAngleDegrees(GeneratedTarget.Rotator().Yaw, Keyframe.Transform.Rotator().Yaw));
		MaxTransformPositionError = FMath::Max(MaxTransformPositionError, PositionError);
		const TSharedRef<FJsonObject> TargetJson = MakeShared<FJsonObject>();
		TargetJson->SetNumberField(TEXT("frame"), TickToDisplayFrame(MovieScene, Grid.FrameNumbers[Keyframe.FrameIndex]));
		TargetJson->SetNumberField(TEXT("position_error"), PositionError);
		TargetJson->SetNumberField(TEXT("heading_error"), HeadingError);
		TransformValues.Add(MakeShared<FJsonValueObject>(TargetJson));
	}

	const bool bIsStale = !AreTargetKeysStored(*Generator, Grid, Data);
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("section"), Section->GetPathName());
	Json->SetBoolField(TEXT("has_animation"), true);
	Json->SetBoolField(TEXT("needs_regenerate"), Section->GetNeedsRegenerate());
	Json->SetBoolField(TEXT("is_stale"), bIsStale);
	if (bIsStale)
	{
		Json->SetStringField(TEXT("warning"),
			TEXT("the target keys changed outside the scripting functions, so the stored targets do not match them yet. They update with the next target function or generation"));
	}
	else if (Section->GetNeedsRegenerate())
	{
		Json->SetStringField(TEXT("warning"),
			TEXT("the section changed after this animation was generated, so the errors compare the targets of now with the animation of before. Generate again for the errors of the current targets"));
	}
	Json->SetBoolField(TEXT("is_all_targets"), bAllTargets);
	if (bAllTargets)
	{
		Json->SetField(TEXT("window_start_frame"), MakeShared<FJsonValueNull>());
		Json->SetField(TEXT("window_end_frame"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Json->SetNumberField(TEXT("window_start_frame"), StartFrame);
		Json->SetNumberField(TEXT("window_end_frame"), EndFrame);
	}
	Json->SetArrayField(TEXT("pose_targets"), PoseValues);
	Json->SetArrayField(TEXT("transform_targets"), TransformValues);
	Json->SetNumberField(TEXT("max_effector_position_error"), MaxEffectorPositionError);
	Json->SetNumberField(TEXT("max_full_body_position_error"), MaxFullBodyPositionError);
	Json->SetNumberField(TEXT("max_transform_position_error"), MaxTransformPositionError);
	Json->SetNumberField(TEXT("num_skipped_bones"), NumSkippedBones);
	Json->SetNumberField(TEXT("num_targets_outside_animation"), NumTargetsOutsideAnimation);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GetPathErrors(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame, int32 EndFrame)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	using namespace UE::AnimGenOffline::Scripting::GenerationHelpers;
	const TCHAR* FunctionName = TEXT("GetPathErrors");

	// Equal frames, as the defaults are, read every generated frame. Otherwise only the frames from StartFrame to EndFrame are read.
	const bool bAllFrames = StartFrame == EndFrame;
	if (EndFrame < StartFrame)
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("the window %d to %d holds no frame, EndFrame must not lie before StartFrame. Pass no frames to read every frame"), StartFrame, EndFrame));
		return FString();
	}

	FString Error;
	FGeneratedAnimation Animation;
	if (!FindGeneratedAnimation(Section, Animation, Error) || !Animation.Skeleton || !Section)
	{
		RaiseScriptError(FunctionName, Error.IsEmpty() ? FString(TEXT("the generated animation of the section could not be read, generate it again")) : Error);
		return FString();
	}
	const UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	SectionHelpers::FSectionContext Context;
	if (!SectionHelpers::OpenSection(Section, false, Context, Error) || !Context.Sequencer.IsValid() || !Context.MovieScene)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const UMovieScene* MovieScene = Context.MovieScene;
	if (!SectionHelpers::FollowsSequencerMovement(*Generator))
	{
		RaiseScriptError(FunctionName,
			TEXT("the character follows no Sequencer path, its generator moves it itself (movement source GeneratedAnimation), so there is no path to compare with. Use GetTargetErrors for target transforms, or SetMovementSource with Sequencer and give a path"));
		return FString();
	}
	if (!SectionHelpers::HasSequencerPath(*Section, *MovieScene))
	{
		RaiseScriptError(FunctionName,
			TEXT("the character has no path over the section, so there is nothing to compare the generated motion with. Give it one with SetCharacterPath or GenerateTrajectory, then generate"));
		return FString();
	}

	// One sample of the animation and one of the path per generated frame in the window, at the same time of the section.
	const int32 NumAnimationFrames = Animation.NumFrames;
	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameNumber SectionStartTick = Section->GetInclusiveStartFrame();
	const FFrameNumber SectionEndTick = Section->GetExclusiveEndFrame();
	FSampledPoses Poses;
	TArray<FFrameNumber> PathTicks;
	TArray<int32> DisplayFrames;
	Poses.KeyPositions.Reserve(NumAnimationFrames);
	PathTicks.Reserve(NumAnimationFrames);
	DisplayFrames.Reserve(NumAnimationFrames);
	for (int32 FrameIndex = 0; FrameIndex < NumAnimationFrames; ++FrameIndex)
	{
		// A frame at or after the section end has no path to compare with.
		const FFrameNumber PathTick = SectionStartTick + FFrameRate::TransformTime(FFrameTime(FFrameNumber(FrameIndex)), Animation.FrameRate, TickResolution).RoundToFrame();
		const double DisplayFrame = KeyPositionToDisplayFrame(Animation, static_cast<double>(FrameIndex));
		if (PathTick >= SectionEndTick || (!bAllFrames
			&& (DisplayFrame < static_cast<double>(StartFrame) - KeyPositionTolerance || DisplayFrame > static_cast<double>(EndFrame) + KeyPositionTolerance)))
		{
			continue;
		}
		Poses.KeyPositions.Add(static_cast<double>(FrameIndex));
		PathTicks.Add(PathTick);
		DisplayFrames.Add(FMath::RoundToInt32(DisplayFrame));
	}
	if (Poses.KeyPositions.IsEmpty())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("the window %d to %d holds no generated frame. The animation covers the frames %d to %d"),
			StartFrame, EndFrame, FMath::RoundToInt32(KeyPositionToDisplayFrame(Animation, 0.0)),
			FMath::RoundToInt32(KeyPositionToDisplayFrame(Animation, static_cast<double>(NumAnimationFrames - 1)))));
		return FString();
	}
	SamplePoses(Animation, Poses);
	TArray<FTransform> PathTransforms;
	{
		FScopedLogCapture LogCapture;
		FText SampleError;
		if (!FAnimGenOfflineEditorHelpers::SampleCharacterTransforms(*Section, *Context.Sequencer, Generator->GetModelFrameRate(), PathTicks, PathTransforms, SampleError)
			|| PathTransforms.Num() != PathTicks.Num())
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the path of the character could not be sampled. %s %s Check that the character is bound and spawned in Sequencer"),
				*SampleError.ToString(), *LogCapture.GetSummary()));
			return FString();
		}
	}
	const int32 NumSamples = Poses.RootTransforms.Num();
	if (NumSamples != PathTransforms.Num() || Poses.FacingYaws.Num() != NumSamples)
	{
		RaiseScriptError(FunctionName, TEXT("the generated animation of the section could not be read, generate it again"));
		return FString();
	}

	// Position errors are horizontal, as the path only steers where the character stands. Facing errors are generated minus path.
	const FVector FacingAxis = Generator->GetModelFacingAxis();
	double MaxPositionError = -1.0;
	double MaxFacingError = -1.0;
	double SignedMaxFacingError = 0.0;
	double SumPositionError = 0.0;
	double SumFacingError = 0.0;
	int32 MaxPositionSample = 0;
	int32 MaxFacingSample = 0;
	double LastPositionError = 0.0;
	double LastFacingError = 0.0;
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		const FTransform& PathTransform = PathTransforms[SampleIndex];
		const double PositionError = FVector::Dist2D(Poses.RootTransforms[SampleIndex].GetLocation(), PathTransform.GetLocation());
		const double PathFacingYaw = GetYawDegrees(PathTransform.GetRotation().RotateVector(FacingAxis));
		const double FacingError = FMath::FindDeltaAngleDegrees(PathFacingYaw, Poses.FacingYaws[SampleIndex]);
		SumPositionError += PositionError;
		SumFacingError += FMath::Abs(FacingError);
		if (PositionError > MaxPositionError)
		{
			MaxPositionError = PositionError;
			MaxPositionSample = SampleIndex;
		}
		if (FMath::Abs(FacingError) > MaxFacingError)
		{
			MaxFacingError = FMath::Abs(FacingError);
			SignedMaxFacingError = FacingError;
			MaxFacingSample = SampleIndex;
		}
		LastPositionError = PositionError;
		LastFacingError = FacingError;
	}

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("section"), Section->GetPathName());
	Json->SetBoolField(TEXT("has_animation"), true);
	Json->SetBoolField(TEXT("needs_regenerate"), Section->GetNeedsRegenerate());
	if (Section->GetNeedsRegenerate())
	{
		Json->SetStringField(TEXT("warning"),
			TEXT("the section changed after this animation was generated, so the errors compare the path of now with the animation of before. Generate again for the errors of the current path"));
	}
	Json->SetBoolField(TEXT("is_all_frames"), bAllFrames);
	if (bAllFrames)
	{
		Json->SetField(TEXT("window_start_frame"), MakeShared<FJsonValueNull>());
		Json->SetField(TEXT("window_end_frame"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Json->SetNumberField(TEXT("window_start_frame"), StartFrame);
		Json->SetNumberField(TEXT("window_end_frame"), EndFrame);
	}
	Json->SetNumberField(TEXT("num_frames"), NumSamples);
	Json->SetNumberField(TEXT("frame_rate"), Animation.FrameRate.AsDecimal());
	Json->SetNumberField(TEXT("first_frame"), DisplayFrames[0]);
	Json->SetNumberField(TEXT("last_frame"), DisplayFrames.Last());
	Json->SetNumberField(TEXT("max_position_error"), MaxPositionError);
	Json->SetNumberField(TEXT("max_position_error_frame"), DisplayFrames[MaxPositionSample]);
	Json->SetNumberField(TEXT("mean_position_error"), SumPositionError / NumSamples);
	Json->SetNumberField(TEXT("max_facing_error"), MaxFacingError);
	Json->SetNumberField(TEXT("max_facing_error_signed"), SignedMaxFacingError);
	Json->SetNumberField(TEXT("max_facing_error_frame"), DisplayFrames[MaxFacingSample]);
	Json->SetNumberField(TEXT("mean_facing_error"), SumFacingError / NumSamples);
	Json->SetNumberField(TEXT("last_frame_position_error"), LastPositionError);
	Json->SetNumberField(TEXT("last_frame_facing_error"), LastFacingError);
	return JsonToString(Json);
}

#undef LOCTEXT_NAMESPACE
