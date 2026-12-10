// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transcoder/TmvMediaPlayerFrameProducer.h"

#include "Async/Async.h"
#include "Engine/TextureRenderTarget2D.h"
#include "FileMediaSource.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "IImageWrapperModule.h"
#include "IMediaClock.h"
#include "IMediaClockDriver.h"
#include "IMediaControls.h"
#include "IMediaEventSink.h"
#include "IMediaModule.h"
#include "IMediaPlayer.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "MediaDelegates.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "MediaSampleSink.h"
#include "MediaPlaylist.h"
#include "MediaSource.h"
#include "MediaTexture.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHICommandList.h"
#include "RHIGlobals.h"
#include "ScreenPass.h"
#include "TextureResource.h"
#include "UObject/GarbageCollection.h"
#include "TmvMediaLog.h"
#include "TmvMediaPlayerFrameProducerResource.h"
#include "TmvMediaTranscodeMediaTexture.h"
#include "Transcoder/TmvMediaFrameConverter.h"
#include "Transcoder/TmvMediaFrameMips.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeMemoryBudget.h"
#include "Utils/TmvMediaTimeUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TmvMediaPlayerFrameProducer)

static float GTmvTranscodeMediaPlayerPumpBudgetMs = 20.0f;
static FAutoConsoleVariableRef CVarTmvTranscodeMediaPlayerPumpBudgetMs(
	TEXT("TmvMedia.Transcode.MediaPlayer.PumpBudgetMs"),
	GTmvTranscodeMediaPlayerPumpBudgetMs,
	TEXT("Raise this for faster transcodes at the cost of a less responsive editor while one runs; 0 reads one frame per ")
	TEXT("engine tick, as the media clock does.\n")
	TEXT("Milliseconds of each tick a transcode may spend reading frames from a media player (one with V2 timing) ")
	TEXT("back to back. It is checked between frames, so a tick can run over by the time one frame takes to decode. ")
	TEXT("Default 20."),
	ECVF_Default);

namespace UE::TmvMedia::Private
{
	/** A sample the player delivered. */
	struct FDeliveredSample
	{
		FTimespan Time = FTimespan::MinValue();
		FTimespan Duration = FTimespan::Zero();
		bool bHasPixels = true;
		/** How many samples the player delivered, this one included. */
		uint64 Count = 0;
	};

	/**
	 * Added to the media player next to the media texture's sink, to record the samples the player delivers: the last one,
	 * and the last one the media texture does not render because it has no pixels (an image sequence's filled gap). Keeps
	 * no sample.
	 */
	class FDeliveredSamplesSink : public FMediaTextureSampleSink
	{
	public:
		virtual bool Enqueue(const TSharedRef<IMediaTextureSample, ESPMode::ThreadSafe>& InSample) override
		{
			// Same test as the media texture's for a sample it can't display.
			const bool bHasPixels = InSample->GetMediaTextureSampleConverter() || InSample->IsExternalImage() || InSample->GetTexture() || InSample->GetBuffer();
			FScopeLock Lock(&CriticalSection);
			LastDelivered.Time = InSample->GetTime().Time;
			LastDelivered.Duration = InSample->GetDuration();
			LastDelivered.bHasPixels = bHasPixels;
			++LastDelivered.Count;
			if (!bHasPixels)
			{
				LastSampleTime = LastDelivered.Time;
				LastSampleDuration = LastDelivered.Duration;
			}
			return true;
		}

		FDeliveredSample GetLastDelivered() const
		{
			FScopeLock Lock(&CriticalSection);
			return LastDelivered;
		}

		virtual int32 Num() const override
		{
			return 0;
		}

		virtual void RequestFlush() override
		{
			++FlushCount;
		}

		virtual uint32 GetFlushCount() const override
		{
			return FlushCount;
		}

		/** Returns false if no sample without pixels was delivered. */
		bool GetLastSampleWithoutPixels(FTimespan& OutTime, FTimespan& OutDuration) const
		{
			FScopeLock Lock(&CriticalSection);
			OutTime = LastSampleTime;
			OutDuration = LastSampleDuration;
			return LastSampleTime != FTimespan::MinValue();
		}

	private:
		mutable FCriticalSection CriticalSection;
		FDeliveredSample LastDelivered;
		FTimespan LastSampleTime = FTimespan::MinValue();
		FTimespan LastSampleDuration;
		std::atomic<uint32> FlushCount = 0;
	};

	static int32 GStepOnThread = 1;
	static FAutoConsoleVariableRef CVarStepOnThread(
		TEXT("TmvMedia.Transcode.MediaPlayer.StepOnThread"),
		GStepOnThread,
		TEXT("At 1 (default) a media player transcode job runs its player on a media clock and a thread of its own, from ")
		TEXT("opening to the end of the media, and waits there for each frame's decode, so the game thread never does. At 0 ")
		TEXT("the player runs on the engine's media clock and the game thread reads its frames (see ")
		TEXT("TmvMedia.Transcode.MediaPlayer.PumpBudgetMs). Read when a job starts; jobs with a video overlay, and players ")
		TEXT("without V2 playback timing or that can't block on a fetch, always run on the game thread."));

	/** Without a frame for this long, the step thread fails the job: the player's fetch stops blocking for good after MediaUtils.BlockOnFetchTimeout. */
	static constexpr double GStepThreadStallSeconds = 15.0;

	/** How long the step thread waits for a frame asked for again after the player reported its end, as HandlePlaying does. */
	static constexpr double GStepThreadAskAgainSeconds = 2.0;

	/** Runs a function on its own thread until it returns, passing it the stop request. */
	class FFrameStepRunnable : public FRunnable
	{
	public:
		explicit FFrameStepRunnable(TUniqueFunction<void(const std::atomic<bool>&)>&& InBody)
			: Body(MoveTemp(InBody))
		{
		}

		virtual uint32 Run() override
		{
			Body(bStopRequested);
			return 0;
		}

		virtual void Stop() override
		{
			bStopRequested = true;
		}

	private:
		TUniqueFunction<void(const std::atomic<bool>&)> Body;
		std::atomic<bool> bStopRequested = false;
	};

	/** Whether the overlay at InPath is a still, read whole, rather than a video, which gets a player of its own. By extension. */
	bool IsStillOverlay(const FString& InPath)
	{
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
		return ImageWrapperModule.GetImageFormatFromExtension(*InPath) != EImageFormat::Invalid;
	}
}

#define LOCTEXT_NAMESPACE "TmvMediaPlayerFrameProducer"

namespace UE::TmvMedia::Private
{
	/**
	 * A media source for a file. Only some extensions spawn one (mov, mp4, wmv, image sequences); any other file goes to
	 * the players as a file, which they take by the formats they read (mkv and webm for Electra, for one).
	 */
	UMediaSource* MakeFileMediaSource(const FString& InPath, UObject* InOuter)
	{
		UMediaSource* Source = UMediaSource::SpawnMediaSourceForString(InPath, InOuter);
		if (Source == nullptr && FPaths::FileExists(InPath))
		{
			UFileMediaSource* FileMediaSource = NewObject<UFileMediaSource>(InOuter, NAME_None, RF_Transient);
			FileMediaSource->SetFilePath(InPath);
			Source = FileMediaSource;
		}
		if (Source)
		{
			// Electra's D3D12 video decoder, which it does not use by default on Windows, decodes H.264 several times faster
			// than the system decoder, whose ~8 ms per frame otherwise caps a transcode at about 120 frames per second.
			static const FName AllowD3D12VideoDecoder("ElectraAllowD3D12VideoDecoder");
			Source->SetMediaOptionBool(AllowD3D12VideoDecoder, true);
		}
		return Source;
	}

	/** Options for a player a transcode reads frames from, showing them in InMediaTexture. */
	FMediaPlayerOptions MakeTranscodePlayerOptions(const UMediaTexture* InMediaTexture)
	{
		FMediaPlayerOptions Options;
		Options.SetAllAsOptional();

		// Environment_Sequencer vs Environment_Preview:
		// in Environment_Preview, the player will not try to pre-cache as it is not necessary for transcoding.
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::Environment(), MediaPlayerOptionValues::Environment_Preview());

		Options.PlayOnOpen = EMediaPlayerOptionBooleanOverride::Disabled;
		Options.Loop = EMediaPlayerOptionBooleanOverride::Disabled;
		// Let the media start at whichever time it defaults to.
		Options.SeekTimeType = EMediaPlayerOptionSeekTimeType::Ignored;
		// We don't need audio.
		Options.Tracks.Audio = -1;
		// For image media, we avoid filling the global cache which will needlessly hold onto frame data.
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheEnabled(), FVariant(true));
		// Setting a look ahead time to 0 means the minimum of precaching, which should be 2 frames.
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheTimeToLookAhead(), FVariant(0.0f));
		Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ViewMediaTexture(), FVariant(FSoftObjectPath(InMediaTexture).ToString()));
		return Options;
	}
}

/** Timespan logging utility functions. */
namespace UE::TmvMedia
{
	/**
	 * Utility function to convert a timespan to pretty formatted string for logging. 
	 */
	FString ToString(const FTimespan& InTimespan)
	{
		// The selected format displays the fraction as ticks "t" to be consistent with
		// LogMediaAssets (MediaPlayer), LogMediaUtils (PlayerFacade) and sequence media track.
		// LogElectraPlayer is a mix of seconds (playback controls) or ticks (Presentation time stamps).
		return InTimespan.ToString(TEXT("%h:%m:%s.%t"));
	}

	/** Utility function to convert a timespan bound to formatted string for logging. */
	FString ToString(const TRange<FTimespan>::BoundsType& InBounds)
	{
		// Only call GetValue() if the bound is closed.
		if (InBounds.IsClosed())
		{
			return ToString(InBounds.GetValue());
		}
		return TEXT("<open>");
	}
	
	FString GetTimecodeStringFromMediaSource(const UMediaPlayer* InMediaPlayer)
	{
		if (UMediaPlaylist* Playlist = InMediaPlayer->GetPlaylist())
		{
			if (const UMediaSource* MediaSource = Playlist->Get(InMediaPlayer->GetPlaylistIndex()))
			{
				return MediaSource->GetMediaOption(UMediaPlayer::MediaInfoNameStartTimecodeValue.Resolve(), FString());
			}
		}
		return FString();
	}
}

UTmvMediaPlayerFrameProducer::UTmvMediaPlayerFrameProducer()
{
	bHasAsyncQueue = true;
}

// Defined here, where the step thread's types are complete.
UTmvMediaPlayerFrameProducer::UTmvMediaPlayerFrameProducer(FVTableHelper& Helper)
	: Super(Helper)
{
}

UTmvMediaPlayerFrameProducer::~UTmvMediaPlayerFrameProducer() = default;

void UTmvMediaPlayerFrameProducer::BeginDestroy()
{
	// The step thread uses this producer until it's joined. Garbage collection calls this after releasing its lock, so
	// the thread can still take its garbage collection guard and finish its step.
	StopStepThread();

	Super::BeginDestroy();
}

bool UTmvMediaPlayerFrameProducer::Start(UTmvMediaTranscodeJob* InParentJob)
{
	if (!InParentJob)
	{
		UE_LOGF(LogTmvMedia, Error, "UTmvMediaPlayerFrameProducer::Start: InParentJob is null.");
		return false;
	}

	// More frames than the resource can have readbacks pending for would not all be read back.
	RequestedMaxProcessingFrames = FMath::Min(UE::TmvMedia::GetRequestedFramesInFlight(InParentJob->Settings.NumProducerThreads),
		FTmvMediaPlayerFrameProducerResource::MaxPendingReadbacks);

	// Start at a single in-flight frame. The per-frame readback footprint is only known once the
	// first frame renders; TryApplyMemoryAwareConcurrencyLimit then raises this to the memory-aware
	// ceiling. Starting low avoids a burst of full-res readbacks before that ceiling is computed.
	MaxProcessingFrames = 1;
	InParentJob->FramesInFlight = MaxProcessingFrames;
	bConcurrencyLimitApplied = false;

	// Create media source.
	if (InParentJob->Settings.InputSource == ETmvMediaTranscodeInputSource::File)
	{
		MediaSource = UE::TmvMedia::Private::MakeFileMediaSource(InParentJob->Settings.GetAbsoluteInputPath(), this);
		if (MediaSource == nullptr)
		{
			const FText Message = FText::Format(LOCTEXT("FailedToCreateMediaSource", 
				"Failed to create a media source from path \"{0}\""),
				FText::FromString(InParentJob->Settings.GetInputPath()));
			UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
			UE_LOGF(LogTmvMedia, Error, "MediaPlayerFrameProducer::Start: %ls.", *Message.ToString());
			return false;
		}
	}
	else
	{
		MediaSource = InParentJob->Settings.InputMediaSource.LoadSynchronous();
		if (MediaSource == nullptr)
		{
			const FText Message = FText::Format(LOCTEXT("InvalidMediaSourceAsset", 
				"Invalid Media Source Asset: \"{0}\""),
				FText::FromString(InParentJob->Settings.InputMediaSource.ToString()));
			UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
			UE_LOGF(LogTmvMedia, Error, "MediaPlayerFrameProducer::Start: %ls.", *Message.ToString());
			return false;
		}
	}

	// Create player.
	MediaPlayer = NewObject<UMediaPlayer>(this, "MediaPlayer", RF_Transient);
	MediaPlayer->PlayOnOpen = false;
	MediaPlayer->SetLooping(false);

	// A video overlay's player is stepped from the game thread along with the media player (see SyncOverlay).
	const bool bVideoOverlay = InParentJob->Settings.bEnableOverlay
		&& !UE::TmvMedia::Private::IsStillOverlay(InParentJob->Settings.GetAbsoluteOverlayPath());
	bStepsOnThread = UE::TmvMedia::Private::GStepOnThread != 0 && !bVideoOverlay;

	// On the step thread, the player runs on a clock of the job's own: nothing else in the process shares its timebase,
	// and the engine's media clock doesn't tick it on the game thread meanwhile. Set before the media texture is pointed
	// at the player below, as the texture takes the clock its player is on.
	if (bStepsOnThread)
	{
		MediaClockDriver = UE::Media::CreateClock();
		MediaClockTime = FTimespan::Zero();
		ClockSteppedFrameTime = FTimespan::MinValue();
		MediaPlayer->SetMediaClock(MediaClockDriver->GetClock());
	}

	// On the step thread, the player's events are broadcast there; UFUNCTION handlers can't run off the game thread, so
	// HandleMediaPlayerEvent takes them all, for the whole job.
	bHandlesEventsNatively = bStepsOnThread;
	if (bHandlesEventsNatively)
	{
		MediaPlayer->GetPlayerFacade()->SetAreEventsSafeForAnyThread(true);
	}
	else
	{
		// UMediaPlayer::HandlePlayerMediaEvent
		MediaPlayer->OnMediaClosed.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaClosed);
		MediaPlayer->OnMediaOpened.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaOpened);
		MediaPlayer->OnMediaOpenFailed.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaOpenFailed);
		MediaPlayer->OnEndReached.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaEndReached);
		MediaPlayer->OnPlaybackResumed.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaResumed);
		MediaPlayer->OnPlaybackSuspended.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaSuspended);
		MediaPlayer->OnSeekCompleted.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaSeekCompleted);
		MediaPlayer->OnTracksChanged.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaTrackChanged);
		MediaPlayer->OnBufferingStart.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaBuffering);
		MediaPlayer->OnBufferingCompleted.AddDynamic(this, &UTmvMediaPlayerFrameProducer::OnMediaBufferingCompleted);
	}

	// Low-level event multicast used to seek-on-open early enough that the seek lands before any
	// first-frame sample is auto-emitted. Mirrors FMovieSceneMediaData::HandleMediaPlayerEvent.
	MediaPlayer->OnMediaEvent().AddUObject(this, &UTmvMediaPlayerFrameProducer::HandleMediaPlayerEvent);

	// Create texture.
	MediaTexture = NewObject<UTmvMediaTranscodeMediaTexture>(this, "MediaTexture", RF_Transient);
	MediaTexture->SetMediaPlayer(MediaPlayer);
	DeliveredSamplesSink = MakeShared<UE::TmvMedia::Private::FDeliveredSamplesSink, ESPMode::ThreadSafe>();
	MediaPlayer->GetPlayerFacade()->AddVideoSampleSink(DeliveredSamplesSink.ToSharedRef());
	// Have the media texture generate the mipmaps (if possible). A transform makes its own from the full-size frame when
	// it scales down (see FTmvMediaPlayerFrameProducerResource): the media texture's mips shift the levels of some
	// decoders' output (AV1, VP9).
	MediaTexture->EnableGenMips = InParentJob->Settings.bEnableMipMapping && !InParentJob->Settings.bEnableTransform;
	MediaTexture->UpdateResource();

	ProducerResource = MakeShared<FTmvMediaPlayerFrameProducerResource>(InParentJob, MediaTexture);

	// Note: using a weak ptr to the resource in case it gets cancelled before the render command runs.
	// The frame rate override is known now: frames rendered before the player reports its rate are output at it too.
	ENQUEUE_RENDER_COMMAND(InitProducerResource)([ProducerResourceWeak = ProducerResource.ToWeakPtr(),
		OutputFrameRate = InParentJob->Settings.GetFrameRateOverride().Get(FFrameRate(0, 0))](FRHICommandListImmediate& InRHICmdList)
	{
		if (TSharedPtr<FTmvMediaPlayerFrameProducerResource> ProducerResource = ProducerResourceWeak.Pin())
		{
			ProducerResource->InitRHI(InRHICmdList);
			ProducerResource->SetMediaFrameRate_RenderThread(FFrameRate(0, 0), OutputFrameRate);
		}
	});

	// Start playing.
	JobSettings = InParentJob->Settings;
	MediaStartTime = CurrentTime = MediaFrameDuration = FTimespan::Zero();
	MediaPlaybackRange = TRange<FTimespan>::Empty();
	MediaFrameRate = FFrameRate(0, 0);
	FrameRateOverride = InParentJob->Settings.GetFrameRateOverride();
	PreviousRenderedSampleTime = FTimespan::MinValue();
	HeldFrameSampleTime = FTimespan::MinValue();
	bCanPumpFrames = false;
	bPumpFrames = false;
	bMediaEndReached = false;
	bAskedAgainAfterEnd = false;
	AskedAgainAfterSampleTime = FTimespan::MinValue();
	FailureReason = FText::GetEmpty();
	LastMovedSampleTime = FTimespan::MinValue();
	PumpedSampleTimesInFlight.Reset();
	StepStats = FStepStats();

	bOverlayReady = true;
	bOverlayVisible = true;
	if (JobSettings.bEnableOverlay && !StartOverlay(InParentJob))
	{
		Close(InParentJob);
		return false;
	}

	CurrentState = EState::Opening;
	WatchdogTimeRemaining = 10.0f;	// We will wait up to 10 seconds for the video to open.

	// The first frame is drawn with a video overlay's first frame over it, so the media player opens once that is there.
	if (bOverlayReady && !OpenMediaPlayer())
	{
		Close(InParentJob);
		return false;
	}

	if (bStepsOnThread)
	{
		TryStartStepThread(InParentJob);
	}

	return Super::Start(InParentJob);
}

void UTmvMediaPlayerFrameProducer::RequestStop(UTmvMediaTranscodeJob* InParentJob)
{
	StopStepThread();
	if (StoppingResource)
	{
		TryFinishStopping(InParentJob);
		return;
	}

	if (ProducerResource)
	{
		// Render commands queued before the stop can still capture a frame, and frames read back are being converted and
		// encoded on worker threads, with the job: the stage stops once both are done. Frames still on the GPU are dropped,
		// after the resource stops capturing.
		StoppingResource = ProducerResource;
		Close(InParentJob);
		ENQUEUE_RENDER_COMMAND(TmvMediaCancelPendingReadbacks)([Resource = StoppingResource](FRHICommandListImmediate& InRHICmdList)
		{
			Resource->CancelPendingReadbacks_RenderThread();
		});
		StoppingFence.BeginFence();
		SetStageStatus(ETmvMediaTranscodeStageStatus::Stopping, InParentJob);
		return;
	}

	Super::RequestStop(InParentJob);
	Close(InParentJob);
}

bool UTmvMediaPlayerFrameProducer::TryFinishStopping(UTmvMediaTranscodeJob* InParentJob)
{
	if (StoppingResource && (!StoppingFence.IsFenceComplete() || StoppingResource->GetSubmittedCount() > 0))
	{
		return false;
	}
	StoppingResource.Reset();
	Super::RequestStop(InParentJob);
	return true;
}

void UTmvMediaPlayerFrameProducer::Tick(UTmvMediaTranscodeJob* InParentJob, const FTmvMediaTranscodeJobTime& InTime)
{
	using namespace UE::TmvMedia;

	if (!InParentJob)
	{
		UE_LOGF(LogTmvMedia, Error, "UTmvMediaPlayerFrameProducer::Tick: InParentJob is null. Stopping Stage.");
		RequestStop(InParentJob);
		return;
	}

	if (StoppingResource)
	{
		TryFinishStopping(InParentJob);
		return;
	}

	if (!MediaPlayer || !MediaTexture || !MediaSource)
	{
		// Should technically be closed or errored.
		ensure(CurrentState == EState::Closed || CurrentState == EState::Errored);
		ensure(GetStageStatus() == ETmvMediaTranscodeStageStatus::Stopped);
		return;
	}

	// Keep the delta time in check. We typically create a thumbnail after having selected a new source
	// and if that brought up the system file selector box the time spent in the file selector is included
	// in the delta time.
	float DeltaTime = FMath::Min(InTime.DeltaTime, 0.1f);

	// The step thread stopped stepping on its own: the state machine is this thread's again.
	if (StepThread && bStepThreadFinished)
	{
		StopStepThread();
		if (!bStepsOnThread)
		{
			HandBackToGameThread();
		}
		else if (CurrentState == EState::MediaCompleted)
		{
			// Every render the step thread enqueued is before this fence.
			MediaCompletedFence.BeginFence();
		}
	}

	// Note: using a weak ptr to the resource in case it gets canceled before the render command runs.
	ENQUEUE_RENDER_COMMAND(ProcessPendingReadbackRequests)([ProducerResourceWeak = ProducerResource.ToWeakPtr(), InTime](FRHICommandListImmediate& InRHICmdList)
	{
		if (const TSharedPtr<FTmvMediaPlayerFrameProducerResource> ProducerResource = ProducerResourceWeak.Pin())
		{
			ProducerResource->ProcessPendingReadbackRequests(InRHICmdList, InTime);
		}
	});

	if (StepThread)
	{
		// The step thread owns the player until the media completes. A memory refusal still fails the job from here.
		TryFailOnInsufficientMemory(InParentJob);
		return;
	}

	switch(CurrentState)
	{
	case EState::Closed:
	case EState::Errored:
		{
			break;
		}
	case EState::Opening:
		{
			if (!bOverlayReady && TryReadyOverlay(InParentJob) && !OpenMediaPlayer())
			{
				CurrentState = EState::Failed;
				break;
			}

			if (bStepsOnThread && TryStartStepThread(InParentJob))
			{
				break;
			}

			// Make sure this doesn't drag on forever.
			if ((WatchdogTimeRemaining -= DeltaTime) < 0.0f)
			{
				UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Timed out waiting for media to open.");
				CurrentState = EState::TimedOut;
			}
			break;
		}
	case EState::Open:
		{
			// Make sure this doesn't drag on forever.
			if ((WatchdogTimeRemaining -= DeltaTime) < 0.0f)
			{
				UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Timed out waiting for media to start rendering.");
				CurrentState = EState::TimedOut;
				return;
			}

			TryUpdateMediaInfo();
			if (CurrentState != EState::Open)
			{
				// The media info showed the job can't read the media: playing it would hide that.
				break;
			}

			// Wait for the first frame to be rendered (while player is paused).
			// WARNING: This may not happen for all players. Some players don't produce frames until SetRate(1).
			// This method has been tested with Electra and ImgMedia players.
			if (ProducerResource)
			{
				const FTimespan RenderedFrameTime = ProducerResource->GetLastRenderedSampleTime();

				if (RenderedFrameTime != FTimespan::MinValue())
				{
					if (!StartPlayingFromFirstFrame(RenderedFrameTime))
					{
						return;
					}

					if (MediaPlayer->IsPreparing())
					{
						CurrentState = EState::Preparing;
					}
					else
					{
						CurrentState = EState::Playing;
					}
					WatchdogTimeRemaining = 5.0f;
				}
			}
			else
			{
				UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Render resource not available.");
				CurrentState = EState::Failed;
			}
			break;
		}
	case EState::Preparing:
		{
			if (MediaPlayer->IsPreparing())
			{
				if ((WatchdogTimeRemaining -= DeltaTime) < 0.0f)
				{
					UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Timed out waiting for media to prepare.");
					CurrentState = EState::TimedOut;
					return;
				}
			}
			else
			{
				CurrentState = EState::Playing;
				WatchdogTimeRemaining = 5.0f;	// Reset watchdog.
				HandlePlaying(InParentJob, InTime, DeltaTime);
			}
			break;
		}
	case EState::Playing:
		{
			HandlePlaying(InParentJob, InTime, DeltaTime);
			break;
		}
	case EState::MediaCompleted:

		// Poll the refusal here as well as in HandlePlaying. A refusal latched after the producer left
		// Playing would otherwise be reported nowhere: this branch completes once SubmittedCount reaches
		// zero, and a refused frame never incremented it. The short-output guard below would not catch
		// it either, because the refused frame still advanced LastRenderedSampleTime before being
		// dropped, so the frame counts look complete.
		//
		// Not reachable today - the footprint the refusal is gated on only changes on the first frame,
		// long before this state. Kept unconditional so the guarantee does not rest on that invariant.
		if (TryFailOnInsufficientMemory(InParentJob))
		{
			return;
		}

		// As for a full pipeline while playing: a frame being converted and encoded is progress, however long a large frame
		// takes, so the watchdog only runs while none is.
		if (ProducerResource && ProducerResource->GetProcessingCount() > 0)
		{
			WatchdogTimeRemaining = 10.0f;
		}

		if ((WatchdogTimeRemaining -= DeltaTime) < 0.0f)
		{
			UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Timed out waiting for media to finish encoding.");
			CurrentState = EState::TimedOut;
		}

		if (ProducerResource)
		{
			// The count is read after the fence: once that has passed, it includes every frame the pump sent.
			const bool bRenderedPumpedFrames = MediaCompletedFence.IsFenceComplete();
			const int32 CurrentSubmittedCount = ProducerResource->GetSubmittedCount();
			
			int32 RenderedFrameIndex = 0;
			int32 TotalFrames = 0;
			const FTimespan RenderedSampleTime = ProducerResource->GetLastRenderedSampleTime();
			if (RenderedSampleTime != FTimespan::MinValue())
			{
				const FTimespan RelativeTime = RenderedSampleTime - MediaStartTime;
				const FFrameRate FrameRate = TimeUtils::GetOrComputeFrameRate(MediaFrameRate, ProducerResource->GetLastRenderedSampleDuration());
				if (FrameRate.IsValid() && !MediaPlaybackRange.IsEmpty())
				{
					RenderedFrameIndex = TimeUtils::RoundToFrameIndex(FrameRate, RelativeTime.GetTotalSeconds());
					const FTimespan SequenceDuration = MediaPlaybackRange.Size<FTimespan>();
					TotalFrames = TimeUtils::RoundToFrameIndex(FrameRate, SequenceDuration.GetTotalSeconds());
				}
			}

			if (CurrentSubmittedCount != LastSubmittedCount)
			{
				LastSubmittedCount = CurrentSubmittedCount;

				// Keep updating the stats
				UTmvMediaTranscodeJob::SafeUpdateProgress(InParentJob, FMath::Min(RenderedFrameIndex + 1, TotalFrames), TotalFrames);

				// Reset watchdog. Waiting for encoding (slow).
				WatchdogTimeRemaining = 10.0f;
			}

			// Wait for final captures to process.
			ensure(CurrentSubmittedCount >= 0);
			if (CurrentSubmittedCount == 0 && bRenderedPumpedFrames)
			{
				int32 FramesProduced = RenderedFrameIndex + 1;
				
				if ((TotalFrames > 0) && (FramesProduced < TotalFrames))
				{
					UE_LOGF(LogTmvMedia, Warning,
						"Transcode Frame Producer: Completed SHORT. FramesProduced=%d TotalFrames=%d LastRendered=%ls.",
						FramesProduced, TotalFrames, *ToString(RenderedSampleTime));
				}
				else
				{
					UE_LOGF(LogTmvMedia, Verbose,
						"Transcode Frame Producer: Completed. FramesProduced=%d TotalFrames=%d LastRendered=%ls.",
						FramesProduced, TotalFrames, *ToString(RenderedSampleTime));
				}

				RequestStop(InParentJob);
			}
		}
		else
		{
			UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Render resource not available.");
			CurrentState = EState::Failed;
		}
		break;
	case EState::TimedOut:
	case EState::NotSupported:
	case EState::Failed:
		{
			if (InParentJob->IsRunning() && !InParentJob->bIsError)
			{
				UTmvMediaTranscodeJob::SafeReportError(InParentJob,
					!FailureReason.IsEmpty() ? FailureReason
					: CurrentState == EState::TimedOut ? LOCTEXT("ReaderTimedOut", "The frame producer timed out")
					: CurrentState == EState::NotSupported ? LOCTEXT("ReaderNotSupported", "The media player does not support this source")
					: LOCTEXT("ReaderFailed", "The media player failed to read the source"));
			}

			// Opening failed. No point in doing anything, so close everything.
			CurrentState = EState::Errored;
			RequestStop(InParentJob);
			return;
		}
	}
}

bool UTmvMediaPlayerFrameProducer::TryFailOnInsufficientMemory(UTmvMediaTranscodeJob* InParentJob)
{
	// Report the budget the render thread refused on, not a fresh measurement: memory moves between the
	// two threads, and quoting different numbers in the two messages for one refusal reads like an
	// inconsistency in the log.
	UE::TmvMedia::FFrameMemoryBudget Budget;
	if (!ProducerResource.IsValid() || !ProducerResource->TryGetRefusedFrameBudget(Budget))
	{
		return false;
	}

	const FText Message = FText::Format(
		LOCTEXT("InsufficientMemoryForFrame",
			"Not enough memory to transcode a single frame: one frame needs ~{0} MB, but only ~{1} MB of "
			"the ~{2} MB available can be budgeted for transcoding. Lower the source resolution, close "
			"other GPU applications, or transcode on a machine with more memory."),
		FText::AsNumber(Budget.BytesPerFrame >> 20),
		FText::AsNumber(Budget.BudgetedBytes >> 20),
		FText::AsNumber(Budget.Available >> 20));
	UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);

	// The user-facing message stays in round numbers; the pool breakdown that says which one ran out
	// only matters when investigating, so it rides on the log line.
	UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: %ls (%ls, fraction %.2f)",
		*Message.ToString(), *UE::TmvMedia::DescribeBudgetPools(Budget), Budget.Fraction);
	CurrentState = EState::Failed;
	return true;
}

void UTmvMediaPlayerFrameProducer::TryApplyMemoryAwareConcurrencyLimit(UTmvMediaTranscodeJob* InParentJob)
{
	if (!ProducerResource.IsValid())
	{
		return;
	}

	// The job's frame count can become known after the limit is settled: its frame rate can come from the first sample.
	if (bConcurrencyLimitApplied)
	{
		InParentJob->FramesInFlight = GetFramesInFlight(InParentJob);
		return;
	}

	if (!UE::TmvMedia::IsMemoryAwareConcurrencyEnabled())
	{
		MaxProcessingFrames = RequestedMaxProcessingFrames;	// Legacy fixed cap.
		InParentJob->FramesInFlight = GetFramesInFlight(InParentJob);
		bConcurrencyLimitApplied = true;
		return;
	}

	const uint64 StagingBytesPerFrame = ProducerResource->GetEstimatedFrameStagingBytes();
	if (StagingBytesPerFrame == 0)
	{
		return;	// Footprint not known until the first frame renders; stay at 1 for now.
	}

	// Settled once, at the first frame, while the job is still close to idle - deliberately not
	// re-measured on a timer. Free memory stops being an independent signal the moment frames are in
	// flight, because the frames this ceiling authorised are subtracted from it: a later reading sees
	// the job's own footprint and reads it back as pressure. A periodic review was tried and reverted;
	// it settled at fraction/(1+fraction) of memory rather than the configured fraction - 38% instead
	// of 60% - and shrank the ceiling on every pass. Anything that re-measures later must add the
	// in-flight cost back before comparing.
	const UE::TmvMedia::FFrameMemoryBudget Budget = UE::TmvMedia::ComputeReadbackFrameBudget(StagingBytesPerFrame);

	MaxProcessingFrames = UE::TmvMedia::ClampConcurrencyToBudget(
		Budget, RequestedMaxProcessingFrames, TEXT("Transcode Frame Producer"));
	InParentJob->FramesInFlight = GetFramesInFlight(InParentJob);
	bConcurrencyLimitApplied = true;
}

int32 UTmvMediaPlayerFrameProducer::GetFramesInFlight(const UTmvMediaTranscodeJob* InParentJob) const
{
	using namespace UE::TmvMedia;
	const FTimespan SampleDuration = ProducerResource ? ProducerResource->GetLastRenderedSampleDuration() : FTimespan::Zero();
	const FFrameRate FrameRate = TimeUtils::GetOrComputeFrameRate(MediaFrameRate, SampleDuration);
	if (!FrameRate.IsValid() || MediaPlaybackRange.IsEmpty())
	{
		return MaxProcessingFrames;
	}

	// Frames starting in the range: a partial frame at its end counts, a duration a hair over whole frames doesn't.
	const double RangeSeconds = MediaPlaybackRange.Size<FTimespan>().GetTotalSeconds();
	int32 NumFrames = FMath::CeilToInt32(FrameRate.AsFrameTime(RangeSeconds).AsDecimal() - 0.01);

	// An output frame rate below the source's drops the frames in between, which are never encoded: the output has as
	// many frames as GetOutputFrameRange gives the range.
	const FTmvMediaTranscodeJobSettings& Settings = InParentJob->Settings;
	if (Settings.bEnableOutputFrameRate && Settings.OutputFrameRate.IsValid())
	{
		NumFrames = FMath::Min(NumFrames, FMath::Max(1, FMath::RoundToInt32(RangeSeconds * Settings.OutputFrameRate.AsDecimal())));
	}
	return NumFrames > 0 ? FMath::Min(MaxProcessingFrames, NumFrames) : MaxProcessingFrames;
}

void UTmvMediaPlayerFrameProducer::HandlePlaying(UTmvMediaTranscodeJob* InParentJob, const FTmvMediaTranscodeJobTime& InTime, float InDeltaTime)
{
	using namespace UE::TmvMedia;
	
	if (!ProducerResource)
	{
		UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Render resource not available.");
		CurrentState = EState::Failed;
		return; // error, not started.
	}

	if (TryFailOnInsufficientMemory(InParentJob))
	{
		return;
	}

	// Now that frames are rendering, the per-frame readback footprint is (or soon will be) known;
	// raise the in-flight ceiling from its conservative start to what memory can hold.
	TryApplyMemoryAwareConcurrencyLimit(InParentJob);

	// Get which frame the player is on.
	const FTimespan RenderedSampleTime = ProducerResource->GetLastRenderedSampleTime();

	// Past its end the player delivers nothing more; once what it delivered is rendered, there is no next frame to wait for.
	const UE::TmvMedia::Private::FDeliveredSample LastDelivered = DeliveredSamplesSink->GetLastDelivered();
	if (bMediaEndReached && RenderedSampleTime != FTimespan::MinValue() && RenderedSampleTime >= LastDelivered.Time)
	{
		// The player plays on its own clock between the frames a job reads, so a job reading one frame per tick can see it
		// reach its end before it delivered its last frame. While a whole frame still fits before the end of the playback
		// range, the frame after the last one delivered is asked for again with a seek, once: a frame still missing then is
		// not there (a longer sound track sets the range). Nothing blocks on it, as a fetch blocked on a frame past the last
		// one waits for the facade's timeout.
		const FTimespan FrameDuration = LastDelivered.Duration > FTimespan::Zero() ? LastDelivered.Duration : MediaFrameDuration;
		const FTimespan NextFrame = LastDelivered.Time + FrameDuration;
		const FTimespan Tolerance = FMath::Max(FrameDuration * 0.1, FTimespan(2));
		if (!bAskedAgainAfterEnd && FrameDuration > FTimespan::Zero() && !MediaPlaybackRange.IsEmpty()
			&& NextFrame + FrameDuration <= MediaPlaybackRange.GetUpperBoundValue() + Tolerance && MediaPlayer->SupportsSeeking())
		{
			bAskedAgainAfterEnd = true;
			MediaPlayer->SetBlockOnTimeRange(TRange<FTimespan>::Empty());
			if (MediaPlayer->Seek(NextFrame))
			{
				UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: the player ended at %ls, a frame short of the playback range end %ls: asking again for the frame at %ls.",
					*ToString(LastDelivered.Time), *ToString(MediaPlaybackRange.GetUpperBoundValue()), *ToString(NextFrame));
				AskedAgainAfterSampleTime = LastDelivered.Time;
				AskedAgainTimeRemaining = 2.0f;
				bMediaEndReached = false;
				WatchdogTimeRemaining = 5.0f;
				MediaPlayer->Play();
				return;
			}
		}

		UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: Media ended at %ls, before the playback range [%ls, %ls].",
			*ToString(RenderedSampleTime), *ToString(MediaPlaybackRange.GetLowerBound()), *ToString(MediaPlaybackRange.GetUpperBound()));
		CompleteMedia();
		return;
	}

	// Until the frame asked for again arrives, or the player ends again, nothing moves on: moving on would block on that frame,
	// which may not be there. The media clock's tick delivers it at once when it is there; past the last frame the player
	// can instead play a long sound track out, which is not waited for.
	if (bAskedAgainAfterEnd && LastDelivered.Time <= AskedAgainAfterSampleTime)
	{
		if ((AskedAgainTimeRemaining -= InDeltaTime) <= 0.0f)
		{
			UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: no frame came after %ls: the media ends there.", *ToString(AskedAgainAfterSampleTime));
			CompleteMedia();
		}
		return;
	}

	if ((WatchdogTimeRemaining -= InDeltaTime) < 0.0f)
	{
		UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Timed out waiting for media to render the next frame.");
		CurrentState = EState::TimedOut;
		return;
	}

	if (RenderedSampleTime == FTimespan::MinValue())
	{
		return;	// not rendered yet.
	}

	TryCaptureHeldFrame(RenderedSampleTime);

	// Detect when new frames are rendered.
	if (RenderedSampleTime != PreviousRenderedSampleTime)
	{
		WatchdogTimeRemaining = 5.0f;	// Reset watchdog for next frame.
	}

	PreviousRenderedSampleTime = RenderedSampleTime;

	if (MediaFrameDuration == FTimespan::Zero())
	{
		// Try to update one last time.
		TryUpdateFrameDuration();

		// We need a valid frame duration for transcoding to work properly.
		if (MediaFrameDuration == FTimespan::Zero())
		{
			UE_LOGF(LogTmvMedia, Error, "Unable to get a valid frame duration for \"%ls\". Transcoding will fail.", *MediaSource->GetUrl());
			UE_LOGF(LogTmvMedia, Error, "This is likely a variable frame rate media and is not supported.");
			CurrentState = EState::NotSupported;
			return;
		}
	}

	// We need to guard in case the provided frame duration is zero, getting the job stuck.
	const FTimespan RenderedSampleDuration = ProducerResource->GetLastRenderedSampleDuration();
	const FTimespan FrameDuration = (RenderedSampleDuration > FTimespan::Zero()) ? RenderedSampleDuration : MediaFrameDuration;

	if (FrameDuration <= FTimespan::Zero())
	{
		UE_LOGF(LogTmvMedia, Error,
			"Transcode Frame Producer: Can't safely block/advance player without a frame duration: %ls (player) vs %ls (sample).",
			*ToString(MediaFrameDuration), *ToString(RenderedSampleDuration));
		CurrentState = EState::Failed;
		return;
	}
	
	const FTimespan EndRenderedSampleTime = RenderedSampleTime + FrameDuration;

	// Until the player can block on a fetch (it may still be buffering), frames come one per tick below; then the pump runs to the end.
	if (bCanPumpFrames && !bPumpFrames)
	{
		const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> Player = MediaPlayer->GetPlayerFacade()->GetPlayer();
		bPumpFrames = Player.IsValid() && Player->GetControls().CanControl(EMediaControl::BlockOnFetch);
	}

	if (bPumpFrames)
	{
		PumpFrames(InParentJob, InTime);
		return;
	}

	// Render time caught up with play time?
	if (EndRenderedSampleTime >= CurrentTime)
	{
		// Throttle the number of frames we send to avoid flooding encoding.
		if (ProducerResource->GetSubmittedCount() < MaxProcessingFrames)
		{
			MoveToNextFrame(InParentJob, RenderedSampleTime, FrameDuration);
		}
		else
		{
			// Since the encoder can be very slow, we want to reset the producer's watchdog while
			// we wait, otherwise this could lead to timeouts because of the encoder.
			WatchdogTimeRemaining = 5.0f;

			UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: WAITING  Player Time: %ls Rendered Time: %ls Playback Range: [%ls, %ls]",
				*ToString(CurrentTime),
				*ToString(RenderedSampleTime),
				*ToString(MediaPlaybackRange.GetLowerBound()),
				*ToString(MediaPlaybackRange.GetUpperBound()));
		}
	}
}

void UTmvMediaPlayerFrameProducer::PumpFrames(UTmvMediaTranscodeJob* InParentJob, const FTmvMediaTranscodeJobTime& InTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UTmvMediaPlayerFrameProducer::PumpFrames);

	const TSharedRef<FMediaPlayerFacade, ESPMode::ThreadSafe> Facade = MediaPlayer->GetPlayerFacade();
	const double Deadline = FPlatformTime::Seconds() + GTmvTranscodeMediaPlayerPumpBudgetMs / 1000.0;

	const FTimespan LastRenderedSampleTime = ProducerResource->GetLastRenderedSampleTime();
	PumpedSampleTimesInFlight.RemoveAll([LastRenderedSampleTime](const FTimespan& InSampleTime) { return InSampleTime <= LastRenderedSampleTime; });

	// A full pipeline waits on the encoder, which can be slow; the player is not stalled.
	if (ProducerResource->GetSubmittedCount() + PumpedSampleTimesInFlight.Num() >= MaxProcessingFrames)
	{
		WatchdogTimeRemaining = 5.0f;
	}

	// At least one frame a tick: the budget is read every tick while the pump stays on, and a budget of 0 reads one frame per
	// tick, as the media clock does.
	bool bFirstFrame = true;
	while (CurrentState == EState::Playing && (bFirstFrame || FPlatformTime::Seconds() < Deadline)
		&& ProducerResource->GetSubmittedCount() + PumpedSampleTimesInFlight.Num() < MaxProcessingFrames)
	{
		bFirstFrame = false;
		// The media clock's tick may have fetched the block range's frame already; if not, fetch it, which waits for the
		// player to deliver it.
		UE::TmvMedia::Private::FDeliveredSample Delivered = DeliveredSamplesSink->GetLastDelivered();
		if (Delivered.Time <= LastMovedSampleTime)
		{
			Facade->TickInput(FTimespan::Zero(), FTimespan::MinValue());
			Delivered = DeliveredSamplesSink->GetLastDelivered();
			if (Delivered.Time <= LastMovedSampleTime)
			{
				break;
			}
		}
		WatchdogTimeRemaining = 5.0f;

		if (Delivered.bHasPixels)
		{
			// The media texture's queue holds the sample just delivered, which it renders now rather than on the media
			// clock's render tick.
			MediaTexture->RenderDeliveredSample();
		}
		else
		{
			// The media texture still shows the previous frame, which stands for this one.
			HeldFrameSampleTime = Delivered.Time;
			ENQUEUE_RENDER_COMMAND(TmvMediaCaptureHeldFrame)([Resource = ProducerResource, Delivered](FRHICommandListImmediate&)
			{
				Resource->CaptureHeldFrame_RenderThread(Delivered.Time, Delivered.Duration);
			});
		}
		PumpedSampleTimesInFlight.Add(Delivered.Time);

		// A player recycles a decoded frame only once the GPU work that used it is done, which the engine otherwise submits
		// at the end of the frame. A player with a small frame pool (Protron for ProRes, DNx, HAP; Electra for AV1) would
		// run out within the tick, and the next fetch would wait until the facade gives up blocking.
		ENQUEUE_RENDER_COMMAND(TmvMediaPumpFlush)([](FRHICommandListImmediate& InRHICmdList)
		{
			InRHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThreadFlushResources, ERHISubmitFlags::SubmitToGPU);
		});

		const FTimespan FrameDuration = Delivered.Duration > FTimespan::Zero() ? Delivered.Duration : MediaFrameDuration;
		if (!MoveToNextFrame(InParentJob, Delivered.Time, FrameDuration))
		{
			break;
		}
	}

	// The readbacks of the frames rendered so far can complete before the next tick polls them.
	ENQUEUE_RENDER_COMMAND(ProcessPendingReadbackRequests)([ProducerResourceWeak = ProducerResource.ToWeakPtr(), InTime](FRHICommandListImmediate& InRHICmdList)
	{
		if (const TSharedPtr<FTmvMediaPlayerFrameProducerResource> Resource = ProducerResourceWeak.Pin())
		{
			Resource->ProcessPendingReadbackRequests(InRHICmdList, InTime);
		}
	});
}

bool UTmvMediaPlayerFrameProducer::MoveToNextFrame(UTmvMediaTranscodeJob* InParentJob, const FTimespan& InSampleTime, const FTimespan& InFrameDuration)
{
	using namespace UE::TmvMedia;

	const FFrameRate FrameRate = TimeUtils::GetOrComputeFrameRate(MediaFrameRate, InFrameDuration);
	int32 FrameIndex = 0;
	int32 TotalFrames = 0;
	if (FrameRate.IsValid())
	{
		FrameIndex = TimeUtils::RoundToFrameIndex(FrameRate, (InSampleTime - MediaStartTime).GetTotalSeconds());
		if (!MediaPlaybackRange.IsEmpty())
		{
			TotalFrames = TimeUtils::RoundToFrameIndex(FrameRate, MediaPlaybackRange.Size<FTimespan>().GetTotalSeconds());
		}
	}
	UTmvMediaTranscodeJob::SafeUpdateProgress(InParentJob, FMath::Min(FrameIndex + 1, TotalFrames), TotalFrames);

	// Move to the next frame in the sequence.
	LastMovedSampleTime = InSampleTime;
	CurrentTime = InSampleTime + InFrameDuration;

	UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: Moving to next frame: Time:%ls (Index: %d) Duration:%ls",
		*ToString(InSampleTime), FrameIndex, *ToString(InFrameDuration));

	if (MediaPlaybackRange.IsEmpty())
	{
		return true;	// The end is the player's end-reached event.
	}

	// For detecting the last frame, it is possible there are small imprecision on the upper bound
	// of the range or the frame's duration. Those values may be rounded down or up by 1 tick depending on players or
	// containers. We will give a tolerance of a small fraction of a frame to the detection of the last frame to compensate.
	const FTimespan UpperBoundTolerance = FMath::Max(InFrameDuration * 0.1, FTimespan(2));
	if (CurrentTime < MediaPlaybackRange.GetUpperBoundValue() - UpperBoundTolerance)
	{
		MediaPlayer->SetBlockOnTimeRange(TRange<FTimespan>(CurrentTime + FTimespan(1), CurrentTime + InFrameDuration));
		SyncOverlay(CurrentTime - MediaStartTime);
		return true;
	}

	// CurrentTime here is the *next* frame's expected start time; the player should already have produced frame
	// FrameIndex but the final one may still be in flight.
	const int32 LastSubmittedSoFar = ProducerResource->GetSubmittedCount();
	if ((FrameIndex + 1) < TotalFrames)
	{
		UE_LOGF(LogTmvMedia, Warning,
			"Transcode Frame Producer: Media completed but only %d/%d frames read. NextTime=%ls Range=[%ls, %ls] Tolerance=%ls Last=%ls Submitted=%d.",
			FrameIndex + 1, TotalFrames,
			*ToString(CurrentTime),
			*ToString(MediaPlaybackRange.GetLowerBound()), *ToString(MediaPlaybackRange.GetUpperBound()),
			*ToString(UpperBoundTolerance),
			*ToString(InSampleTime),
			LastSubmittedSoFar);
	}
	else
	{
		UE_LOGF(LogTmvMedia, Verbose,
			"Transcode Frame Producer: Media completed: NextTime=%ls Range=[%ls, %ls] Tolerance=%ls Last=%ls Frame=%d/%d Submitted=%d.",
			*ToString(CurrentTime),
			*ToString(MediaPlaybackRange.GetLowerBound()), *ToString(MediaPlaybackRange.GetUpperBound()),
			*ToString(UpperBoundTolerance),
			*ToString(InSampleTime),
			FrameIndex + 1, TotalFrames,
			LastSubmittedSoFar);
	}

	CompleteMedia();
	return false;
}

void UTmvMediaPlayerFrameProducer::CompleteMedia()
{
	// Frame production is completed on the player side, need to wait for the rest of the stages to finish.
	CurrentState = EState::MediaCompleted;
	WatchdogTimeRemaining = 10.0f;
	LastSubmittedCount = ProducerResource ? ProducerResource->GetSubmittedCount() : 0;
	if (IsInGameThread())
	{
		// On the step thread, the game thread begins it once it has joined the thread (see Tick).
		MediaCompletedFence.BeginFence();
	}
	// removing the block on range ensures the player can complete without blocking.
	MediaPlayer->SetBlockOnTimeRange(TRange<FTimespan>::Empty());
}

bool UTmvMediaPlayerFrameProducer::StartPlayingFromFirstFrame(const FTimespan& InRenderedFrameTime)
{
	using namespace UE::TmvMedia;

	// Consider the first rendered frame to be the start of the video.
	MediaStartTime = CurrentTime = InRenderedFrameTime;
	UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: Received First Frame %ls", *ToString(MediaStartTime));

	const FTimespan RenderedFrameDuration = ProducerResource->GetLastRenderedSampleDuration();

	// Validation logging. Doesn't mean things won't work, but might need investigating.
	if (MediaFrameDuration != FTimespan::Zero() && MediaFrameDuration != RenderedFrameDuration)
	{
		UE_LOGF(LogTmvMedia, Warning,
			"Transcode Frame Producer: Frame duration mismatch: %ls (player) vs %ls (sample).",
			*ToString(MediaFrameDuration), *ToString(RenderedFrameDuration));
	}

	// We need to guard in case the provided frame duration is zero, getting the job stuck.
	const FTimespan FrameDuration = (RenderedFrameDuration > FTimespan::Zero()) ? RenderedFrameDuration : MediaFrameDuration;

	if (FrameDuration <= FTimespan::Zero())
	{
		UE_LOGF(LogTmvMedia, Error,
			"Transcode Frame Producer: Can't safely block/advance player without a frame duration: %ls (player) vs %ls (sample).",
			*ToString(MediaFrameDuration), *ToString(RenderedFrameDuration));
		CurrentState = EState::Failed;
		return false;
	}

	// The first frame came through the media clock's tick; on the game thread, the pump can take over from the next one.
	const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> Player = MediaPlayer->GetPlayerFacade()->GetPlayer();
	bCanPumpFrames = GTmvTranscodeMediaPlayerPumpBudgetMs > 0.0f && Player.IsValid()
		&& Player->GetPlayerFeatureFlag(IMediaPlayer::EFeatureFlag::UsePlaybackTimingV2);
	LastMovedSampleTime = InRenderedFrameTime;

	// Since we already rendered the first frame, we want to block on the next one.
	CurrentTime += FrameDuration;
	UE_LOGF(LogTmvMedia, Verbose,
		"Transcode Frame Producer: Initial SetBlockOnTimeRange [%ls, %ls) (target frame after first).",
		*ToString(CurrentTime), *ToString(CurrentTime + FrameDuration));
	MediaPlayer->SetBlockOnTimeRange(TRange<FTimespan>(CurrentTime, CurrentTime + FrameDuration));
	SyncOverlay(CurrentTime - MediaStartTime);

	MediaPlayer->Play();
	return true;
}

void UTmvMediaPlayerFrameProducer::TickMediaClockPlayer(const FTimespan& InDelta)
{
	if (!MediaClockDriver.IsValid())
	{
		return;	// closed, or on the engine's media clock
	}

	MediaClockTime += InDelta;
	MediaClockDriver->UpdateTimecode(MediaClockTime, /*bNewTimecodeLocked*/ false);
	MediaClockDriver->TickInput();
	MediaClockDriver->TickFetch();
}

void UTmvMediaPlayerFrameProducer::TickMediaClockOutputs()
{
	if (!MediaClockDriver.IsValid())
	{
		return;	// closed, or on the engine's media clock
	}

	// Stage order is part of the sink contract - see IMediaClockSink.
	MediaClockDriver->TickRender();
	MediaClockDriver->TickOutput();
}

void UTmvMediaPlayerFrameProducer::HandBackToGameThread()
{
	UE_LOGF(LogTmvMedia, Log, "Transcode Frame Producer: reading the player's frames on the game thread.");

	// The media texture follows its player to the engine's clock on its next update, which its own clock's tick runs: set
	// it again, as this clock stops.
	MediaPlayer->SetMediaClock(nullptr);
	MediaTexture->SetMediaPlayer(MediaPlayer);
	MediaClockDriver.Reset();
}

void UTmvMediaPlayerFrameProducer::StartStepThread(UTmvMediaTranscodeJob* InParentJob)
{
	bStepThreadFinished = false;
	StepRunnable = MakeUnique<UE::TmvMedia::Private::FFrameStepRunnable>(
		[this, InParentJob](const std::atomic<bool>& bInStopRequested)
		{
			RunStepThread(InParentJob, bInStopRequested);
			bStepThreadFinished = true;
		});
	StepThread.Reset(FRunnableThread::Create(StepRunnable.Get(), TEXT("TmvMediaFrameStep")));
	if (!StepThread)
	{
		UE_LOGF(LogTmvMedia, Warning, "Transcode Frame Producer: failed to create the step thread.");
		StepRunnable.Reset();
		bStepsOnThread = false;
		HandBackToGameThread();
	}
}

bool UTmvMediaPlayerFrameProducer::TryStartStepThread(UTmvMediaTranscodeJob* InParentJob)
{
	if (!MediaPlayer->GetPlayerFacade()->GetPlayer().IsValid())
	{
		return false;
	}

	UE_LOGF(LogTmvMedia, Log, "Transcode Frame Producer: running the player on the step thread.");
	StartStepThread(InParentJob);
	return true;
}

void UTmvMediaPlayerFrameProducer::StopStepThread()
{
	if (StepThread)
	{
		StepThread->Kill(/*bShouldWait*/ true);
		StepThread.Reset();
	}
	StepRunnable.Reset();
}

bool UTmvMediaPlayerFrameProducer::StartPlaybackOnStepThread(UTmvMediaTranscodeJob* InParentJob, const std::atomic<bool>& bInStopRequested, FTimespan& OutFrameDuration)
{
	using namespace UE::TmvMedia;

	double LastTickTime = FPlatformTime::Seconds();
	double PhaseStartTime = LastTickTime;

	// Ticks the clock by the time since the last tick, as the engine's clock would, or without moving it. See
	// RunStepThread for why the player's half runs outside the garbage collection guard.
	auto TickClock = [this, &LastTickTime](bool bInAdvance)
	{
		const double Now = FPlatformTime::Seconds();
		TickMediaClockPlayer(bInAdvance ? FTimespan::FromSeconds(FMath::Min(Now - LastTickTime, 0.1)) : FTimespan::Zero());
		LastTickTime = Now;

		FGCScopeGuard GCGuard;
		TickMediaClockOutputs();
	};

	auto IsPhaseStalled = [&PhaseStartTime](const TCHAR* InWaitingFor)
	{
		if ((FPlatformTime::Seconds() - PhaseStartTime) <= Private::GStepThreadStallSeconds)
		{
			return false;
		}
		UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Timed out waiting for %ls.", InWaitingFor);
		return true;
	};

	// Opening. The player's events, MediaOpened included, are handled on this thread (see HandleMediaPlayerEvent).
	while (CurrentState == EState::Opening)
	{
		if (bInStopRequested)
		{
			return false;
		}
		if (IsPhaseStalled(TEXT("media to open")))
		{
			CurrentState = EState::TimedOut;
			return false;
		}
		TickClock(true);
		FPlatformProcess::SleepNoStats(0.001f);
	}

	{
		FGCScopeGuard GCGuard;
		const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> NativePlayer = MediaPlayer->GetPlayerFacade()->GetPlayer();
		if (CurrentState == EState::Open
			&& !(NativePlayer.IsValid() && NativePlayer->GetPlayerFeatureFlag(IMediaPlayer::EFeatureFlag::UsePlaybackTimingV2)))
		{
			// With V1 timing the player's own clock decides which frame it shows; the game thread's path handles that.
			UE_LOGF(LogTmvMedia, Log, "Transcode Frame Producer: the player uses V1 playback timing; handing it back to the game thread.");
			bStepsOnThread = false;
			return false;
		}
	}
	PhaseStartTime = FPlatformTime::Seconds();

	// The first frame. The seek on open set a block on range on it, so the fetch waits for it on this thread.
	FTimespan RenderedFrameTime;
	while ((RenderedFrameTime = ProducerResource->GetLastRenderedSampleTime()) == FTimespan::MinValue())
	{
		if (bInStopRequested || CurrentState != EState::Open)
		{
			return false;
		}
		if (IsPhaseStalled(TEXT("media to start rendering")))
		{
			CurrentState = EState::TimedOut;
			return false;
		}
		{
			FGCScopeGuard GCGuard;
			TryUpdateMediaInfo();
		}
		TickClock(true);
		FPlatformProcess::SleepNoStats(0.001f);
	}

	{
		FGCScopeGuard GCGuard;
		TryUpdateMediaInfo();
		// The media info can show the job can't read the media (a trim past its end).
		if (CurrentState != EState::Open || !StartPlayingFromFirstFrame(RenderedFrameTime))
		{
			return false;
		}
	}

	// The game thread may fail the job meanwhile (memory refusal); only move on from the state this thread expects.
	EState ExpectedState = EState::Open;
	if (!CurrentState.compare_exchange_strong(ExpectedState, EState::Preparing))
	{
		return false;
	}

	// Playback starting, then the player accepting to block on a fetch. Until then the clock does not move, so the player
	// stays on the frame after the first. The memory limit can't be waited for here: it needs a captured frame's size, and
	// an output rate below half the source's drops the first frame uncaptured.
	PhaseStartTime = FPlatformTime::Seconds();
	while (true)
	{
		if (bInStopRequested || CurrentState != EState::Preparing)
		{
			return false;
		}

		bool bReady = false;
		bool bPreparing = false;
		bool bCannotBlock = false;
		{
			FGCScopeGuard GCGuard;
			TryApplyMemoryAwareConcurrencyLimit(InParentJob);
			const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> NativePlayer = MediaPlayer->GetPlayerFacade()->GetPlayer();
			bPreparing = MediaPlayer->IsPreparing();
			if (!bPreparing && NativePlayer.IsValid())
			{
				IMediaControls& Controls = NativePlayer->GetControls();
				bReady = Controls.CanControl(EMediaControl::BlockOnFetch);
				bCannotBlock = !bReady && Controls.GetState() == EMediaState::Playing;
			}
		}
		if (bReady)
		{
			break;
		}
		if (bCannotBlock)
		{
			// A player that plays without blocking on a fetch would run past the frames this thread asks for.
			UE_LOGF(LogTmvMedia, Log, "Transcode Frame Producer: the player cannot block on a fetch; handing it back to the game thread.");
			bStepsOnThread = false;
			return false;
		}
		TickClock(bPreparing);
		if (IsPhaseStalled(TEXT("media to prepare")))
		{
			CurrentState = EState::TimedOut;
			return false;
		}
		FPlatformProcess::SleepNoStats(0.001f);
	}

	{
		FGCScopeGuard GCGuard;
		if (MediaFrameDuration == FTimespan::Zero())
		{
			TryUpdateFrameDuration();
		}
	}
	if (MediaFrameDuration == FTimespan::Zero())
	{
		UE_LOGF(LogTmvMedia, Error, "Unable to get a valid frame duration for \"%ls\". Transcoding will fail.", *MediaSource->GetUrl());
		UE_LOGF(LogTmvMedia, Error, "This is likely a variable frame rate media and is not supported.");
		CurrentState = EState::NotSupported;
		return false;
	}

	// We need to guard in case the provided frame duration is zero, getting the job stuck.
	const FTimespan RenderedSampleDuration = ProducerResource->GetLastRenderedSampleDuration();
	OutFrameDuration = (RenderedSampleDuration > FTimespan::Zero()) ? RenderedSampleDuration : MediaFrameDuration;

	ExpectedState = EState::Preparing;
	return CurrentState.compare_exchange_strong(ExpectedState, EState::Playing);
}

void UTmvMediaPlayerFrameProducer::RunStepThread(UTmvMediaTranscodeJob* InParentJob, const std::atomic<bool>& bInStopRequested)
{
	FTimespan FrameDuration;
	if (!StartPlaybackOnStepThread(InParentJob, bInStopRequested, FrameDuration))
	{
		return;
	}

	// The first frame rendered before playback started. Moving past it like any other frame also completes a source
	// that has only that one.
	{
		FGCScopeGuard GCGuard;
		MoveToNextFrame(InParentJob, MediaStartTime, FrameDuration);
	}

	double LastProgressTime = FPlatformTime::Seconds();

	while (!bInStopRequested && CurrentState == EState::Playing)
	{
		// Frames handed to the media texture are counted by the resource only once the render thread captures them,
		// so count the ones still on their way, or stepping would overrun the pipeline while the render thread catches up.
		const FTimespan RenderedSampleTime = ProducerResource->GetLastRenderedSampleTime();
		const int64 FramesNotYetCaptured = FMath::Max<int64>(0,
			FMath::RoundToInt64(static_cast<double>((CurrentTime - RenderedSampleTime).GetTicks()) / FrameDuration.GetTicks()) - 1);

		if (ProducerResource->GetSubmittedCount() + FramesNotYetCaptured >= MaxProcessingFrames)
		{
			++StepStats.PipelineWaits;
			LastProgressTime = FPlatformTime::Seconds();	// Waiting on the encoder is not a stall.
			FPlatformProcess::SleepNoStats(0.001f);
			continue;
		}

		// The player's half of the tick runs outside the garbage collection guard: its fetch waits for the decode, and
		// garbage collection on the game thread waits for every guard to be released. It only reaches UObjects this
		// producer keeps referenced, which garbage collection does not destroy. The media texture's half, and this
		// producer's own UObject calls, run inside it.
		const bool bNewFrame = (CurrentTime != ClockSteppedFrameTime);
		ClockSteppedFrameTime = CurrentTime;
		TickMediaClockPlayer(bNewFrame ? FrameDuration : FTimespan::Zero());

		UE::TmvMedia::Private::FDeliveredSample Delivered;
		{
			FGCScopeGuard GCGuard;
			TickMediaClockOutputs();
			Delivered = DeliveredSamplesSink->GetLastDelivered();
		}

		if (Delivered.Time <= LastMovedSampleTime)
		{
			if (bMediaEndReached)
			{
				// A player can report its end while its last frames are still on their way, and the fetch then still
				// waits for them; it returns without one only once it times out (a frame past the last one).
				if (!HandleEndOnStepThread(bInStopRequested))
				{
					break;
				}
				Delivered = DeliveredSamplesSink->GetLastDelivered();
			}
			else
			{
				// The fetch only returns without the frame when it stops blocking, which it does for good once it times out.
				++StepStats.FetchRetries;
				if ((FPlatformTime::Seconds() - LastProgressTime) > UE::TmvMedia::Private::GStepThreadStallSeconds)
				{
					UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: the player delivered no frame for %.0f s, waiting for %ls.",
						UE::TmvMedia::Private::GStepThreadStallSeconds, *UE::TmvMedia::ToString(CurrentTime));
					CurrentState = EState::TimedOut;
					break;
				}
				FPlatformProcess::SleepNoStats(0.0f);
				continue;
			}
		}

		FGCScopeGuard GCGuard;
		LastProgressTime = FPlatformTime::Seconds();
		++StepStats.Frames;

		// As on the pump: raises the in-flight ceiling from 1 once a captured frame's size is known.
		TryApplyMemoryAwareConcurrencyLimit(InParentJob);

		if (!Delivered.bHasPixels)
		{
			// The media texture doesn't render a sample without pixels (an image sequence's filled gap) and still shows the
			// previous frame, which stands for this one. Queued now: later frames may already be on their way to the texture.
			HeldFrameSampleTime = Delivered.Time;
			ENQUEUE_RENDER_COMMAND(TmvMediaCaptureHeldFrame)([Resource = ProducerResource, Delivered](FRHICommandListImmediate&)
			{
				Resource->CaptureHeldFrame_RenderThread(Delivered.Time, Delivered.Duration);
			});
		}

		// Players recycle a decoded frame only once the GPU work that read it has run, which the engine otherwise submits
		// at the end of the frame, so a player with a small frame pool would run dry. The readbacks of the frames stepped
		// so far can then complete without waiting for the game thread's next poll.
		ENQUEUE_RENDER_COMMAND(TmvMediaStepFlush)([ProducerResourceWeak = ProducerResource.ToWeakPtr()](FRHICommandListImmediate& InRHICmdList)
		{
			InRHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThreadFlushResources, ERHISubmitFlags::SubmitToGPU);
			if (const TSharedPtr<FTmvMediaPlayerFrameProducerResource> Resource = ProducerResourceWeak.Pin())
			{
				Resource->ProcessPendingReadbackRequests(InRHICmdList, FTmvMediaTranscodeJobTime());
			}
		});

		// Follow each frame's own duration, as the game thread's path does.
		if (Delivered.Duration > FTimespan::Zero())
		{
			FrameDuration = Delivered.Duration;
		}
		if (!MoveToNextFrame(InParentJob, Delivered.Time, FrameDuration))
		{
			break;
		}
	}

	UE_LOGF(LogTmvMedia, Log,
		"Transcode Frame Producer: step thread stepped %d frame(s); it waited for room in the pipeline (%d frames) %d time(s) and asked for a frame again %d time(s).",
		StepStats.Frames, MaxProcessingFrames, StepStats.PipelineWaits, StepStats.FetchRetries);
}

bool UTmvMediaPlayerFrameProducer::HandleEndOnStepThread(const std::atomic<bool>& bInStopRequested)
{
	using namespace UE::TmvMedia;

	// As in HandlePlaying: while a whole frame still fits before the end of the playback range, the frame after the last
	// one delivered is asked for again with a seek, once, without blocking on it; a frame still missing then is not there
	// (a longer sound track sets the range).
	UE::TmvMedia::Private::FDeliveredSample LastDelivered;
	{
		FGCScopeGuard GCGuard;
		LastDelivered = DeliveredSamplesSink->GetLastDelivered();
		const FTimespan FrameDuration = LastDelivered.Duration > FTimespan::Zero() ? LastDelivered.Duration : MediaFrameDuration;
		const FTimespan NextFrame = LastDelivered.Time + FrameDuration;
		const FTimespan Tolerance = FMath::Max(FrameDuration * 0.1, FTimespan(2));
		bool bAskingAgain = false;
		if (!bAskedAgainAfterEnd && FrameDuration > FTimespan::Zero() && !MediaPlaybackRange.IsEmpty()
			&& NextFrame + FrameDuration <= MediaPlaybackRange.GetUpperBoundValue() + Tolerance && MediaPlayer->SupportsSeeking())
		{
			bAskedAgainAfterEnd = true;
			MediaPlayer->SetBlockOnTimeRange(TRange<FTimespan>::Empty());
			bAskingAgain = MediaPlayer->Seek(NextFrame);
		}
		if (!bAskingAgain)
		{
			UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: Media ended at %ls, before the playback range [%ls, %ls].",
				*ToString(LastDelivered.Time), *ToString(MediaPlaybackRange.GetLowerBound()), *ToString(MediaPlaybackRange.GetUpperBound()));
			CompleteMedia();
			return false;
		}
		UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: the player ended at %ls, a frame short of the playback range end %ls: asking again for the frame at %ls.",
			*ToString(LastDelivered.Time), *ToString(MediaPlaybackRange.GetUpperBoundValue()), *ToString(NextFrame));
		bMediaEndReached = false;
		MediaPlayer->Play();
	}

	// Without a block on range, the player delivers the frame as its clock reaches it, so the clock follows real time here.
	const double Deadline = FPlatformTime::Seconds() + Private::GStepThreadAskAgainSeconds;
	double LastTickTime = FPlatformTime::Seconds();
	while (!bInStopRequested && CurrentState == EState::Playing)
	{
		const double Now = FPlatformTime::Seconds();
		TickMediaClockPlayer(FTimespan::FromSeconds(FMath::Min(Now - LastTickTime, 0.1)));
		LastTickTime = Now;

		{
			FGCScopeGuard GCGuard;
			TickMediaClockOutputs();
			if (DeliveredSamplesSink->GetLastDelivered().Time > LastDelivered.Time)
			{
				return true;
			}
			if (bMediaEndReached || Now > Deadline)
			{
				UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: no frame came after %ls: the media ends there.", *ToString(LastDelivered.Time));
				CompleteMedia();
				return false;
			}
		}
		FPlatformProcess::SleepNoStats(0.001f);
	}
	return false;
}

bool UTmvMediaPlayerFrameProducer::OpenMediaPlayer()
{
	FMediaPlayerOptions Options = UE::TmvMedia::Private::MakeTranscodePlayerOptions(MediaTexture);
	// Read the time code from the source media if available.
	Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ParseTimecodeInfo(), FVariant());
	return MediaPlayer->OpenSourceWithOptions(MediaSource, Options);
}

bool UTmvMediaPlayerFrameProducer::StartOverlay(UTmvMediaTranscodeJob* InParentJob)
{
	const FString OverlayPath = InParentJob->Settings.GetAbsoluteOverlayPath();
	auto ReportFailure = [InParentJob, &OverlayPath]()
	{
		const FText Message = FText::Format(LOCTEXT("FailedToOpenOverlay", "Failed to open the overlay \"{0}\""), FText::FromString(OverlayPath));
		UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
		UE_LOGF(LogTmvMedia, Error, "MediaPlayerFrameProducer::StartOverlay: %ls.", *Message.ToString());
		return false;
	};

	// By extension: a still is read whole, and a video can be large.
	if (UE::TmvMedia::Private::IsStillOverlay(OverlayPath))
	{
		FImage Image;
		if (!FImageUtils::LoadImage(*OverlayPath, Image))
		{
			return ReportFailure();
		}
		// The still is uploaded as one texture.
		const int32 MaxTextureDimension = static_cast<int32>(GetMax2DTextureDimension());
		if (Image.SizeX > MaxTextureDimension || Image.SizeY > MaxTextureDimension)
		{
			const FText Message = FText::Format(LOCTEXT("OverlayTooLarge", "The overlay \"{0}\" is {1}x{2}, larger than a texture can be ({3} pixels on a side)"),
				FText::FromString(OverlayPath), Image.SizeX, Image.SizeY, MaxTextureDimension);
			UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
			UE_LOGF(LogTmvMedia, Error, "MediaPlayerFrameProducer::StartOverlay: %ls.", *Message.ToString());
			return false;
		}
		ENQUEUE_RENDER_COMMAND(TmvMediaUploadOverlay)([ResourceWeak = ProducerResource.ToWeakPtr(), Image = MoveTemp(Image)](FRHICommandListImmediate& InRHICmdList)
		{
			if (const TSharedPtr<FTmvMediaPlayerFrameProducerResource> Resource = ResourceWeak.Pin())
			{
				Resource->SetOverlayImage_RenderThread(InRHICmdList, Image);
			}
		});
		return true;
	}

	OverlaySource = UE::TmvMedia::Private::MakeFileMediaSource(OverlayPath, this);
	if (OverlaySource == nullptr)
	{
		return ReportFailure();
	}
	OverlayPlayer = NewObject<UMediaPlayer>(this, "OverlayPlayer", RF_Transient);
	OverlayPlayer->PlayOnOpen = false;
	OverlayPlayer->SetLooping(false);
	OverlayPlayer->OnMediaEvent().AddUObject(this, &UTmvMediaPlayerFrameProducer::HandleOverlayMediaEvent);

	OverlayTexture = NewObject<UTmvMediaTranscodeMediaTexture>(this, "OverlayTexture", RF_Transient);
	OverlayTexture->SetMediaPlayer(OverlayPlayer);
	OverlayTexture->EnableGenMips = false;
	OverlayTexture->UpdateResource();
	OverlaySamplesSink = MakeShared<UE::TmvMedia::Private::FDeliveredSamplesSink, ESPMode::ThreadSafe>();
	OverlayPlayer->GetPlayerFacade()->AddVideoSampleSink(OverlaySamplesSink.ToSharedRef());
	ProducerResource->SetOverlayMediaTexture(OverlayTexture);

	OverlayStartTime = FTimespan::Zero();
	OverlayEnd = FTimespan::MaxValue();
	OverlayLoopStart = FTimespan::Zero();
	OverlaySeekCount = 0;
	OverlayResumeTime = FTimespan::Zero();
	bOverlayRetrying = false;
	bOverlayEndFound = false;
	bOverlayReady = false;

	return OverlayPlayer->OpenSourceWithOptions(OverlaySource, UE::TmvMedia::Private::MakeTranscodePlayerOptions(OverlayTexture)) || ReportFailure();
}

bool UTmvMediaPlayerFrameProducer::TryReadyOverlay(UTmvMediaTranscodeJob* InParentJob)
{
	// The engine's media clock ticks the overlay's player until it delivers its first frame.
	const UE::TmvMedia::Private::FDeliveredSample First = OverlaySamplesSink->GetLastDelivered();
	if (First.Count == 0)
	{
		return false;
	}

	// A V1 player delivers nothing to StepOverlay's fetch, so SyncOverlay would take the first frame for the last.
	const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> Player = OverlayPlayer->GetPlayerFacade()->GetPlayer();
	if (!Player.IsValid() || !Player->GetPlayerFeatureFlag(IMediaPlayer::EFeatureFlag::UsePlaybackTimingV2))
	{
		const FText Message = FText::Format(LOCTEXT("OverlayPlayerNotSupported",
			"The media player that reads the overlay \"{0}\" can't be stepped frame by frame"),
			FText::FromString(JobSettings.GetAbsoluteOverlayPath()));
		UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
		UE_LOGF(LogTmvMedia, Error, "MediaPlayerFrameProducer: %ls.", *Message.ToString());
		CurrentState = EState::NotSupported;
		return false;
	}
	// Rendered now, ahead of the first frame, which the media player has not delivered: it is not open yet.
	OverlayTexture->RenderDeliveredSample();
	bOverlayReady = true;
	OverlayStartTime = First.Time;
	OverlayResumeTime = First.Time;
	const FTimespan Duration = OverlayPlayer->GetDuration();
	OverlayEnd = Duration > OverlayStartTime && Duration != FTimespan::MaxValue() ? Duration - OverlayStartTime : FTimespan::MaxValue();
	// Paused until SyncOverlay first sets a block range: playing, the engine's media clock would run it ahead of the output.
	return true;
}

void UTmvMediaPlayerFrameProducer::StepOverlay()
{
	const uint64 Delivered = OverlaySamplesSink->GetLastDelivered().Count;
	// Waits for the block range's frame, as PumpFrames does for the media player.
	OverlayPlayer->GetPlayerFacade()->TickInput(FTimespan::Zero(), FTimespan::MinValue());
	const UE::TmvMedia::Private::FDeliveredSample Shown = OverlaySamplesSink->GetLastDelivered();
	if (Shown.Count != Delivered && Shown.bHasPixels)
	{
		OverlayTexture->RenderDeliveredSample();
	}
}

void UTmvMediaPlayerFrameProducer::SyncOverlay(const FTimespan& InOutputTime)
{
	if (!OverlayPlayer || !bOverlayReady)
	{
		return;
	}

	// Sample times are rounded to ticks, so the overlay frame that starts with an output frame can start a tick or two
	// after it. No overlay has frames this close together.
	const FTimespan RoundingSlack = FTimespan::FromMilliseconds(0.1);

	// The overlay steps a frame at a time until its frame reaches the target: a player that has delivered its last frame
	// stops, and from then on delivers its next frame whatever the block range. The bound allows 64 overlay frames per
	// output frame.
	constexpr int32 MaxSteps = 64;
	for (int32 Step = 0; Step < MaxSteps; ++Step)
	{
		const UE::TmvMedia::Private::FDeliveredSample Shown = OverlaySamplesSink->GetLastDelivered();
		FTimespan Target = FMath::Max(InOutputTime - OverlayLoopStart, FTimespan::Zero()) + RoundingSlack;
		if (Target >= OverlayEnd)
		{
			switch (JobSettings.Overlay.End)
			{
			case ETmvMediaTranscodeOverlayEnd::Hide:
				SetOverlayVisible(false);
				return;
			case ETmvMediaTranscodeOverlayEnd::Hold:
				// Inside the last frame by the end known so far, so the block range has a frame to wait for. Once
				// shown, the media texture keeps showing it.
				Target = OverlayEnd - FMath::Max(FTimespan(Shown.Duration.GetTicks() / 2), FTimespan(1));
				break;
			case ETmvMediaTranscodeOverlayEnd::Loop:
				// A seek, not the player's own looping: that repeats the duration, which can run past the last frame.
				OverlayLoopStart += FTimespan(Target.GetTicks() / OverlayEnd.GetTicks() * OverlayEnd.GetTicks());
				OverlaySeekCount = Shown.Count;
				OverlayResumeTime = OverlayStartTime;
				bOverlayRetrying = false;
				OverlayPlayer->Seek(FTimespan::Zero());
				OverlayPlayer->Play();
				continue;
			}
		}
		SetOverlayVisible(true);

		// Done once the frame shown reaches past the target. One that starts after it (a gap in the overlay) stays too.
		const FTimespan MediaTarget = OverlayStartTime + Target;
		const bool bShownSinceSeek = Shown.Count > OverlaySeekCount;
		if (bShownSinceSeek)
		{
			bOverlayRetrying = false;
		}
		if (bShownSinceSeek && MediaTarget < Shown.Time + FMath::Max(Shown.Duration, FTimespan(1)))
		{
			return;
		}
		// The frame after the one shown, not the target's: past the last frame (where a longer sound track still runs)
		// the player has no frame at the target, and would deliver none of the frames before it either.
		const FTimespan NextFrame = (bShownSinceSeek ? Shown.Time + FMath::Max(Shown.Duration, FTimespan(1)) : OverlayResumeTime) + RoundingSlack;
		OverlayPlayer->SetBlockOnTimeRange(TRange<FTimespan>(NextFrame, NextFrame + FTimespan(1)));
		if (!OverlayPlayer->IsPlaying())
		{
			OverlayPlayer->Play();
		}
		StepOverlay();
		const uint64 Delivered = OverlaySamplesSink->GetLastDelivered().Count;
		if (bShownSinceSeek ? Delivered == Shown.Count : (bOverlayRetrying && Delivered == OverlaySeekCount))
		{
			if (bOverlayEndFound)
			{
				return;
			}
			const FTimespan LastFrameEnd = FMath::Max(Shown.Time + Shown.Duration - OverlayStartTime, FTimespan(1));

			// The engine's media clock plays the player between output frames, so a job slower than the overlay can see it
			// run ahead and end before it delivered its last frames. Short of the duration, the next frame is asked for
			// again with a seek, once: a frame still missing then is not there (a longer sound track sets the duration).
			if (!bOverlayRetrying && LastFrameEnd < OverlayEnd - RoundingSlack)
			{
				UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: the overlay stopped at %ls, short of its duration end %ls: asking again for the frame at %ls.",
					*UE::TmvMedia::ToString(LastFrameEnd), *UE::TmvMedia::ToString(OverlayEnd), *UE::TmvMedia::ToString(NextFrame - RoundingSlack));
				bOverlayRetrying = true;
				OverlayResumeTime = NextFrame - RoundingSlack;
				OverlaySeekCount = Delivered;
				OverlayPlayer->Seek(NextFrame);
				OverlayPlayer->Play();
				continue;
			}
			bOverlayRetrying = false;

			// No frame after the one shown: it is the last, wherever the duration says the overlay ends.
			UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: the overlay ends at %ls (its duration says %ls).",
				*UE::TmvMedia::ToString(LastFrameEnd), *UE::TmvMedia::ToString(OverlayEnd));
			if (FMath::Abs((LastFrameEnd - OverlayEnd).GetTicks()) > RoundingSlack.GetTicks())
			{
				OverlayEnd = LastFrameEnd;
			}
			bOverlayEndFound = true;
			if (Target < OverlayEnd)
			{
				return;
			}
		}
	}
}

void UTmvMediaPlayerFrameProducer::SetOverlayVisible(bool bInVisible)
{
	if (bOverlayVisible == bInVisible)
	{
		return;
	}
	bOverlayVisible = bInVisible;
	ENQUEUE_RENDER_COMMAND(TmvMediaSetOverlayVisible)([ResourceWeak = ProducerResource.ToWeakPtr(), bInVisible](FRHICommandListImmediate&)
	{
		if (const TSharedPtr<FTmvMediaPlayerFrameProducerResource> Resource = ResourceWeak.Pin())
		{
			Resource->SetOverlayVisible_RenderThread(bInVisible);
		}
	});
}

void UTmvMediaPlayerFrameProducer::HandleOverlayMediaEvent(EMediaEvent InEvent)
{
	if (InEvent == EMediaEvent::MediaOpenFailed)
	{
		UE_LOGF(LogTmvMedia, Error, "MediaPlayerFrameProducer: Failed to open the overlay \"%ls\".", *JobSettings.GetAbsoluteOverlayPath());
		CurrentState = EState::Failed;
	}
}

void UTmvMediaPlayerFrameProducer::CloseOverlay()
{
	// The player holds its sinks weakly.
	OverlaySamplesSink.Reset();
	if (OverlayTexture)
	{
		OverlayTexture->SetMediaPlayer(nullptr);
		OverlayTexture = nullptr;
	}
	if (OverlayPlayer)
	{
		OverlayPlayer->OnMediaEvent().RemoveAll(this);
		OverlayPlayer->Close();
		OverlayPlayer = nullptr;
	}
	OverlaySource = nullptr;
}

void UTmvMediaPlayerFrameProducer::TryCaptureHeldFrame(const FTimespan& InRenderedSampleTime)
{
	FTimespan SampleTime;
	FTimespan SampleDuration;
	if (!DeliveredSamplesSink || !DeliveredSamplesSink->GetLastSampleWithoutPixels(SampleTime, SampleDuration)
		|| SampleTime <= InRenderedSampleTime || SampleTime == HeldFrameSampleTime
		|| ProducerResource->GetSubmittedCount() >= MaxProcessingFrames)
	{
		return;
	}

	// The media texture has rendered the frame at InRenderedSampleTime, which it still shows.
	HeldFrameSampleTime = SampleTime;
	ENQUEUE_RENDER_COMMAND(TmvMediaCaptureHeldFrame)([Resource = ProducerResource, SampleTime, SampleDuration](FRHICommandListImmediate&)
	{
		Resource->CaptureHeldFrame_RenderThread(SampleTime, SampleDuration);
	});
}

void UTmvMediaPlayerFrameProducer::Close(const UTmvMediaTranscodeJob* InParentJob)
{
	// Before anything the step thread uses is released.
	StopStepThread();

	if (ProducerResource)
	{
		// Note: using a shared ptr to keep it alive until the command is executed.
		ENQUEUE_RENDER_COMMAND(ReleaseProducerResource)([ProducerResource = MoveTemp(ProducerResource)](FRHICommandListImmediate& InRHICmdList)
		{
			ProducerResource->ReleaseRHI();
		});
	}

	// The player holds its sinks weakly.
	DeliveredSamplesSink.Reset();

	if (MediaTexture)
	{
		MediaTexture->SetMediaPlayer(nullptr);
		MediaTexture = nullptr;
	}
	
	if (MediaPlayer)
	{
		MediaPlayer->OnMediaClosed.RemoveAll(this);
		MediaPlayer->OnMediaOpened.RemoveAll(this);
		MediaPlayer->OnMediaOpenFailed.RemoveAll(this);
		MediaPlayer->OnEndReached.RemoveAll(this);
		MediaPlayer->OnPlaybackResumed.RemoveAll(this);
		MediaPlayer->OnPlaybackSuspended.RemoveAll(this);
		MediaPlayer->OnSeekCompleted.RemoveAll(this);
		MediaPlayer->OnTracksChanged.RemoveAll(this);
		MediaPlayer->OnBufferingStart.RemoveAll(this);
		MediaPlayer->OnBufferingCompleted.RemoveAll(this);
		MediaPlayer->OnMediaEvent().RemoveAll(this);

		// Nothing ticks the job's clock any more: on the engine's clock, the player's closed event destroys it on the game
		// thread, as on the pump path, instead of leaving it for garbage collection.
		if (MediaClockDriver.IsValid())
		{
			MediaPlayer->SetMediaClock(nullptr);
		}
		MediaPlayer->Close();
		MediaPlayer = nullptr;
	}

	// Released after the player and texture, so that they unregister from the clock while
	// it is still alive rather than relying on their bindings noticing it has expired.
	MediaClockDriver.Reset();

	CloseOverlay();

	CurrentState = EState::Closed;
	WatchdogTimeRemaining = 0.0f;
}

void UTmvMediaPlayerFrameProducer::TryUpdateMediaInfo()
{
	if (MediaPlaybackRange.IsEmpty())
	{
		TryUpdatePlaybackRange();
	}

	if (MediaFrameDuration == FTimespan::Zero())
	{
		TryUpdateFrameDuration();
	}
}

void UTmvMediaPlayerFrameProducer::TryUpdatePlaybackRange()
{
	using namespace UE::TmvMedia;
	// Check that we have a media duration. When we have that we can assume
	// that we also know which tracks are present.
	const FTimespan MediaDuration = MediaPlayer->GetDuration();
	if (MediaDuration > FTimespan::Zero() && MediaDuration < FTimespan::MaxValue())
	{
		const int32 SelectedTrack = MediaPlayer->GetSelectedTrack(EMediaPlayerTrack::Video);
		const TOptional<FTimespan> TrackDuration = MediaPlayer->GetTrackDuration(EMediaPlayerTrack::Video, SelectedTrack);

		// Priority to track duration, more precise in case other tracks in present.
		if (TrackDuration.IsSet())
		{
			MediaPlaybackRange = TRange<FTimespan>(FTimespan::Zero(), TrackDuration.GetValue());
		}
		else
		{
			// Fallback to GetPlaybackTimeRange api.
			MediaPlaybackRange = MediaPlayer->GetPlaybackTimeRange(EMediaTimeRangeType::Absolute);

			// Note: also fallback if bounds are open. IsEmpty() returns fall in that case, but it is still an invalid case.
			if (MediaPlaybackRange.IsEmpty() || !MediaPlaybackRange.HasLowerBound() || !MediaPlaybackRange.HasUpperBound())
			{
				// Fallback to GetDuration api (older api).
				MediaPlaybackRange = TRange<FTimespan>(FTimespan::Zero(), MediaDuration);
			}
		}

		// From here on the playback range is the part of the media the job reads: the seek on open, the end of the
		// job and the frame counts all follow it.
		const FTimespan MediaStart = MediaPlaybackRange.GetLowerBoundValue();
		MediaPlaybackRange = JobSettings.GetTrimmedRange(MediaPlaybackRange);
		if (MediaPlaybackRange.IsEmpty())
		{
			UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: The trim window starts past the end of the media.");
			CurrentState = EState::NotSupported;
			return;
		}

		// Without the seek on open, the player starts where the media does, and its first frames would stand for the
		// trim window's.
		if (MediaPlaybackRange.GetLowerBoundValue() > MediaStart && !MediaPlayer->SupportsSeeking())
		{
			UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: The media does not support seeking, so it can't be read from the trim start.");
			CurrentState = EState::NotSupported;
			return;
		}

		ENQUEUE_RENDER_COMMAND(SetOutputDuration)([ProducerResourceWeak = ProducerResource.ToWeakPtr(), Duration = MediaPlaybackRange.Size<FTimespan>()](FRHICommandListImmediate& InRHICmdList)
		{
			if (const TSharedPtr<FTmvMediaPlayerFrameProducerResource> ProducerResource = ProducerResourceWeak.Pin())
			{
				ProducerResource->SetOutputDuration_RenderThread(Duration);
			}
		});

		UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: Media Playback Range [%ls, %ls].",
			*ToString(MediaPlaybackRange.GetLowerBound()), *ToString(MediaPlaybackRange.GetUpperBound()));

		// Make sure the media has a video track the player can decode: a player can list a track it has no format for.
		// Any track, not the selected one: the selection is only known once the tracks-changed event has run.
		bool bHasDecodableVideoTrack = false;
		for (int32 TrackIndex = 0; TrackIndex < MediaPlayer->GetNumTracks(EMediaPlayerTrack::Video) && !bHasDecodableVideoTrack; ++TrackIndex)
		{
			bHasDecodableVideoTrack = MediaPlayer->GetTrackFormat(EMediaPlayerTrack::Video, TrackIndex) >= 0;
		}
		if (!bHasDecodableVideoTrack)
		{
			UE_LOGF(LogTmvMedia, Error, "Transcode Frame Producer: Media has no video track.");
			FailureReason = FText::Format(LOCTEXT("NoDecodableVideoTrack",
				"{0} found no video track it can decode in \"{1}\". The codec's decoder plugin may not be enabled (for example VPxDecoderElectra for VP8 and VP9, AV1DecoderElectra for AV1)."),
				FText::FromName(MediaPlayer->GetPlayerName()), FText::FromString(MediaSource->GetUrl()));
			CurrentState = EState::NotSupported;
			return;
		}
		
        // Update the track info
        FTmvMediaFrameProducerTrackInfo LocalVideoTrackInfo = GetVideoTrackInfo();
		LocalVideoTrackInfo.Duration =  MediaPlaybackRange.Size<FTimespan>();
        SetVideoTrackInfo(LocalVideoTrackInfo);
		
		// Query the start timecode
		const FVariant Value = MediaPlayer->GetMediaInfo(UMediaPlayer::MediaInfoNameStartTimecodeValue.Resolve());
		const FString TimecodeString = (Value.IsEmpty() || Value.GetType() != EVariantTypes::String)
			? UE::TmvMedia::GetTimecodeStringFromMediaSource(MediaPlayer.Get())
			: Value.GetValue<FString>();
		if (!TimecodeString.IsEmpty())
		{
			const TOptional<FTimecode> Timecode = FTimecode::ParseTimecode(*TimecodeString);
			if (Timecode.IsSet())
			{
				SetStartTimecode(Timecode.GetValue());
				
				// Read the optional start timecode frame rate.
				const FVariant TimecodeRate = MediaPlayer->GetMediaInfo(UMediaPlayer::MediaInfoNameStartTimecodeFrameRate.Resolve());
				if (!TimecodeRate.IsEmpty() && TimecodeRate.GetType() == EVariantTypes::String)
				{
					FFrameRate Result;
					const FString TimecodeRateString = TimecodeRate.GetValue<FString>();
					if (TryParseString(Result, *TimecodeRateString))
					{
						SetStartTimecodeRate(Result);
					}
					else
					{
						UE_LOGF(LogTmvMedia, Error, "Frame Producer: failed to parse time code rate \"%ls\" from player.", *TimecodeRateString );
					}
				}
			}
			else
			{
				UE_LOGF(LogTmvMedia, Error, "Frame Producer: failed to parse time code \"%ls\" from player.", *TimecodeString );
			}
		}
	}
}

void UTmvMediaPlayerFrameProducer::TryUpdateFrameDuration()
{
	// We need to wait after the first "tick input" to query frame duration because that is where
	// the default track selection logic is done.
	const float FrameRate = MediaPlayer->GetVideoTrackFrameRate(INDEX_NONE, INDEX_NONE);
	if (FrameRate > 0.0f)
	{
		UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: Media Frame Rate is %f.", FrameRate);
		MediaFrameDuration = FTimespan::FromSeconds(1.0f / FrameRate);
        MediaFrameRate = UE::TmvMedia::TimeUtils::GetFrameRate(FrameRate);

		// The frames are indexed at the rate the player plays them at, and output one for one at the override, if any.
		const FFrameRate OutputFrameRate = FrameRateOverride.Get(MediaFrameRate);

		// Propagate to the render thread resource to compute frame indices accurately.
		ENQUEUE_RENDER_COMMAND(SetMediaFrameRate)([ProducerResourceWeak = ProducerResource.ToWeakPtr(), FrameRate = MediaFrameRate, OutputFrameRate](FRHICommandListImmediate& InRHICmdList)
		{
			if (const TSharedPtr<FTmvMediaPlayerFrameProducerResource> ProducerResource = ProducerResourceWeak.Pin())
			{
				ProducerResource->SetMediaFrameRate_RenderThread(FrameRate, OutputFrameRate);
			}
		});
		
		// Update the track info. Downstream stages see the output's frame rate.
		{
			FTmvMediaFrameProducerTrackInfo LocalVideoTrackInfo = GetVideoTrackInfo();
			LocalVideoTrackInfo.FrameRate = (JobSettings.bEnableOutputFrameRate && JobSettings.OutputFrameRate.IsValid())
				? JobSettings.OutputFrameRate
				: OutputFrameRate;
			SetVideoTrackInfo(LocalVideoTrackInfo);
		}
	}
}

void UTmvMediaPlayerFrameProducer::OnMediaClosed()
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media Closed");
}

void UTmvMediaPlayerFrameProducer::OnMediaOpened(FString InUrl)
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media \"%ls\" Opened", *InUrl);

	// The native open event (HandleMediaPlayerEvent) can run first and already find the media unreadable.
	if (CurrentState == EState::NotSupported || CurrentState == EState::Failed)
	{
		return;
	}

	// Give it a moment in case the metadata is not immediately available.
	WatchdogTimeRemaining = 5.0f;	// Todo: tune/expose this for slower computers.
	CurrentState = EState::Open;
	MediaPlayer->SetRate(0.0f);

	TryUpdateMediaInfo();
}

void UTmvMediaPlayerFrameProducer::OnMediaOpenFailed(FString InUrl)
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media \"%ls\" Opened Failed", *InUrl);
	CurrentState = EState::Failed;
}

void UTmvMediaPlayerFrameProducer::OnMediaEndReached()
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media End Reached");
	bMediaEndReached = true;

	// This event is not precise enough, we will use it only if we don't have a playback range.
	if (MediaPlaybackRange.IsEmpty())
	{
		CompleteMedia();
	}
}

void UTmvMediaPlayerFrameProducer::OnMediaResumed()
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media Resumed");
}

void UTmvMediaPlayerFrameProducer::OnMediaSuspended()
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media Suspended");
}

void UTmvMediaPlayerFrameProducer::OnMediaSeekCompleted()
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media Seek Completed");
}

void UTmvMediaPlayerFrameProducer::OnMediaTrackChanged()
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media Track Changed");
	TryUpdateMediaInfo();
}

void UTmvMediaPlayerFrameProducer::OnMediaBuffering()
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media Buffering");
}

void UTmvMediaPlayerFrameProducer::OnMediaBufferingCompleted()
{
	UE_LOGF(LogTmvMedia, Verbose, "MediaPlayerFrameProducer Media Buffering Completed");
}

void UTmvMediaPlayerFrameProducer::HandleMediaPlayerEvent(EMediaEvent Event)
{
	if (MediaPlayer == nullptr)
	{
		return;
	}

	// On the step thread, the handlers below use the player and this producer while garbage collection may run.
	TOptional<FGCScopeGuard> GCGuard;
	if (!IsInGameThread())
	{
		GCGuard.Emplace();
	}

	if (bHandlesEventsNatively)
	{
		switch (Event)
		{
		case EMediaEvent::MediaOpenFailed:
			OnMediaOpenFailed(MediaPlayer->GetUrl());
			return;
		case EMediaEvent::PlaybackEndReached:
			OnMediaEndReached();
			return;
		case EMediaEvent::TracksChanged:
			OnMediaTrackChanged();
			return;
		default:
			break;
		}
	}

	if (Event != EMediaEvent::MediaOpened)
	{
		return;
	}

	ON_SCOPE_EXIT
	{
		if (bHandlesEventsNatively)
		{
			OnMediaOpened(MediaPlayer->GetUrl());
		}
	};

	if (!MediaPlayer->SupportsSeeking())
	{
		UE_LOGF(LogTmvMedia, Verbose, "Transcode Frame Producer: Media does not support seeking; skipping seek-on-open.");
		return;
	}

	// Ensure FrameDuration and playback range are queried before we use them below.
	TryUpdateMediaInfo();
	if (CurrentState == EState::NotSupported || CurrentState == EState::Failed)
	{
		// Blocking on a first frame that can't come would stall the game thread until the facade gives up.
		return;
	}

	// Anchor the seek/block-on at the start of the playback range, which is the trim start when the job trims. A
	// player that does not know its duration yet still gets the trim start.
	const FTimespan StartTime = !MediaPlaybackRange.IsEmpty()
		? MediaPlaybackRange.GetLowerBoundValue()
		: (JobSettings.bEnableTrim ? FTimespan::FromSeconds(FMath::Max(JobSettings.TrimStartSeconds, 0.0)) : FTimespan::Zero());

	// MediaFrameDuration may still be zero here: some players (notably Electra on certain mp4s)
	// don't populate GetVideoTrackFrameRate until after the UFUNCTION OnMediaOpened, which runs
	// after this lower-level multicast. An empty block-on range lets the player auto-advance
	// past the first sample before we can lock onto it (frame 0 is silently dropped, shifting
	// every subsequent index down by one). Fall back to 1 ms, which is shorter than one frame
	// at any plausible rate (<1000 fps) so it still selects only frame 0.
	const FTimespan BlockOnDuration = (MediaFrameDuration > FTimespan::Zero())
		? MediaFrameDuration
		: FTimespan::FromMilliseconds(1);

	UE_LOGF(LogTmvMedia, Verbose,
		"Transcode Frame Producer: HandleMediaPlayerEvent(MediaOpened) -> SetRate(0) + SetBlockOnTimeRange [%ls, %ls) + Seek(%ls).",
		*UE::TmvMedia::ToString(StartTime),
		*UE::TmvMedia::ToString(StartTime + BlockOnDuration),
		*UE::TmvMedia::ToString(StartTime));

	// Seek-on-open + block-on-first-frame pattern.
	// Specifying BlockOnTimeRange prior to seek ensures the correct first frame is presented.
	// Past the media's start, the range opens a tick late, so the frame that ends exactly at StartTime is not picked.
	const FTimespan BlockOnStart = StartTime > FTimespan::Zero() ? StartTime + FTimespan(1) : StartTime;
	MediaPlayer->SetRate(0.0f);
	MediaPlayer->SetBlockOnTimeRange(TRange<FTimespan>(BlockOnStart, StartTime + BlockOnDuration));
	MediaPlayer->Seek(StartTime);
}

#undef LOCTEXT_NAMESPACE
