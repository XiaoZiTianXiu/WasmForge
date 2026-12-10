// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transcoder/TmvMediaSourceProbe.h"

#include "Containers/Ticker.h"
#include "IMediaTextureSample.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "MediaPlayerOptions.h"
#include "MediaSampleSink.h"
#include "MediaSource.h"
#include "Misc/CoreDelegates.h"
#include "TmvMediaLog.h"
#include "UObject/StrongObjectPtr.h"
#include "Utils/TmvMediaTimeUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TmvMediaSourceProbe)

namespace UE::TmvMedia::Private
{
	/** Drops the video samples it is given. */
	class FDiscardingVideoSampleSink : public FMediaTextureSampleSink
	{
	public:
		virtual bool Enqueue(const TSharedRef<IMediaTextureSample, ESPMode::ThreadSafe>& InSample) override
		{
			return true;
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

	private:
		std::atomic<uint32> FlushCount = 0;
	};

	/**
	 * Closes media players once their open has ended. Closing a player whose open is in progress can block until the open
	 * ends, or for ever (WmfMedia), so a probe that stops early hands its player over.
	 */
	class FPlayerCloser
	{
	public:
		static FPlayerCloser& Get()
		{
			static FPlayerCloser Instance;
			return Instance;
		}

		void CloseWhenOpenEnds(UMediaPlayer& InMediaPlayer)
		{
			Players.Emplace(&InMediaPlayer);
			if (!TickerHandle.IsValid())
			{
				TickerHandle = FTSTicker::GetCoreTicker().AddTicker(TEXT("TmvMediaSourceProbePlayerCloser"), 0.0f, [this](float)
				{
					return Tick();
				});
				EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddRaw(this, &FPlayerCloser::Release);
			}
		}

	private:
		bool Tick()
		{
			Players.RemoveAll([](const TStrongObjectPtr<UMediaPlayer>& InMediaPlayer)
			{
				if (InMediaPlayer && InMediaPlayer->IsPreparing())
				{
					return false;
				}
				if (InMediaPlayer)
				{
					InMediaPlayer->Close();
				}
				return true;
			});
			if (!Players.IsEmpty())
			{
				return true;
			}
			// Returning false removes the ticker.
			TickerHandle.Reset();
			FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
			EnginePreExitHandle.Reset();
			return false;
		}

		/** Lets the players go at engine exit, still opening or not. */
		void Release()
		{
			Players.Empty();
			FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
			TickerHandle.Reset();
			FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
			EnginePreExitHandle.Reset();
		}

		TArray<TStrongObjectPtr<UMediaPlayer>> Players;
		FTSTicker::FDelegateHandle TickerHandle;
		FDelegateHandle EnginePreExitHandle;
	};
}

bool UTmvMediaSourceProbe::Open(UMediaSource* InMediaSource, FName InPlayerName, float InTimeoutSeconds)
{
	Close();
	FrameRate.Reset();
	PlayerName = NAME_None;
	bIsDone = false;
	TimeRemaining = InTimeoutSeconds;

	if (!InMediaSource)
	{
		return false;
	}

	MediaPlayer = NewObject<UMediaPlayer>(this, NAME_None, RF_Transient);
	MediaPlayer->PlayOnOpen = false;
	MediaPlayer->SetLooping(false);
	MediaPlayer->SetDesiredPlayerName(InPlayerName);
	VideoSampleSink = MakeShared<UE::TmvMedia::Private::FDiscardingVideoSampleSink, ESPMode::ThreadSafe>();
	MediaPlayer->GetPlayerFacade()->AddVideoSampleSink(VideoSampleSink.ToSharedRef());

	FMediaPlayerOptions Options;
	Options.SetAllAsOptional();
	Options.PlayOnOpen = EMediaPlayerOptionBooleanOverride::Disabled;
	Options.Loop = EMediaPlayerOptionBooleanOverride::Disabled;
	Options.Tracks.Audio = -1;
	// Only the stream information is needed: no pre-caching, and no image data kept in the global cache.
	Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::Environment(), MediaPlayerOptionValues::Environment_Preview());
	Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheEnabled(), FVariant(true));
	Options.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ImgMediaSmartCacheTimeToLookAhead(), FVariant(0.0f));

	if (!MediaPlayer->OpenSourceWithOptions(InMediaSource, Options))
	{
		Close();
		return false;
	}
	return true;
}

bool UTmvMediaSourceProbe::Tick(float InDeltaTime)
{
	if (bIsDone)
	{
		return true;
	}

	// The player reports the video track once the media is open. If it selected no track format, the first one is the one
	// it would select. A player can list a track before its open has finished, and then fail to play it: the rate counts
	// once the open has succeeded.
	const bool bHasError = !MediaPlayer || MediaPlayer->HasError();
	float PlayerFrameRate = 0.0f;
	if (!bHasError && MediaPlayer->GetNumTracks(EMediaPlayerTrack::Video) > 0)
	{
		const int32 TrackIndex = FMath::Max(MediaPlayer->GetSelectedTrack(EMediaPlayerTrack::Video), 0);
		const int32 FormatIndex = FMath::Max(MediaPlayer->GetTrackFormat(EMediaPlayerTrack::Video, TrackIndex), 0);
		PlayerFrameRate = MediaPlayer->GetVideoTrackFrameRate(TrackIndex, FormatIndex);
	}
	if (!bHasError && (PlayerFrameRate <= 0.0f || !MediaPlayer->IsReady()))
	{
		TimeRemaining -= InDeltaTime;
		if (TimeRemaining > 0.0f)
		{
			return false;
		}
		UE_LOGF(LogTmvMedia, Warning, "Media source probe: \"%ls\" did not open in time.", *MediaPlayer->GetUrl());
	}
	if (!bHasError && PlayerFrameRate > 0.0f && MediaPlayer->IsReady())
	{
		FrameRate = UE::TmvMedia::TimeUtils::GetFrameRate(PlayerFrameRate);
	}

	bIsDone = true;
	PlayerName = MediaPlayer ? MediaPlayer->GetPlayerName() : NAME_None;
	Close();
	return true;
}

void UTmvMediaSourceProbe::Close()
{
	if (MediaPlayer)
	{
		if (MediaPlayer->IsPreparing())
		{
			UE::TmvMedia::Private::FPlayerCloser::Get().CloseWhenOpenEnds(*MediaPlayer);
		}
		else
		{
			MediaPlayer->Close();
		}
		MediaPlayer = nullptr;
	}
	VideoSampleSink.Reset();
}
