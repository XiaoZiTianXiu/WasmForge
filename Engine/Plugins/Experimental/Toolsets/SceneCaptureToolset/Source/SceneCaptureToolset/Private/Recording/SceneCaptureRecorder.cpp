// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Recording/SceneCaptureRecorder.h"

#include "CoreGlobals.h"
#include "Misc/CoreDelegates.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "MediaToolsetVideo/VideoRecording.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Recording/RecordingIndicator.h"
#include "Recording/RecordingRetention.h"
#include "SceneCaptureToolset.h"
#include "SceneCaptureToolsetLog.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Editor/EditorEngine.h"
#endif

#include <atomic>

namespace
{
	TAutoConsoleVariable<float> CVarMaxRecordingSeconds(TEXT("r.SceneCaptureToolset.MaxRecordingSeconds"), 600.f,
		TEXT("Longest viewport recording, in seconds. Longer requests are clamped and reported in warnings."));
	TAutoConsoleVariable<int32> CVarRecordingsDiskBudgetMB(TEXT("r.SceneCaptureToolset.RecordingsDiskBudgetMB"), 4096,
		TEXT("After each viewport recording finalizes, older recordings in Saved/Recordings are deleted, oldest first, until the folder is under this many MB. ")
		TEXT("The newest recording is always kept, so it alone can exceed the budget."));
	TAutoConsoleVariable<int32> CVarRecordingMinFreeDiskMB(TEXT("r.SceneCaptureToolset.RecordingMinFreeDiskMB"), 1024,
		TEXT("A viewport recording stops, keeping what it captured, when free disk space on its volume falls below this many MB."));

	constexpr int64 BytesPerMB = 1024 * 1024;
	constexpr double DiskCheckIntervalSeconds = 1.0;
	/** With FrameRate 0, NominalFrameRate only sizes the last frame's duration; timestamps carry the real spacing. */
	constexpr float EveryFrameNominalFrameRate = 60.f;
	/** Writers reject far lower nominal rates; a slower FrameRate still spaces frames by its real timestamps. */
	constexpr float MinNominalFrameRate = 1.f;

	const TCHAR* const CanceledByUserError = TEXT("The user canceled this recording and it was discarded. Ask the user before recording again.");
	const TCHAR* const ZeroFramesError = TEXT("The viewport presented no frames while recording; nothing was saved.");
	const TCHAR* const ShutdownError = TEXT("The editor shut down before the recording could be saved.");

	/**
	 * The writer's nominal rate for Options: its FrameRate floored at MinNominalFrameRate, or a stand-in when it
	 * captures every presented frame. It also sizes the last frame's duration in the result, so the two agree.
	 */
	float GetNominalFrameRate(const FSceneCaptureRecordingOptions& Options)
	{
		return Options.FrameRate > 0.f ? FMath::Max(Options.FrameRate, MinNominalFrameRate) : EveryFrameNominalFrameRate;
	}

	FString ToVirtualPath(const FString& FilesystemPath)
	{
		FString SavedDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
		if (!SavedDirectory.EndsWith(TEXT("/")))
		{
			SavedDirectory += TEXT("/");
		}
		FString Relative = FilesystemPath;
		if (FPaths::IsUnderDirectory(FilesystemPath, SavedDirectory) && FPaths::MakePathRelativeTo(Relative, *SavedDirectory))
		{
			return TEXT("/Saved/") + Relative;
		}
		return FilesystemPath;
	}

	TOptional<FSceneCaptureWorldInfo> FindWorldInfo(const UWorld* World)
	{
		if (!World)
		{
			return {};
		}
		for (const FSceneCaptureWorldInfo& Info : USceneCaptureToolset::ListWorlds())
		{
			if (Info.World == World)
			{
				return Info;
			}
		}
		return {};
	}

	UE::SceneCaptureToolset::Recording::FRecorderHooks MakeDefaultHooks()
	{
		UE::SceneCaptureToolset::Recording::FRecorderHooks Hooks;
		Hooks.Now = []()
		{
			return FPlatformTime::Seconds();
		};
		Hooks.FreeDiskBytes = [](const FString& Directory) -> TOptional<uint64>
		{
			uint64 TotalBytes = 0;
			uint64 FreeBytes = 0;
			if (FPlatformMisc::GetDiskTotalAndFreeSpace(Directory, TotalBytes, FreeBytes))
			{
				return FreeBytes;
			}
			return {};
		};
		Hooks.CreateSource = [](const FSceneCaptureRecordingOptions& Options, FIntPoint& OutOutputSize, FString& OutError)
		{
			return UE::SceneCaptureToolset::Recording::CreateViewportFrameSource(Options, OutOutputSize, OutError);
		};
		Hooks.FindWorldInfo = &FindWorldInfo;
		Hooks.RecordingsDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Recordings")));
		return Hooks;
	}

	/** Free bytes when they are below the floor; unset when above it or unknown. */
	TOptional<uint64> GetFreeBytesBelowFloor(const UE::SceneCaptureToolset::Recording::FRecorderHooks& Hooks, const FString& Directory)
	{
		const TOptional<uint64> FreeBytes = Hooks.FreeDiskBytes(Directory);
		const uint64 FloorBytes = static_cast<uint64>(FMath::Max(0, CVarRecordingMinFreeDiskMB.GetValueOnGameThread())) * BytesPerMB;
		if (FreeBytes.IsSet() && FreeBytes.GetValue() < FloorBytes)
		{
			return FreeBytes;
		}
		return {};
	}
}

namespace UE::SceneCaptureToolset::Recording
{
	/** The active recording: drives its frame source each tick, feeds FVideoRecording, and settles waiters once. */
	class FViewportRecordingRequest final : public UE::MediaToolsetVideo::FMediaRequest
	{
	public:
		struct FParams
		{
			FGuid RecordingId;
			FSceneCaptureRecordingOptions Options;
			TOptional<FSceneCaptureWorldInfo> WorldInfo;
			FRecorderHooks Hooks;
			TUniquePtr<IRecordingFrameSource> Source;
			FIntPoint OutputSize = FIntPoint::ZeroValue;
			FString FilesystemPath;
			double LimitSeconds = 0.0;
			ESceneCaptureRecordingStopReason LimitReason = ESceneCaptureRecordingStopReason::DurationLimit;
			TArray<FString> Warnings;
		};

		FViewportRecordingRequest(FSceneCaptureRecorder& InOwner, FParams&& Params, const TSharedRef<UE::MediaToolsetVideo::FVideoRecording, ESPMode::ThreadSafe>& InRecording)
			: Owner(InOwner)
			, RecordingId(MoveTemp(Params.RecordingId))
			, Options(MoveTemp(Params.Options))
			, World(Options.World)
			, WorldInfo(MoveTemp(Params.WorldInfo))
			, Hooks(MoveTemp(Params.Hooks))
			, Source(MoveTemp(Params.Source))
			, OutputSize(Params.OutputSize)
			, FilesystemPath(MoveTemp(Params.FilesystemPath))
			, LimitSeconds(Params.LimitSeconds)
			, LimitReason(Params.LimitReason)
			, Warnings(MoveTemp(Params.Warnings))
			, Recording(InRecording)
			, ViewportName(Source->GetViewportName())
			, StartTime(Hooks.Now())
		{
			// Held weakly instead: a strong pointer outside the GC graph would dangle once PIE tears its world down.
			Options.World = nullptr;
			if (WorldInfo.IsSet())
			{
				WorldInfo->World = nullptr;
			}
		}

		const FGuid& GetRecordingId() const
		{
			return RecordingId;
		}

		FSceneCaptureRecordingStatus GetStatus() const
		{
			FSceneCaptureRecordingStatus Status;
			Status.RecordingId = RecordingId;
			Status.Source = Options.Source;
			Status.ViewportName = ViewportName;
			Status.bActive = bCapturing;
			Status.bFinalizing = !bCapturing && !bSettled;
			Status.Width = OutputSize.X;
			Status.Height = OutputSize.Y;
			Status.ElapsedSeconds = bCapturing ? Hooks.Now() - StartTime : StoppedElapsedSeconds;
			Status.StopReason = bUserCancel ? ESceneCaptureRecordingStopReason::CanceledByUser : PendingStop.Get(ESceneCaptureRecordingStopReason::Requested);
			return Status;
		}

		void AddWaiter(UToolCallAsyncResultSceneCaptureRecording* Result)
		{
			Waiters.Emplace(Result);
		}

		/** A RecordViewport call: canceling it stops the recording, which is still kept. */
		void WatchCallCancellation(UToolCallAsyncResultSceneCaptureRecording* Result)
		{
			CallResult = Result;
		}

		/** Ends capture with Reason, unless it has already ended. The first reason recorded is the one reported. */
		void RequestStop(ESceneCaptureRecordingStopReason Reason)
		{
			if (bCapturing && !PendingStop.IsSet())
			{
				PendingStop = Reason;
			}
		}

		void CancelByUser()
		{
			bUserCancel = true;
		}

#if WITH_DEV_AUTOMATION_TESTS
		TOptional<UE::MediaToolsetVideo::EVideoRecordingState> GetEncoderStateForTesting() const
		{
			if (!Recording)
			{
				return {};
			}
			return Recording->GetProgress().State;
		}
#endif

		/** Shows the human that this recording is live, until it settles. */
		void ShowIndicator()
		{
			Indicator = MakeUnique<FRecordingIndicator>(*Source);
			Indicator->Update(GetStatus(), 0.f);
		}

		virtual bool Tick() override
		{
			check(IsInGameThread());
			if (bSettled)
			{
				return false;
			}
			AdvanceCapture();
			if (!Recording->TryJoin())
			{
				UpdateIndicator();
				return true;
			}
			Settle();
			return false;
		}

		/**
		 * Ends capture now, keeping what it captured, while rendering is still alive. The encoder finishes later,
		 * so the module's shutdown only joins and finalizes it and never reaches the frame source's rendering work.
		 */
		void StopCaptureForEngineExit()
		{
			check(IsInGameThread());
			if (bSettled)
			{
				return;
			}
			RequestStop(ESceneCaptureRecordingStopReason::Requested);
			AdvanceCapture();
			// Its window and overlays are Slate's, which is gone by the time the module shuts down.
			Indicator.Reset();
		}

		/**
		 * FMediaRequestTracker calls this on the game thread only, so it may touch game-thread state. A completion
		 * listener that shuts the recorder down reaches it after Settle, while the tracker still lists this request.
		 */
		virtual void Cancel() override
		{
			if (bSettled || !Recording)
			{
				return;
			}
			RequestStop(ESceneCaptureRecordingStopReason::Requested);
			Recording->RequestStop();
		}

		virtual void Drain() override
		{
			check(IsInGameThread());
			if (bSettled || !Recording)
			{
				return;
			}
			bDrained = true;
			Recording->Discard();
			StopCapture(Hooks.Now() - StartTime, nullptr);
			Recording->Join();
			Settle();
		}

	private:
		void UpdateIndicator()
		{
			if (!Indicator)
			{
				return;
			}
			const UE::MediaToolsetVideo::FVideoRecordingProgress Progress = Recording->GetProgress();
			const float FinalizeFraction = Progress.FramesAccepted > 0 ? static_cast<float>(Progress.FramesWritten) / Progress.FramesAccepted : 0.f;
			Indicator->Update(GetStatus(), FinalizeFraction);
		}

		/** Applies a pending user cancel or runs one capture step; does nothing once capture has stopped. */
		void AdvanceCapture()
		{
			const double Now = Hooks.Now() - StartTime;
			if (bUserCancel)
			{
				// Wins while finalizing too: the recording is the user's to refuse until its outcome is delivered.
				Recording->Discard();
				StopCapture(Now, nullptr);
			}
			else if (bCapturing)
			{
				TickCapture(Now);
			}
		}

		void TickCapture(double Now)
		{
			if (!PendingStop.IsSet())
			{
				UToolCallAsyncResultSceneCaptureRecording* Call = CallResult.Get();
				if (Call && UE::MediaToolsetVideo::CanTouchResultObject() && Call->IsCanceled())
				{
					PendingStop = ESceneCaptureRecordingStopReason::Requested;
				}
			}
			if (!PendingStop.IsSet() && !Source->IsAlive())
			{
				PendingStop = ESceneCaptureRecordingStopReason::ViewportClosed;
			}
			if (!PendingStop.IsSet() && Now >= LimitSeconds)
			{
				PendingStop = LimitReason;
			}
			if (!PendingStop.IsSet() && Now - LastDiskCheckSeconds >= DiskCheckIntervalSeconds)
			{
				LastDiskCheckSeconds = Now;
				if (GetFreeBytesBelowFloor(Hooks, FPaths::GetPath(FilesystemPath)).IsSet())
				{
					PendingStop = ESceneCaptureRecordingStopReason::DiskSpace;
				}
			}
			if (!PendingStop.IsSet() && (Options.FrameRate <= 0.f || Now >= NextFrameSeconds))
			{
				Source->RequestFrame(Now);
				if (Options.FrameRate > 0.f)
				{
					const double Interval = 1.0 / Options.FrameRate;
					// No burst of catch-up requests after a hitch.
					NextFrameSeconds = FMath::Max(NextFrameSeconds + Interval, Now + Interval * 0.5);
				}
			}

			TArray<FRecordedFrame> Frames;
			Source->CollectFrames(Frames);
			if (PendingStop.IsSet())
			{
				StopCapture(Now, &Frames);
			}
			Source->CollectWarnings(Warnings);
			for (FRecordedFrame& Frame : Frames)
			{
				Recording->EnqueueFrame(MoveTemp(Frame.Pixels), Frame.TimeSeconds);
			}
			if (PendingStop.IsSet())
			{
				Recording->RequestStop();
			}
		}

		/** Stops the source once. Its outstanding frames go to OutFrames, or are thrown away when that is null. */
		void StopCapture(double Now, TArray<FRecordedFrame>* OutFrames)
		{
			if (!bCapturing)
			{
				return;
			}
			bCapturing = false;
			StoppedElapsedSeconds = Now;
			TArray<FRecordedFrame> Discarded;
			Source->Stop(OutFrames ? *OutFrames : Discarded);
		}

		/** Builds the outcome, hands it to the recorder, then completes every waiter exactly once. */
		void Settle()
		{
			check(!bSettled);
			bSettled = true;
			bCapturing = false;
			// The worker has been joined, so no .partial remains for the sidecar to vouch for.
			DeletePartialRecordingOwner(FilesystemPath);
			UE::MediaToolsetVideo::FVideoRecordingProgress Progress = Recording->GetProgress();

			FSceneCaptureRecorder::FFinishedRecording Finished;
			Finished.WorldObject = World;
			FSceneCaptureRecordingStatus& Status = Finished.Status;
			Status.RecordingId = RecordingId;
			Status.Source = Options.Source;
			Status.ViewportName = ViewportName;
			Status.Width = OutputSize.X;
			Status.Height = OutputSize.Y;
			Status.ElapsedSeconds = StoppedElapsedSeconds;
			Status.StopReason = ESceneCaptureRecordingStopReason::Error;

			// A user Cancel that arrived after the worker finalized still wins until the outcome is delivered.
			if (bUserCancel && Progress.State == UE::MediaToolsetVideo::EVideoRecordingState::Finalized)
			{
				Recording->DiscardFinalized();
				Progress = Recording->GetProgress();
			}

			switch (Progress.State)
			{
			case UE::MediaToolsetVideo::EVideoRecordingState::Finalized:
				Status.Result = BuildResult(Progress);
				Status.StopReason = Status.Result->StopReason;
				break;
			case UE::MediaToolsetVideo::EVideoRecordingState::Discarded:
				// A discard can come from the user's Cancel or from a shutdown that gave up waiting, and either
				// can land while the file is finalizing.
				if (bUserCancel && !bDrained)
				{
					Status.StopReason = ESceneCaptureRecordingStopReason::CanceledByUser;
				}
				if (Progress.bFinalizedFileKept)
				{
					// The finalized file outlived the discard, so the outcome must say where it still is.
					Status.Error = Status.StopReason == ESceneCaptureRecordingStopReason::CanceledByUser
						? FString::Printf(TEXT("The user canceled this recording, but it was not discarded. %s Ask the user before recording again."), *Progress.Error)
						: Progress.Error;
				}
				else if (bDrained)
				{
					Status.Error = ShutdownError;
				}
				else if (bUserCancel)
				{
					Status.Error = CanceledByUserError;
				}
				else
				{
					Status.Error = TEXT("The recording was discarded before it was saved.");
				}
				break;
			case UE::MediaToolsetVideo::EVideoRecordingState::Failed:
				// The writer's own no-frames text is replaced with one that names the viewport; any other error,
				// such as a failed open or a failed first write, is the real cause and is reported as it is.
				if (Progress.Error.IsEmpty() || Progress.Error == UE::MediaToolsetVideo::VideoRecordingNoFramesError)
				{
					Status.Error = ZeroFramesError;
				}
				else
				{
					Status.Error = Progress.Error;
				}
				break;
			default:
				checkNoEntry();
				Status.Error = TEXT("The recording ended before its file settled.");
				break;
			}

			// Before the source, which it holds by reference.
			Indicator.Reset();
			Source.Reset();
			Recording.Reset();
			TArray<TStrongObjectPtr<UToolCallAsyncResultSceneCaptureRecording>> SettledWaiters = MoveTemp(Waiters);
			Waiters.Reset();

			// Stored before any waiter completes, so a listener that calls Stop or List sees the outcome. Copied,
			// since a listener may also reset the recorder's storage.
			const FSceneCaptureRecorder::FFinishedRecording Outcome = Finished;
			Owner.OnRecordingSettled(*this, MoveTemp(Finished));
			if (!UE::MediaToolsetVideo::CanTouchResultObject())
			{
				return;
			}
			for (const TStrongObjectPtr<UToolCallAsyncResultSceneCaptureRecording>& Waiter : SettledWaiters)
			{
				FSceneCaptureRecorder::CompleteFromFinished(Outcome, Waiter.Get());
			}
		}

		FSceneCaptureRecordingResult BuildResult(const UE::MediaToolsetVideo::FVideoRecordingProgress& Progress)
		{
			FSceneCaptureRecordingResult Result;
			Result.RecordingId = RecordingId;
			Result.FilePath = ToVirtualPath(FilesystemPath);
			Result.FilesystemPath = FilesystemPath;
			Result.ViewportName = ViewportName;
			const FIntPoint Dimensions = Progress.Dimensions.X > 0 ? Progress.Dimensions : OutputSize;
			Result.Width = Dimensions.X;
			Result.Height = Dimensions.Y;
			Result.FrameCount = Progress.FramesWritten;
			Result.DroppedFrameCount = Progress.FramesDropped;
			// The time the writer cut from long gaps is in the recording's timeline but not in the file's.
			Result.DurationSeconds = FMath::Max(0.0, Progress.LastFrameTimeSeconds + 1.0 / GetNominalFrameRate(Options) - Progress.ShortenedSeconds);
			Result.AchievedFrameRate = Result.DurationSeconds > 0.0 ? Progress.FramesWritten / Result.DurationSeconds : 0.0;
			Result.StopReason = PendingStop.Get(ESceneCaptureRecordingStopReason::Requested);
			Result.World = WorldInfo;
			Result.Warnings = MoveTemp(Warnings);
			Result.Warnings.Append(Progress.Warnings);

			if (!Progress.Error.IsEmpty())
			{
				Result.StopReason = ESceneCaptureRecordingStopReason::Error;
				Result.Warnings.Add(FString::Printf(TEXT("Encoding stopped after %d frame(s), which were saved: %s"), Progress.FramesWritten, *Progress.Error));
			}
			if (Progress.FramesDropped > 0)
			{
				Result.Warnings.Add(FString::Printf(TEXT("%d frame(s) were dropped because encoding fell behind the r.MediaToolsetVideo.RecordingQueueBudgetMB queue budget; lower MaxResolution or FrameRate, or raise the budget."),
					Progress.FramesDropped));
			}

			// On the game thread rather than the encoder's worker, so FVideoRecording stays unaware of this naming.
			const int32 BudgetMB = FMath::Max(0, CVarRecordingsDiskBudgetMB.GetValueOnGameThread());
			const FRetentionOutcome Retention = PruneRecordings(FPaths::GetPath(FilesystemPath), static_cast<int64>(BudgetMB) * BytesPerMB, FilesystemPath);
			for (const FString& Deleted : Retention.DeletedFiles)
			{
				Result.Warnings.Add(FString::Printf(TEXT("Deleted older recording %s to stay under r.SceneCaptureToolset.RecordingsDiskBudgetMB."), *ToVirtualPath(Deleted)));
			}
			if (Retention.bKeptFileExceedsBudget)
			{
				Result.Warnings.Add(FString::Printf(TEXT("This recording alone exceeds the r.SceneCaptureToolset.RecordingsDiskBudgetMB budget of %d MB; it was kept anyway."), BudgetMB));
			}
			return Result;
		}

		FSceneCaptureRecorder& Owner;
		const FGuid RecordingId;
		/** World is cleared; see World. */
		FSceneCaptureRecordingOptions Options;
		const TWeakObjectPtr<UWorld> World;
		TOptional<FSceneCaptureWorldInfo> WorldInfo;
		const FRecorderHooks Hooks;
		TUniquePtr<IRecordingFrameSource> Source;
		/** Null when the hooks hide it. Holds Source by reference, so it is destroyed first. */
		TUniquePtr<FRecordingIndicator> Indicator;
		const FIntPoint OutputSize;
		const FString FilesystemPath;
		const double LimitSeconds;
		const ESceneCaptureRecordingStopReason LimitReason;
		TArray<FString> Warnings;
		TSharedPtr<UE::MediaToolsetVideo::FVideoRecording, ESPMode::ThreadSafe> Recording;
		/** Read from Source at Start, since Source is destroyed before the outcome is built. */
		const FString ViewportName;

		const double StartTime;
		double NextFrameSeconds = 0.0;
		double LastDiskCheckSeconds = 0.0;
		double StoppedElapsedSeconds = 0.0;

		TArray<TStrongObjectPtr<UToolCallAsyncResultSceneCaptureRecording>> Waiters;
		TWeakObjectPtr<UToolCallAsyncResultSceneCaptureRecording> CallResult;

		/** Atomic because the indicator's Cancel may one day be driven from outside the game thread. */
		std::atomic<bool> bUserCancel{false};
		TOptional<ESceneCaptureRecordingStopReason> PendingStop;
		bool bCapturing = true;
		bool bSettled = false;
		bool bDrained = false;
	};

	FString MakeRecordingFileName(const FDateTime& Time, const FGuid& RecordingId)
	{
		return FString::Printf(TEXT("Viewport_%s_%s.mp4"), *Time.ToString(TEXT("%Y%m%d-%H%M%S")), *RecordingId.ToString(EGuidFormats::Base36Encoded));
	}

	FSceneCaptureRecorder::FSceneCaptureRecorder()
		: Tracker(TEXT("SceneCaptureToolset"))
	{
	}

	FSceneCaptureRecorder& FSceneCaptureRecorder::Get()
	{
		static FSceneCaptureRecorder Recorder;
		return Recorder;
	}

	void FSceneCaptureRecorder::Initialize()
	{
		SweepStalePartialRecordings(GetHooks().RecordingsDirectory);
		Tracker.Initialize();
		EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddRaw(this, &FSceneCaptureRecorder::HandleEnginePreExit);
	}

	void FSceneCaptureRecorder::Shutdown()
	{
		FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
		EnginePreExitHandle.Reset();
		// Finalizes the active recording within the tracker's timeout, or discards it past that.
		Tracker.Shutdown();
		ActiveRequest.Reset();
		RemoveCPUThrottlingOptOut();
	}

	void FSceneCaptureRecorder::HandleEnginePreExit()
	{
		// ShutdownModule runs after the render thread and RHI are gone, too late for the frame grabber.
		if (const TSharedPtr<FViewportRecordingRequest> Request = ActiveRequest)
		{
			Request->StopCaptureForEngineExit();
		}
		// Removed while GEditor still exists; the encoder finishing at shutdown needs no frames drawn.
		RemoveCPUThrottlingOptOut();
	}

	void FSceneCaptureRecorder::AddCPUThrottlingOptOut()
	{
#if WITH_EDITOR
		if (GEditor && !CPUThrottlingOptOutHandle.IsValid())
		{
			CPUThrottlingOptOutHandle = GEditor->ShouldDisableCPUThrottlingDelegates.Add_GetRef(
				UEditorEngine::FShouldDisableCPUThrottling::CreateLambda([]()
				{
					return true;
				})).GetHandle();
		}
#endif
	}

	void FSceneCaptureRecorder::RemoveCPUThrottlingOptOut()
	{
#if WITH_EDITOR
		if (CPUThrottlingOptOutHandle.IsValid() && GEditor)
		{
			const int32 Index = GEditor->ShouldDisableCPUThrottlingDelegates.IndexOfByPredicate(
				[this](const UEditorEngine::FShouldDisableCPUThrottling& Delegate)
				{
					return Delegate.GetHandle() == CPUThrottlingOptOutHandle;
				});
			if (Index != INDEX_NONE)
			{
				GEditor->ShouldDisableCPUThrottlingDelegates.RemoveAtSwap(Index);
			}
		}
		CPUThrottlingOptOutHandle.Reset();
#endif
	}

	FRecorderHooks FSceneCaptureRecorder::GetHooks() const
	{
		FRecorderHooks Hooks = MakeDefaultHooks();
		if (HooksOverride.IsSet())
		{
			const FRecorderHooks& Override = HooksOverride.GetValue();
			if (Override.Now)
			{
				Hooks.Now = Override.Now;
			}
			if (Override.FreeDiskBytes)
			{
				Hooks.FreeDiskBytes = Override.FreeDiskBytes;
			}
			if (Override.CreateSource)
			{
				Hooks.CreateSource = Override.CreateSource;
			}
			if (Override.FindWorldInfo)
			{
				Hooks.FindWorldInfo = Override.FindWorldInfo;
			}
			if (!Override.RecordingsDirectory.IsEmpty())
			{
				Hooks.RecordingsDirectory = Override.RecordingsDirectory;
			}
			Hooks.bShowIndicator = Override.bShowIndicator;
		}
		return Hooks;
	}

	bool FSceneCaptureRecorder::Start(const FSceneCaptureRecordingOptions& Options, TOptional<double> RequestedDurationSeconds, FSceneCaptureRecordingStatus& OutStatus, FString& OutError)
	{
		check(IsInGameThread());
		OutStatus = FSceneCaptureRecordingStatus();

		if (ActiveRequest)
		{
			OutError = FString::Printf(TEXT("Recording %s is already active; stop it with StopViewportRecording before starting another."),
				*ActiveRequest->GetRecordingId().ToString(EGuidFormats::DigitsWithHyphens));
			return false;
		}
		if (!Tracker.IsAcceptingRequests())
		{
			OutError = TEXT("Viewport recording is unavailable while the SceneCaptureToolset module is not running.");
			return false;
		}

		if (Options.MaxResolution <= 0)
		{
			OutError = FString::Printf(TEXT("MaxResolution must be greater than zero; got %d."), Options.MaxResolution);
			return false;
		}
		if (!FMath::IsFinite(Options.FrameRate) || Options.FrameRate < 0.f)
		{
			OutError = FString::Printf(TEXT("FrameRate must be a finite number, zero or greater; got %g. Use 0 to capture every frame the viewport presents."),
				Options.FrameRate);
			return false;
		}
#if !WITH_EDITOR
		if (Options.ViewportId.IsValid())
		{
			OutError = FString::Printf(TEXT("ViewportId '%s' names an editor viewport, and this is not an editor build. Leave ViewportId unset."),
				*Options.ViewportId.ToString(EGuidFormats::DigitsWithHyphens));
			return false;
		}
#endif
		const TCHAR* DurationField = RequestedDurationSeconds.IsSet() ? TEXT("DurationSeconds") : TEXT("MaxDurationSeconds");
		const double RequestedLimit = RequestedDurationSeconds.Get(Options.MaxDurationSeconds);
		if (!FMath::IsFinite(RequestedLimit) || RequestedLimit <= 0.0)
		{
			OutError = FString::Printf(TEXT("%s must be a finite number greater than zero; got %g."), DurationField, RequestedLimit);
			return false;
		}

		TArray<FString> Warnings;
		const double MaxSeconds = FMath::Max(0.f, CVarMaxRecordingSeconds.GetValueOnGameThread());
		double LimitSeconds = RequestedLimit;
		if (RequestedLimit > MaxSeconds)
		{
			LimitSeconds = MaxSeconds;
			Warnings.Add(FString::Printf(TEXT("%s %g clamped to %g by r.SceneCaptureToolset.MaxRecordingSeconds."), DurationField, RequestedLimit, MaxSeconds));
		}

		FRecorderHooks Hooks = GetHooks();
		IFileManager::Get().MakeDirectory(*Hooks.RecordingsDirectory, true);
		if (const TOptional<uint64> FreeBytes = GetFreeBytesBelowFloor(Hooks, Hooks.RecordingsDirectory))
		{
			OutError = FString::Printf(TEXT("Free disk space on the volume holding %s is %llu MB, below the r.SceneCaptureToolset.RecordingMinFreeDiskMB floor of %d MB. Free some space before recording."),
				*Hooks.RecordingsDirectory, static_cast<unsigned long long>(FreeBytes.GetValue() / BytesPerMB), CVarRecordingMinFreeDiskMB.GetValueOnGameThread());
			return false;
		}

		// Before the source, so a platform that cannot encode never shows the indicator or starts capturing.
		FString UnsupportedError;
		if (!UE::MediaToolsetVideo::FVideoRecording::IsSupported(UnsupportedError))
		{
			OutError = UnsupportedError;
			return false;
		}

		FIntPoint OutputSize = FIntPoint::ZeroValue;
		FString SourceError;
		TUniquePtr<IRecordingFrameSource> Source = Hooks.CreateSource(Options, OutputSize, SourceError);
		if (!Source)
		{
			OutError = SourceError;
			return false;
		}
		if (OutputSize.X < 2 || OutputSize.Y < 2)
		{
			OutError = FString::Printf(TEXT("The output size %dx%d is too small to encode; recordings need at least 2x2 pixels. Raise MaxResolution or enlarge the viewport."),
				OutputSize.X, OutputSize.Y);
			return false;
		}

		FViewportRecordingRequest::FParams Params;
		Params.RecordingId = FGuid::NewGuid();
		Params.FilesystemPath = FPaths::Combine(Hooks.RecordingsDirectory, MakeRecordingFileName(FDateTime::Now(), Params.RecordingId));
		Params.Options = Options;
		if (Options.Source == ESceneCaptureRecordingSource::GameViewport)
		{
			Params.WorldInfo = Hooks.FindWorldInfo(Options.World);
		}
		const bool bShowIndicator = Hooks.bShowIndicator;
		Params.Hooks = MoveTemp(Hooks);
		Params.Source = MoveTemp(Source);
		Params.OutputSize = OutputSize;
		Params.LimitSeconds = LimitSeconds;
		Params.LimitReason = RequestedDurationSeconds.IsSet() ? ESceneCaptureRecordingStopReason::Requested : ESceneCaptureRecordingStopReason::DurationLimit;
		Params.Warnings = MoveTemp(Warnings);

		UE::MediaToolsetVideo::FVideoRecordingSettings Settings;
		Settings.FilesystemPath = Params.FilesystemPath;
		Settings.Dimensions = OutputSize;
		Settings.NominalFrameRate = GetNominalFrameRate(Options);
		Settings.QueueBudgetBytes = 0;

		// Before the worker creates the .partial, so another editor's startup sweep never sees it unowned.
		if (!WritePartialRecordingOwner(Params.FilesystemPath, GetCurrentPartialRecordingOwner()))
		{
			UE_LOGF(LogSceneCaptureToolset, Warning, "Could not write %ls; another editor may treat the recording as abandoned once it is 10 minutes old.",
				*GetPartialRecordingOwnerPath(Params.FilesystemPath));
		}

		const TSharedRef<FViewportRecordingRequest> Request = MakeShared<FViewportRecordingRequest>(*this, MoveTemp(Params),
			UE::MediaToolsetVideo::FVideoRecording::Start(Tracker, Settings));
		Tracker.AddRequest(Request);
		ActiveRequest = Request;
		AddCPUThrottlingOptOut();
		if (bShowIndicator)
		{
			Request->ShowIndicator();
		}
		OutStatus = Request->GetStatus();
		return true;
	}

	void FSceneCaptureRecorder::Stop(const FGuid& RecordingId, UToolCallAsyncResultSceneCaptureRecording* Result)
	{
		check(IsInGameThread());
		if (!Result)
		{
			return;
		}
		if (ActiveRequest && ActiveRequest->GetRecordingId() == RecordingId)
		{
			ActiveRequest->AddWaiter(Result);
			ActiveRequest->RequestStop(ESceneCaptureRecordingStopReason::Requested);
			return;
		}
		for (const FFinishedRecording& Finished : FinishedRecordings)
		{
			if (Finished.Status.RecordingId == RecordingId)
			{
				CompleteFromFinished(Finished, Result);
				return;
			}
		}
		Result->SetError(FString::Printf(TEXT("No viewport recording has the id '%s'. ListViewportRecordings lists this session's recordings and their ids."),
			*RecordingId.ToString(EGuidFormats::DigitsWithHyphens)));
	}

	void FSceneCaptureRecorder::Record(const FSceneCaptureRecordingOptions& Options, float DurationSeconds, UToolCallAsyncResultSceneCaptureRecording* Result)
	{
		check(IsInGameThread());
		if (!Result)
		{
			return;
		}
		FSceneCaptureRecordingStatus Status;
		FString Error;
		if (!Start(Options, static_cast<double>(DurationSeconds), Status, Error))
		{
			Result->SetError(FString::Printf(TEXT("RecordViewport: %s"), *Error));
			return;
		}
		ActiveRequest->AddWaiter(Result);
		ActiveRequest->WatchCallCancellation(Result);
	}

	TArray<FSceneCaptureRecordingStatus> FSceneCaptureRecorder::List() const
	{
		check(IsInGameThread());
		TArray<FSceneCaptureRecordingStatus> Statuses;
		Statuses.Reserve(FinishedRecordings.Num() + 1);
		for (const FFinishedRecording& Finished : FinishedRecordings)
		{
			Statuses.Add(ResolveStatus(Finished));
		}
		if (ActiveRequest)
		{
			Statuses.Add(ActiveRequest->GetStatus());
		}
		return Statuses;
	}

	void FSceneCaptureRecorder::StopFromUser()
	{
		check(IsInGameThread());
		if (ActiveRequest)
		{
			ActiveRequest->RequestStop(ESceneCaptureRecordingStopReason::Requested);
		}
	}

	void FSceneCaptureRecorder::CancelFromUser()
	{
		check(IsInGameThread());
		if (ActiveRequest)
		{
			ActiveRequest->CancelByUser();
		}
	}

	TOptional<FSceneCaptureRecordingStatus> FSceneCaptureRecorder::GetActiveStatus() const
	{
		check(IsInGameThread());
		if (ActiveRequest)
		{
			return ActiveRequest->GetStatus();
		}
		return {};
	}

	void FSceneCaptureRecorder::OnRecordingSettled(const FViewportRecordingRequest& Request, FFinishedRecording&& Finished)
	{
		FinishedRecordings.Add(MoveTemp(Finished));
		if (ActiveRequest.Get() == &Request)
		{
			ActiveRequest.Reset();
			RemoveCPUThrottlingOptOut();
		}
	}

	FSceneCaptureRecordingStatus FSceneCaptureRecorder::ResolveStatus(const FFinishedRecording& Finished)
	{
		FSceneCaptureRecordingStatus Status = Finished.Status;
		// A caller can hold a returned status past PIE's end, and a strong reference to a PIE world then trips the
		// engine's leaked-world check.
		if (Status.Result.IsSet() && Status.Result->World.IsSet() && Status.Result->World->WorldType != EWorldType::PIE)
		{
			Status.Result->World->World = Finished.WorldObject.Get();
		}
		return Status;
	}

	void FSceneCaptureRecorder::CompleteFromFinished(const FFinishedRecording& Finished, UToolCallAsyncResultSceneCaptureRecording* Result)
	{
		FSceneCaptureRecordingStatus Status = ResolveStatus(Finished);
		if (Status.Result.IsSet())
		{
			Result->SetValue(MoveTemp(Status.Result.GetValue()));
		}
		else
		{
			Result->SetError(Status.Error);
		}
	}

#if WITH_DEV_AUTOMATION_TESTS
	void FSceneCaptureRecorder::SetHooksForTesting(TOptional<FRecorderHooks> Hooks)
	{
		check(IsInGameThread());
		HooksOverride = MoveTemp(Hooks);
	}

	void FSceneCaptureRecorder::ResetForTesting()
	{
		check(IsInGameThread());
		// Held so the request outlives the settle that unlists it.
		if (const TSharedPtr<FViewportRecordingRequest> Request = ActiveRequest)
		{
			Request->Drain();
		}
		FinishedRecordings.Reset();
	}

	void FSceneCaptureRecorder::HandleEnginePreExitForTesting()
	{
		check(IsInGameThread());
		HandleEnginePreExit();
	}

	bool FSceneCaptureRecorder::IsCPUThrottlingOptOutRegisteredForTesting() const
	{
#if WITH_EDITOR
		return GEditor && CPUThrottlingOptOutHandle.IsValid()
			&& GEditor->ShouldDisableCPUThrottlingDelegates.ContainsByPredicate([this](const UEditorEngine::FShouldDisableCPUThrottling& Delegate)
			{
				return Delegate.GetHandle() == CPUThrottlingOptOutHandle;
			});
#else
		return false;
#endif
	}

	TOptional<UE::MediaToolsetVideo::EVideoRecordingState> FSceneCaptureRecorder::GetActiveEncoderStateForTesting() const
	{
		check(IsInGameThread());
		if (ActiveRequest)
		{
			return ActiveRequest->GetEncoderStateForTesting();
		}
		return {};
	}

	void FSceneCaptureRecorder::TickForTesting()
	{
		check(IsInGameThread());
		if (const TSharedPtr<FViewportRecordingRequest> Request = ActiveRequest)
		{
			Request->Tick();
		}
	}
#endif
}
