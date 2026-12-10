// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "HAL/CriticalSection.h"
#include "HAL/Thread.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "MediaToolsetVideo/VideoFileWriter.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#include <atomic>

class FEvent;

namespace UE::MediaToolsetVideo
{
	class FMediaRequestTracker;

	struct FVideoRecordingSettings
	{
		/** Final .mp4 path. The writer works at FilesystemPath + ".partial". */
		FString FilesystemPath;
		FIntPoint Dimensions = FIntPoint::ZeroValue;
		double NominalFrameRate = 30.0;
		/** Zero reads r.MediaToolsetVideo.RecordingQueueBudgetMB. Always at least two frames' worth. */
		int64 QueueBudgetBytes = 0;
	};

	enum class EVideoRecordingState : uint8
	{
		Opening,     // worker is creating and opening the writer; frames queue
		Recording,   // accepting frames
		Finalizing,  // stop requested; worker drains the queue, then finalizes
		Finalized,   // file exists at FilesystemPath (Error may still describe a mid-stream write failure)
		Discarded,   // Discard() won; nothing on disk, unless bFinalizedFileKept
		Failed,      // nothing on disk; Error says why (includes "no frames")
	};

	/** Error of a recording that failed because no frame was written, with no earlier error to report instead. */
	inline const TCHAR* const VideoRecordingNoFramesError = TEXT("The recording received no frames.");

	struct FVideoRecordingProgress
	{
		EVideoRecordingState State = EVideoRecordingState::Opening;
		int32 FramesAccepted = 0;
		int32 FramesWritten = 0;
		int32 FramesDropped = 0;
		int64 QueuedBytes = 0;
		/** Rebased presentation time of the last written frame; the first accepted frame is zero. */
		double LastFrameTimeSeconds = 0.0;
		FIntPoint Dimensions = FIntPoint::ZeroValue;
		FString Error;
		/** Discarded only: the finalized file could not be deleted and is still on disk, which Error names. */
		bool bFinalizedFileKept = false;
		/** What the writer has reported about the file so far, such as stretches it shortened. */
		TArray<FString> Warnings;
		/** How much shorter the file is than LastFrameTimeSeconds implies; see IVideoFileWriter::GetShortenedSeconds. */
		double ShortenedSeconds = 0.0;
	};

	/**
	 * One recording to an MP4: a bounded frame queue the game thread fills, and a worker thread that
	 * owns the writer and drains the queue into it. Not an FMediaRequest; owners wrap it in their own.
	 */
	class FVideoRecording : public TSharedFromThis<FVideoRecording, ESPMode::ThreadSafe>
	{
	public:
		/**
		 * Game thread. Whether a recording started now can get a working writer: IVideoFileWriter::IsSupported,
		 * or true while a test writer factory is installed. OutError names the platform or the missing DLL.
		 */
		[[nodiscard]] MEDIATOOLSETVIDEO_API static bool IsSupported(FString& OutError);

		/**
		 * Game thread. Settles which writer to use from r.MediaToolsetVideo.Backend now, then starts the worker, which
		 * creates and opens that writer; never waits for Open.
		 */
		[[nodiscard]] MEDIATOOLSETVIDEO_API static TSharedRef<FVideoRecording, ESPMode::ThreadSafe> Start(
			FMediaRequestTracker& Tracker, const FVideoRecordingSettings& Settings);

		/** The worker must already have been joined, through TryJoin or Join. */
		MEDIATOOLSETVIDEO_API ~FVideoRecording();

		/**
		 * Game thread. Queues a frame of Settings.Dimensions pixels, rounded to the writer's even size by
		 * cropping the last row/column. Returns false when the frame was dropped (budget full, wrong
		 * size, non-increasing time, or no longer accepting). Never blocks.
		 */
		MEDIATOOLSETVIDEO_API bool EnqueueFrame(TArray<FColor>&& Pixels, double TimeSeconds);

		/** Any thread. Stops intake; the worker drains the queue, then finalizes. Idempotent. */
		MEDIATOOLSETVIDEO_API void RequestStop();

		/**
		 * Any thread. Abandons the recording, queued frames and partial file alike. Wins over a stop in progress, and
		 * aborts a writer blocked in a write or in Finalize, so a Join that follows does not wait on the encoder.
		 * Idempotent.
		 */
		MEDIATOOLSETVIDEO_API void Discard();

		/** Any thread. */
		MEDIATOOLSETVIDEO_API FVideoRecordingProgress GetProgress() const;

		/** Game thread. Joins the worker once the state is terminal, returning true when joined. Call each tick. */
		MEDIATOOLSETVIDEO_API bool TryJoin();

		/** Game thread. Blocks until the worker exits. For an owner's FMediaRequest::Drain only. */
		MEDIATOOLSETVIDEO_API void Join();

		/**
		 * Game thread, once joined. Deletes the file of a Finalized recording that its owner refuses after the fact,
		 * and settles it as Discarded. If the file will not delete, bFinalizedFileKept is set and Error names its path.
		 * Does nothing in any other state.
		 */
		MEDIATOOLSETVIDEO_API void DiscardFinalized();

#if WITH_DEV_AUTOMATION_TESTS
		/** Overrides IVideoFileWriter::Create for recordings started after this call. Unset restores it. */
		MEDIATOOLSETVIDEO_API static void SetWriterFactoryForTesting(TFunction<TUniquePtr<IVideoFileWriter>()> Factory);

		/** Overrides how recordings started after this call delete a finalized file they discard. Unset restores it. */
		MEDIATOOLSETVIDEO_API static void SetDeleteFileForTesting(TFunction<bool(const FString& FilesystemPath)> DeleteFile);

		/** Makes IsSupported fail with Error, whatever factory is installed. Empty restores it. */
		MEDIATOOLSETVIDEO_API static void SetUnsupportedErrorForTesting(const FString& Error);
#endif

	private:
		struct FQueuedFrame
		{
			TArray<FColor> Pixels;
			/** Rebased to the first accepted frame. */
			double TimeSeconds = 0.0;
		};

		FVideoRecording(FMediaRequestTracker& InTracker, const FVideoRecordingSettings& InSettings, int64 InQueueBudgetBytes);

		/** Worker thread body. */
		void Run();

		/** Worker. The next queued frame, if any; its bytes stay counted until ReleaseFrameBytes. */
		TOptional<FQueuedFrame> PopFrame(bool& bOutStoppedAndDrained);
		void ReleaseFrameBytes(const FQueuedFrame& Frame, bool bWritten);
		void OnWriterOpened(FIntPoint WriterDimensions);
		void StopIntakeWithError(const FString& WriteError);
		void SetFinalizing();

		/** Worker. Moves the writer's new warnings, and how much it has shortened the file, into Progress. */
		void CollectWriterWarnings(IVideoFileWriter& Writer);

		/** Worker. Makes Writer the one Discard aborts, or none when null. */
		void SetAbortableWriter(IVideoFileWriter* Writer);

		/** Worker. Stops Discard reaching the writer, then destroys it, which deletes any .partial. */
		void ReleaseWriter(TUniquePtr<IVideoFileWriter>& Writer);

		/**
		 * Moves to a terminal state, or to Discarded if a discard was requested, and releases the queue.
		 * Callers must already have left nothing on disk unless Outcome is Finalized.
		 */
		void Settle(EVideoRecordingState Outcome, const FString& InError = FString());

		/** Deletes the finalized file, retrying once; on failure sets bFinalizedFileKept and an Error naming it. Any thread. */
		void DeleteFinalizedFile();

		/** Crops Pixels from SourceSize to WriterSize, using Scratch only when the sizes differ. */
		static TConstArrayView<FColor> CropToEven(const TArray<FColor>& Pixels, FIntPoint SourceSize, FIntPoint WriterSize, TArray<FColor>& Scratch);

		static bool IsTerminal(EVideoRecordingState InState);

		FMediaRequestTracker& Tracker;
		const FVideoRecordingSettings Settings;
		const int64 QueueBudgetBytes;
		/** Set by Start before the worker begins; read only by the worker after that. */
		FVideoWriterSelection WriterSelection;
#if WITH_DEV_AUTOMATION_TESTS
		/** Both captured at Start, so a seam installed or cleared mid-recording does not race the worker. */
		TFunction<TUniquePtr<IVideoFileWriter>()> WriterFactory;
		TFunction<bool(const FString&)> DeleteFileOverride;
#endif

		/** Guards every field below it up to the atomics. Never held across a writer call. */
		mutable FCriticalSection Lock;
		TArray<FQueuedFrame> Queue;
		FVideoRecordingProgress Progress;
		TOptional<double> FirstFrameTimeSeconds;
		double LastAcceptedTimeSeconds = 0.0;

		std::atomic<bool> bStopRequested{false};
		std::atomic<bool> bDiscardRequested{false};

		/** Auto-reset; wakes the worker on enqueue, stop and discard. */
		FEvent* WorkEvent = nullptr;

		/**
		 * Guards AbortableWriter, the worker's writer as Discard sees it. Separate from Lock, which is never held
		 * across a writer call, because RequestAbort is called under it; the worker clears the pointer under it
		 * before destroying the writer, so an abort never reaches a destroyed writer.
		 */
		FCriticalSection WriterLock;
		IVideoFileWriter* AbortableWriter = nullptr;

		/** Game thread only. */
		FThread Thread;
		bool bThreadStarted = false;
		bool bJoined = false;
	};
}
