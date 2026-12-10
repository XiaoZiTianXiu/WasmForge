// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolsetVideo/VideoRecording.h"

#include "CoreGlobals.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"
#include "MediaToolsetVideo/MediaRequest.h"
#include "MediaToolsetVideoLog.h"
#include "Misc/AssertionMacros.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "VideoBackendSelection.h"

static TAutoConsoleVariable<int32> CVarRecordingQueueBudgetMB(
	TEXT("r.MediaToolsetVideo.RecordingQueueBudgetMB"),
	2048,
	TEXT("Memory, in MB, that a video recording may hold in frames waiting to be encoded. Frames beyond it are dropped and counted."));

namespace UE::MediaToolsetVideo
{
#if WITH_DEV_AUTOMATION_TESTS
	namespace
	{
		/** Game thread only. */
		TFunction<TUniquePtr<IVideoFileWriter>()>& GetWriterFactoryOverride()
		{
			static TFunction<TUniquePtr<IVideoFileWriter>()> Factory;
			return Factory;
		}

		/** Game thread only. */
		FString& GetUnsupportedErrorOverride()
		{
			static FString Error;
			return Error;
		}

		/** Game thread only. */
		TFunction<bool(const FString&)>& GetDeleteFileOverride()
		{
			static TFunction<bool(const FString&)> DeleteFile;
			return DeleteFile;
		}
	}

	void FVideoRecording::SetWriterFactoryForTesting(TFunction<TUniquePtr<IVideoFileWriter>()> Factory)
	{
		check(IsInGameThread());
		GetWriterFactoryOverride() = MoveTemp(Factory);
	}

	void FVideoRecording::SetDeleteFileForTesting(TFunction<bool(const FString& FilesystemPath)> DeleteFile)
	{
		check(IsInGameThread());
		GetDeleteFileOverride() = MoveTemp(DeleteFile);
	}

	void FVideoRecording::SetUnsupportedErrorForTesting(const FString& Error)
	{
		check(IsInGameThread());
		GetUnsupportedErrorOverride() = Error;
	}
#endif

	bool FVideoRecording::IsSupported(FString& OutError)
	{
		check(IsInGameThread());
#if WITH_DEV_AUTOMATION_TESTS
		if (!GetUnsupportedErrorOverride().IsEmpty())
		{
			OutError = GetUnsupportedErrorOverride();
			return false;
		}
		if (GetWriterFactoryOverride())
		{
			return true;
		}
#endif
		return IVideoFileWriter::IsSupported(OutError);
	}

	FVideoRecording::FVideoRecording(FMediaRequestTracker& InTracker, const FVideoRecordingSettings& InSettings, int64 InQueueBudgetBytes)
		: Tracker(InTracker)
		, Settings(InSettings)
		, QueueBudgetBytes(InQueueBudgetBytes)
		, WorkEvent(FPlatformProcess::GetSynchEventFromPool(false))
	{
	}

	FVideoRecording::~FVideoRecording()
	{
		// FThread asserts if destroyed joinable; joining here instead would make the last reference
		// holder's thread wait on the encoder.
		ensureMsgf(!bThreadStarted || bJoined, TEXT("A video recording was destroyed before its worker thread was joined."));
		FPlatformProcess::ReturnSynchEventToPool(WorkEvent);
	}

	TSharedRef<FVideoRecording, ESPMode::ThreadSafe> FVideoRecording::Start(FMediaRequestTracker& Tracker, const FVideoRecordingSettings& Settings)
	{
		check(IsInGameThread());

		const int64 FrameBytes = static_cast<int64>(Settings.Dimensions.X) * Settings.Dimensions.Y * static_cast<int64>(sizeof(FColor));
		const int64 RequestedBudget = Settings.QueueBudgetBytes > 0
			? Settings.QueueBudgetBytes
			: static_cast<int64>(CVarRecordingQueueBudgetMB.GetValueOnGameThread()) * 1024 * 1024;
		const int64 Budget = FMath::Max(RequestedBudget, 2 * FrameBytes);

		TSharedRef<FVideoRecording, ESPMode::ThreadSafe> Recording = MakeShareable(new FVideoRecording(Tracker, Settings, Budget));
#if WITH_DEV_AUTOMATION_TESTS
		Recording->WriterFactory = GetWriterFactoryOverride();
		Recording->DeleteFileOverride = GetDeleteFileOverride();
#endif

		FString SelectionError;
		const bool bSelected = SelectVideoWriter(Recording->WriterSelection, SelectionError);
#if WITH_DEV_AUTOMATION_TESTS
		const bool bNeedsSelection = !Recording->WriterFactory;
#else
		const bool bNeedsSelection = true;
#endif
		if (!bSelected && bNeedsSelection)
		{
			Recording->Settle(EVideoRecordingState::Failed, SelectionError);
			return Recording;
		}

		if (!FPlatformProcess::SupportsMultithreading())
		{
			// Not run inline: a recording lasts as long as its caller keeps feeding it, which no
			// single-threaded tick could encode alongside.
			Recording->Settle(EVideoRecordingState::Failed, TEXT("Video recording needs a worker thread, which this platform does not provide."));
			return Recording;
		}

		// Raw this: the owner joins the worker before releasing its last reference, which the
		// destructor checks.
		FVideoRecording* RawRecording = &Recording.Get();
		Recording->Thread = FThread(TEXT("MediaToolsetVideoRecording"), [RawRecording]()
		{
			RawRecording->Run();
		});
		Recording->bThreadStarted = true;
		Tracker.NoteWorkerThreadStarted();
		return Recording;
	}

	bool FVideoRecording::IsTerminal(EVideoRecordingState InState)
	{
		return InState == EVideoRecordingState::Finalized
			|| InState == EVideoRecordingState::Discarded
			|| InState == EVideoRecordingState::Failed;
	}

	bool FVideoRecording::EnqueueFrame(TArray<FColor>&& Pixels, double TimeSeconds)
	{
		const int64 Bytes = static_cast<int64>(Pixels.Num()) * static_cast<int64>(sizeof(FColor));
		{
			FScopeLock ScopeLock(&Lock);
			const bool bAccepting = (Progress.State == EVideoRecordingState::Opening || Progress.State == EVideoRecordingState::Recording)
				&& !bStopRequested && !bDiscardRequested;
			const bool bRightSize = static_cast<int64>(Pixels.Num()) == static_cast<int64>(Settings.Dimensions.X) * Settings.Dimensions.Y;
			const bool bTimeAdvances = !FirstFrameTimeSeconds.IsSet() || TimeSeconds > LastAcceptedTimeSeconds;
			const bool bFitsBudget = Progress.QueuedBytes + Bytes <= QueueBudgetBytes;
			if (!bAccepting || !bRightSize || !bTimeAdvances || !bFitsBudget)
			{
				++Progress.FramesDropped;
				return false;
			}

			if (!FirstFrameTimeSeconds.IsSet())
			{
				FirstFrameTimeSeconds = TimeSeconds;
			}
			LastAcceptedTimeSeconds = TimeSeconds;
			Queue.Add(FQueuedFrame{ MoveTemp(Pixels), TimeSeconds - FirstFrameTimeSeconds.GetValue() });
			Progress.QueuedBytes += Bytes;
			++Progress.FramesAccepted;
		}
		WorkEvent->Trigger();
		return true;
	}

	void FVideoRecording::RequestStop()
	{
		{
			FScopeLock ScopeLock(&Lock);
			if (Progress.State == EVideoRecordingState::Opening || Progress.State == EVideoRecordingState::Recording)
			{
				Progress.State = EVideoRecordingState::Finalizing;
			}
			bStopRequested = true;
		}
		WorkEvent->Trigger();
	}

	void FVideoRecording::Discard()
	{
		{
			// Under the lock so that Settle's read of the flag orders against it: either the
			// worker sees it before settling, or the state is already terminal and it is moot.
			FScopeLock ScopeLock(&Lock);
			if (IsTerminal(Progress.State))
			{
				return;
			}
			bDiscardRequested = true;
		}
		{
			// A writer published after this point is caught instead by Run's own check of the flag set above.
			FScopeLock WriterScopeLock(&WriterLock);
			if (AbortableWriter)
			{
				AbortableWriter->RequestAbort();
			}
		}
		WorkEvent->Trigger();
	}

	FVideoRecordingProgress FVideoRecording::GetProgress() const
	{
		FScopeLock ScopeLock(&Lock);
		return Progress;
	}

	bool FVideoRecording::TryJoin()
	{
		check(IsInGameThread());
		if (bJoined)
		{
			return true;
		}
		if (!IsTerminal(GetProgress().State))
		{
			return false;
		}
		// Settled means Run has released the writer and has nothing left to do but return. Join is a
		// no-op when no thread was started.
		Join();
		return true;
	}

	void FVideoRecording::Join()
	{
		check(IsInGameThread());
		if (bJoined || !bThreadStarted)
		{
			return;
		}
		Thread.Join();
		bJoined = true;
		Tracker.NoteWorkerThreadJoined();
	}

	void FVideoRecording::DiscardFinalized()
	{
		check(IsInGameThread());
		check(bJoined || !bThreadStarted);
		if (GetProgress().State != EVideoRecordingState::Finalized)
		{
			return;
		}
		DeleteFinalizedFile();
		FScopeLock ScopeLock(&Lock);
		Progress.State = EVideoRecordingState::Discarded;
	}

	void FVideoRecording::DeleteFinalizedFile()
	{
		const auto DeleteFile = [this]()
		{
#if WITH_DEV_AUTOMATION_TESTS
			if (DeleteFileOverride)
			{
				return DeleteFileOverride(Settings.FilesystemPath);
			}
#endif
			return IFileManager::Get().Delete(*Settings.FilesystemPath, false, true, true);
		};
		// One retry, since a scanner or indexer that noticed the new file can hold it open for a moment.
		bool bDeleted = DeleteFile();
		if (!bDeleted)
		{
			FPlatformProcess::Sleep(0.1f);
			bDeleted = DeleteFile();
		}
		if (!bDeleted)
		{
			UE_LOGF(LogMediaToolsetVideo, Warning, "A discarded recording could not be deleted after it was finalized: %ls", *Settings.FilesystemPath);
			FScopeLock ScopeLock(&Lock);
			Progress.bFinalizedFileKept = true;
			Progress.Error = FString::Printf(TEXT("The finalized recording could not be deleted and is still on disk at %s."), *Settings.FilesystemPath);
		}
	}

	TOptional<FVideoRecording::FQueuedFrame> FVideoRecording::PopFrame(bool& bOutStoppedAndDrained)
	{
		FScopeLock ScopeLock(&Lock);
		// Read with the queue under one lock: a frame enqueued just before a stop must be seen
		// before the stop is.
		bOutStoppedAndDrained = Queue.IsEmpty() && bStopRequested;
		if (Queue.IsEmpty())
		{
			return {};
		}
		FQueuedFrame Frame = MoveTemp(Queue[0]);
		Queue.RemoveAt(0, EAllowShrinking::No);
		return Frame;
	}

	void FVideoRecording::ReleaseFrameBytes(const FQueuedFrame& Frame, bool bWritten)
	{
		FScopeLock ScopeLock(&Lock);
		Progress.QueuedBytes -= static_cast<int64>(Frame.Pixels.Num()) * static_cast<int64>(sizeof(FColor));
		if (bWritten)
		{
			++Progress.FramesWritten;
			Progress.LastFrameTimeSeconds = Frame.TimeSeconds;
		}
		else
		{
			++Progress.FramesDropped;
		}
	}

	void FVideoRecording::OnWriterOpened(FIntPoint WriterDimensions)
	{
		FScopeLock ScopeLock(&Lock);
		Progress.Dimensions = WriterDimensions;
		// A stop that arrived during Open has already moved the state to Finalizing.
		if (Progress.State == EVideoRecordingState::Opening)
		{
			Progress.State = EVideoRecordingState::Recording;
		}
	}

	void FVideoRecording::StopIntakeWithError(const FString& WriteError)
	{
		FScopeLock ScopeLock(&Lock);
		Progress.Error = WriteError;
		bStopRequested = true;
		if (Progress.State == EVideoRecordingState::Opening || Progress.State == EVideoRecordingState::Recording)
		{
			Progress.State = EVideoRecordingState::Finalizing;
		}
		Progress.FramesDropped += Queue.Num();
		for (const FQueuedFrame& Frame : Queue)
		{
			Progress.QueuedBytes -= static_cast<int64>(Frame.Pixels.Num()) * static_cast<int64>(sizeof(FColor));
		}
		Queue.Empty();
	}

	void FVideoRecording::SetFinalizing()
	{
		FScopeLock ScopeLock(&Lock);
		if (!IsTerminal(Progress.State))
		{
			Progress.State = EVideoRecordingState::Finalizing;
		}
	}

	void FVideoRecording::CollectWriterWarnings(IVideoFileWriter& Writer)
	{
		TArray<FString> NewWarnings;
		Writer.CollectWarnings(NewWarnings);
		const double ShortenedSeconds = Writer.GetShortenedSeconds();
		FScopeLock ScopeLock(&Lock);
		Progress.Warnings.Append(MoveTemp(NewWarnings));
		Progress.ShortenedSeconds = ShortenedSeconds;
	}

	void FVideoRecording::SetAbortableWriter(IVideoFileWriter* Writer)
	{
		FScopeLock WriterScopeLock(&WriterLock);
		AbortableWriter = Writer;
	}

	void FVideoRecording::ReleaseWriter(TUniquePtr<IVideoFileWriter>& Writer)
	{
		SetAbortableWriter(nullptr);
		Writer.Reset();
	}

	void FVideoRecording::Settle(EVideoRecordingState Outcome, const FString& InError)
	{
		check(IsTerminal(Outcome));
		TArray<FQueuedFrame> Released;
		{
			FScopeLock ScopeLock(&Lock);
			Progress.State = bDiscardRequested ? EVideoRecordingState::Discarded : Outcome;
			if (Progress.State == EVideoRecordingState::Failed)
			{
				Progress.Error = InError;
			}
			Released = MoveTemp(Queue);
			Queue.Reset();
			Progress.QueuedBytes = 0;
		}
		// Released frames free here, outside the lock the game thread enqueues under.
	}

	TConstArrayView<FColor> FVideoRecording::CropToEven(const TArray<FColor>& Pixels, FIntPoint SourceSize, FIntPoint WriterSize, TArray<FColor>& Scratch)
	{
		if (SourceSize == WriterSize)
		{
			return Pixels;
		}
		check(WriterSize.X <= SourceSize.X && WriterSize.Y <= SourceSize.Y);
		Scratch.SetNumUninitialized(WriterSize.X * WriterSize.Y, EAllowShrinking::No);
		for (int32 Row = 0; Row < WriterSize.Y; ++Row)
		{
			FMemory::Memcpy(&Scratch[Row * WriterSize.X], &Pixels[Row * SourceSize.X], WriterSize.X * sizeof(FColor));
		}
		return Scratch;
	}

	void FVideoRecording::Run()
	{
		TUniquePtr<IVideoFileWriter> Writer;
		FString CreateError;
#if WITH_DEV_AUTOMATION_TESTS
		Writer = WriterFactory ? WriterFactory() : CreateVideoFileWriter(WriterSelection, CreateError);
#else
		Writer = CreateVideoFileWriter(WriterSelection, CreateError);
#endif
		if (!Writer)
		{
			Settle(EVideoRecordingState::Failed, CreateError.IsEmpty() ? FString(TEXT("Video recording is not supported on this platform.")) : CreateError);
			return;
		}
		// Before the discard check below, so a Discard either is seen there or finds this writer to abort.
		SetAbortableWriter(Writer.Get());
		// Declared after Writer, so it runs before Writer is destroyed on any path that skips ReleaseWriter.
		ON_SCOPE_EXIT
		{
			SetAbortableWriter(nullptr);
		};

		FString OpenError;
		if (bDiscardRequested || !Writer->Open(Settings.FilesystemPath, Settings.Dimensions, Settings.NominalFrameRate, OpenError))
		{
			// Destroying an unfinalized writer deletes any .partial.
			ReleaseWriter(Writer);
			Settle(EVideoRecordingState::Failed, OpenError);
			return;
		}

		const FIntPoint WriterDimensions = Writer->GetDimensions();
		if (WriterDimensions.X > Settings.Dimensions.X || WriterDimensions.Y > Settings.Dimensions.Y)
		{
			ReleaseWriter(Writer);
			Settle(EVideoRecordingState::Failed, FString::Printf(TEXT("The video writer opened at %dx%d, larger than the %dx%d frames it would be given."),
				WriterDimensions.X, WriterDimensions.Y, Settings.Dimensions.X, Settings.Dimensions.Y));
			return;
		}
		OnWriterOpened(WriterDimensions);

		TArray<FColor> CropScratch;
		for (;;)
		{
			if (bDiscardRequested)
			{
				ReleaseWriter(Writer);
				Settle(EVideoRecordingState::Discarded);
				return;
			}
			bool bStoppedAndDrained = false;
			TOptional<FQueuedFrame> Frame = PopFrame(bStoppedAndDrained);
			if (!Frame)
			{
				if (bStoppedAndDrained)
				{
					break;
				}
				// Woken by enqueue, stop and discard; the timeout is only a safety net.
				WorkEvent->Wait(50);
				continue;
			}

			FString WriteError;
			const bool bWrote = Writer->WriteFrame(CropToEven(Frame->Pixels, Settings.Dimensions, WriterDimensions, CropScratch), Frame->TimeSeconds, WriteError);
			ReleaseFrameBytes(*Frame, bWrote);
			CollectWriterWarnings(*Writer);
			if (!bWrote)
			{
				StopIntakeWithError(WriteError);
				break;
			}
		}

		if (bDiscardRequested)
		{
			ReleaseWriter(Writer);
			Settle(EVideoRecordingState::Discarded);
			return;
		}
		const FVideoRecordingProgress Drained = GetProgress();
		if (Drained.FramesWritten == 0)
		{
			// A first frame that failed to write has already said why there are none.
			ReleaseWriter(Writer);
			Settle(EVideoRecordingState::Failed, Drained.Error.IsEmpty() ? FString(VideoRecordingNoFramesError) : Drained.Error);
			return;
		}

		SetFinalizing();
		FString FinalizeError;
		const bool bFinalized = Writer->Finalize(FinalizeError);
		CollectWriterWarnings(*Writer);
		ReleaseWriter(Writer);
		if (!bFinalized)
		{
			Settle(EVideoRecordingState::Failed, FinalizeError);
			return;
		}

		// A discard that arrived while Finalize ran still wins, since the state was not yet terminal.
		// The flag is read under the lock Discard sets it under, so a discard can no longer slip in
		// once this has settled as Finalized.
		{
			FScopeLock ScopeLock(&Lock);
			if (!bDiscardRequested)
			{
				Progress.State = EVideoRecordingState::Finalized;
				Queue.Reset();
				Progress.QueuedBytes = 0;
				return;
			}
		}
		DeleteFinalizedFile();
		Settle(EVideoRecordingState::Discarded);
	}
}
