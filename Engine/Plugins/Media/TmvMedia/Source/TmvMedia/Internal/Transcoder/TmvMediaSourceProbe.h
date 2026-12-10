// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/FrameRate.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "TmvMediaSourceProbe.generated.h"

#define UE_API TMVMEDIA_API

class IMediaTextureSample;
template <typename SampleType> class TMediaSampleSink;
class UMediaPlayer;
class UMediaSource;

/**
 * Opens a media source in a media player to read what the player reports about it, such as the frame rate it plays the
 * video at. The transcoder then doesn't depend on how each player or format states it.
 * Open it, then tick it on the game thread until it is done.
 */
UCLASS(MinimalAPI, Transient)
class UTmvMediaSourceProbe : public UObject
{
	GENERATED_BODY()
public:
	/**
	 * Starts opening the media source, with the media player named InPlayerName if set (e.g. "ElectraPlayer", "ImgMedia"),
	 * else with the one the media framework picks for it. Returns false if the player can't open it.
	 */
	UE_API bool Open(UMediaSource* InMediaSource, FName InPlayerName = NAME_None, float InTimeoutSeconds = 30.0f);

	/** Polls the player. Returns true once the probe is done: the frame rate is known, the player failed, or it timed out. */
	UE_API bool Tick(float InDeltaTime);

	/** Frame rate the player plays the video at; unset until the probe is done, or if the player couldn't tell. */
	TOptional<FFrameRate> GetFrameRate() const
	{
		return FrameRate;
	}

	/** Name of the media player that opened the source, once the probe is done; none if no player opened it. */
	FName GetPlayerName() const
	{
		return PlayerName;
	}

	/** Closes the player. */
	UE_API void Close();

private:
	UPROPERTY()
	TObjectPtr<UMediaPlayer> MediaPlayer;

	/** Takes the player's video samples, as some players report their video track only once samples flow to a sink. */
	TSharedPtr<TMediaSampleSink<IMediaTextureSample>, ESPMode::ThreadSafe> VideoSampleSink;

	TOptional<FFrameRate> FrameRate;

	FName PlayerName;

	float TimeRemaining = 0.0f;

	bool bIsDone = false;
};

#undef UE_API
