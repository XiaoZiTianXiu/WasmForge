// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaHelpers.h"

#include "HAL/PlatformProperties.h"
#include "IMediaControls.h"
#include "IMediaEventSink.h"
#include "IMediaModule.h"
#include "IMediaPlayerFactory.h"
#include "IMediaTracks.h"
#include "Math/UnrealMathUtility.h"
#include "UObject/NameTypes.h"


namespace MediaUtils
{
	TArray<FMediaPlayerFactoryPlayability> RankPlayerFactories(
		const IMediaModule& MediaModule,
		const FString& Url,
		const IMediaOptions* Options,
		bool bCollectMessages)
	{
		const FString RunningPlatformName(FPlatformProperties::IniPlatformName());
		const TArray<IMediaPlayerFactory*>& PlayerFactories = MediaModule.GetPlayerFactories();

		TArray<FMediaPlayerFactoryPlayability> Unranked;
		Unranked.Reserve(PlayerFactories.Num());

		// Full-text names: an FName comparison would order numeric suffixes differently and change which player opens.
		TArray<FString> PlayerNames;
		PlayerNames.Reserve(PlayerFactories.Num());

		for (IMediaPlayerFactory* Factory : PlayerFactories)
		{
			PlayerNames.Add(Factory->GetPlayerName().ToString());

			FMediaPlayerFactoryPlayability& Playability = Unranked.Emplace_GetRef();
			Playability.Factory = Factory;
			Playability.bSupportsRunningPlatform = Factory->SupportsPlatform(RunningPlatformName);

			if (Playability.bSupportsRunningPlatform)
			{
				Playability.ConfidenceScore = FMath::Max(0, Factory->GetPlayabilityConfidenceScore(Url, Options,
					bCollectMessages ? &Playability.Warnings : nullptr,
					bCollectMessages ? &Playability.Errors : nullptr));
			}
		}

		TArray<int32> Order;
		Order.Reserve(Unranked.Num());
		for (int32 Index = 0; Index < Unranked.Num(); ++Index)
		{
			Order.Add(Index);
		}

		Order.StableSort([&Unranked, &PlayerNames](int32 A, int32 B)
		{
			if (Unranked[A].ConfidenceScore == Unranked[B].ConfidenceScore)
			{
				return PlayerNames[A] < PlayerNames[B];
			}
			return Unranked[A].ConfidenceScore > Unranked[B].ConfidenceScore;
		});

		TArray<FMediaPlayerFactoryPlayability> Ranked;
		Ranked.Reserve(Unranked.Num());
		for (int32 Index : Order)
		{
			Ranked.Add(MoveTemp(Unranked[Index]));
		}

		return Ranked;
	}


	FString EventToString(EMediaEvent Event)
	{
		switch (Event)
		{
		case EMediaEvent::MediaBuffering: return TEXT("MediaBuffering");
		case EMediaEvent::MediaBufferingComplete: return TEXT("MediaBufferingComplete");
		case EMediaEvent::MediaClosed: return TEXT("MediaClosed");
		case EMediaEvent::MediaConnecting: return TEXT("MediaConnecting");
		case EMediaEvent::MediaOpened: return TEXT("MediaOpened");
		case EMediaEvent::MediaOpenFailed: return TEXT("MediaOpenFailed");
		case EMediaEvent::PlaybackEndReached: return TEXT("PlaybackEndReached");
		case EMediaEvent::PlaybackResumed: return TEXT("PlaybackResumed");
		case EMediaEvent::PlaybackSuspended: return TEXT("PlaybackSuspended");
		case EMediaEvent::SeekCompleted: return TEXT("SeekCompleted");
		case EMediaEvent::TracksChanged: return TEXT("TracksChanged");
		case EMediaEvent::MetadataChanged: return TEXT("MetadataChanged");

		case EMediaEvent::Internal_PurgeVideoSamplesHint: return TEXT("Internal: PurgeVideoSamplesHint");
		case EMediaEvent::Internal_VideoSamplesAvailable: return TEXT("Internal: VideoSamplesAvailable");
		case EMediaEvent::Internal_VideoSamplesUnavailable: return TEXT("Internal: VideoSamplesUnavailable");
		case EMediaEvent::Internal_AudioSamplesAvailable: return TEXT("Internal: AudioSamplesAvailable");
		case EMediaEvent::Internal_AudioSamplesUnavailable: return TEXT("Internal: AudioSamplesUnavailable");
		case EMediaEvent::Internal_RequestVideoSampleRefresh: return TEXT("Internal: RequestVideoSampleRefresh");


		// no default case; all cases must be implemented!
		}

		return TEXT("Unknown");
	}


	FString StateToString(EMediaState State)
	{
		switch (State)
		{
		case EMediaState::Closed: return TEXT("Closed");
		case EMediaState::Error: return TEXT("Error");
		case EMediaState::Paused: return TEXT("Paused");
		case EMediaState::Playing: return TEXT("Playing");
		case EMediaState::Preparing: return TEXT("Preparing");
		case EMediaState::Stopped: return TEXT("Stopped");

		// no default case; all cases must be implemented!
		}

		return TEXT("Unknown");
	}


	FString TrackTypeToString(EMediaTrackType TrackType)
	{
		switch (TrackType)
		{
		case EMediaTrackType::Audio: return TEXT("Audio");
		case EMediaTrackType::Caption: return TEXT("Caption");
		case EMediaTrackType::Metadata: return TEXT("Metadata");
		case EMediaTrackType::Script: return TEXT("Script");
		case EMediaTrackType::Subtitle: return TEXT("Subtitle");
		case EMediaTrackType::Text: return TEXT("Text");
		case EMediaTrackType::Video: return TEXT("Video");

		// no default case; all cases must be implemented!
		}

		return TEXT("Unknown");
	}
}
