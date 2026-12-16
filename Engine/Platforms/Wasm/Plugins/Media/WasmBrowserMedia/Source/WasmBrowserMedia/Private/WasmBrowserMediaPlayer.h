// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IMediaCache.h"
#include "IMediaControls.h"
#include "IMediaEventSink.h"
#include "IMediaPlayer.h"
#include "IMediaTracks.h"
#include "IMediaView.h"
#include "MediaSamples.h"

/**
 * Clean-room browser HTML5 <video> media player for UE 5.9 Wasm.
 * Proxies DOM interactions to the browser main thread via Emscripten's system proxy queue
 * and feeds decoded RGBA8 frames into UE's standard FMediaSamples pipeline.
 */
class FWasmBrowserMediaPlayer final
	: public IMediaPlayer
	, protected IMediaCache
	, protected IMediaControls
	, protected IMediaTracks
	, protected IMediaView
{
public:
	explicit FWasmBrowserMediaPlayer(IMediaEventSink& InEventSink);
	virtual ~FWasmBrowserMediaPlayer() override;

	//~ IMediaPlayer interface
	virtual void Close() override;
	virtual IMediaCache& GetCache() override { return *this; }
	virtual IMediaControls& GetControls() override { return *this; }
	virtual FString GetInfo() const override;
	virtual FGuid GetPlayerPluginGUID() const override;
	virtual IMediaSamples& GetSamples() override { return Samples; }
	virtual FString GetStats() const override;
	virtual IMediaTracks& GetTracks() override { return *this; }
	virtual FString GetUrl() const override { return CurrentUrl; }
	virtual IMediaView& GetView() override { return *this; }
	virtual bool Open(const FString& Url, const IMediaOptions* Options) override;
	virtual bool Open(const TSharedRef<FArchive, ESPMode::ThreadSafe>& Archive, const FString& OriginalUrl, const IMediaOptions* Options) override;
	virtual bool SetNativeVolume(float Volume) override;
	virtual void TickFetch(FTimespan DeltaTime, FTimespan Timecode) override;
	virtual void TickInput(FTimespan DeltaTime, FTimespan Timecode) override;

protected:
	//~ IMediaControls interface
	virtual bool CanControl(EMediaControl Control) const override;
	virtual FTimespan GetDuration() const override;
	virtual float GetRate() const override;
	virtual EMediaState GetState() const override;
	virtual EMediaStatus GetStatus() const override;
	virtual TRangeSet<float> GetSupportedRates(EMediaRateThinning Thinning) const override;
	virtual FTimespan GetTime() const override;
	virtual bool IsLooping() const override;
	virtual bool Seek(const FTimespan& Time) override;
	virtual bool SetLooping(bool Looping) override;
	virtual bool SetRate(float Rate) override;

	//~ IMediaTracks interface
	virtual bool GetAudioTrackFormat(int32 TrackIndex, int32 FormatIndex, FMediaAudioTrackFormat& OutFormat) const override;
	virtual int32 GetNumTracks(EMediaTrackType TrackType) const override;
	virtual int32 GetNumTrackFormats(EMediaTrackType TrackType, int32 TrackIndex) const override;
	virtual int32 GetSelectedTrack(EMediaTrackType TrackType) const override;
	virtual FText GetTrackDisplayName(EMediaTrackType TrackType, int32 TrackIndex) const override;
	virtual int32 GetTrackFormat(EMediaTrackType TrackType, int32 TrackIndex) const override;
	virtual FString GetTrackLanguage(EMediaTrackType TrackType, int32 TrackIndex) const override;
	virtual FString GetTrackName(EMediaTrackType TrackType, int32 TrackIndex) const override;
	virtual bool GetVideoTrackFormat(int32 TrackIndex, int32 FormatIndex, FMediaVideoTrackFormat& OutFormat) const override;
	virtual bool SelectTrack(EMediaTrackType TrackType, int32 TrackIndex) override;
	virtual bool SetTrackFormat(EMediaTrackType TrackType, int32 TrackIndex, int32 FormatIndex) override;

private:
	FString ResolveBrowserUrl(const FString& RawUrl) const;
	void PollBrowserState();
	void PullDecodedVideoFrame();

	IMediaEventSink& EventSink;
	FMediaSamples Samples;

	int32 PlayerHandle = 0;
	FString CurrentUrl;
	FString ResolvedUrl;

	EMediaState CurrentState = EMediaState::Closed;
	EMediaStatus CurrentStatus = EMediaStatus::None;
	FIntPoint VideoDim = FIntPoint::ZeroValue;
	double DurationSeconds = 0.0;
	double CurrentTimeSeconds = 0.0;
	float PlaybackRate = 0.0f;
	float NativeVolume = 0.0f;
	bool bLooping = false;
	bool bHasVideoTrack = false;
	bool bHasAudioTrack = false;
	bool bLoggedCorsWarning = false;
	int32 SelectedVideoTrack = INDEX_NONE;
	int32 SelectedAudioTrack = INDEX_NONE;
	uint32 LastDeliveredFrameSeq = 0;
	uint32 LastDeliveredEventMask = 0;
	TArray<uint8> ScratchPixelBuffer;
};
