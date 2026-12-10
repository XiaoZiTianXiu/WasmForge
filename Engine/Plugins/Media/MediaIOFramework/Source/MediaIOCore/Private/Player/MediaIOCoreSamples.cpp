// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaIOCoreSamples.h"

#include "IMediaAudioSample.h"
#include "IMediaBinarySample.h"
#include "IMediaOverlaySample.h"
#include "IMediaTextureSample.h"


FMediaIOCoreSamples::FMediaIOCoreSamples()
	: VideoSamples("Video")
	, AudioSamples("Audio")
	, MetadataSamples("Metadata")
	, SubtitleSamples("Subtitles")
	, CaptionSamples("Caption")
{

}

void FMediaIOCoreSamples::CacheSamplesState(FTimespan PlayerTime)
{
	VideoSamples.CacheState(PlayerTime);
	AudioSamples.CacheState(PlayerTime);
	MetadataSamples.CacheState(PlayerTime);
	SubtitleSamples.CacheState(PlayerTime);
	CaptionSamples.CacheState(PlayerTime);
}

void FMediaIOCoreSamples::EnableTimedDataChannels(ITimedDataInput* Input, EMediaIOSampleType SampleTypes)
{
	VideoSamples.EnableChannel(Input,  EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Video));
	AudioSamples.EnableChannel(Input, EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Audio));
	MetadataSamples.EnableChannel(Input, EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Metadata));
	SubtitleSamples.EnableChannel(Input, EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Subtitles));
	CaptionSamples.EnableChannel(Input, EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Caption));
}

bool FMediaIOCoreSamples::IsTimedDataChannelEnabled(EMediaIOSampleType SampleTypes) const
{
	return (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Video) && VideoSamples.IsChannelEnabled())
		|| (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Audio) && AudioSamples.IsChannelEnabled())
		|| (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Metadata) && MetadataSamples.IsChannelEnabled())
		|| (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Subtitles) && SubtitleSamples.IsChannelEnabled())
		|| (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Caption) && CaptionSamples.IsChannelEnabled());
}

void FMediaIOCoreSamples::FlushSampleTypes(EMediaIOSampleType SampleTypes)
{
	if (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Video))
	{
		VideoSamples.FlushSamples();
	}
	if (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Audio))
	{
		AudioSamples.FlushSamples();
	}
	if (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Metadata))
	{
		MetadataSamples.FlushSamples();
	}
	if (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Subtitles))
	{
		SubtitleSamples.FlushSamples();
	}
	if (EnumHasAnyFlags(SampleTypes, EMediaIOSampleType::Caption))
	{
		CaptionSamples.FlushSamples();
	}
}

void FMediaIOCoreSamples::InitializeVideoBuffer(const FMediaIOSamplingSettings& InSettings)
{
	VideoSamples.UpdateSettings(InSettings);
}

void FMediaIOCoreSamples::InitializeAudioBuffer(const FMediaIOSamplingSettings& InSettings)
{
	AudioSamples.UpdateSettings(InSettings);
}

void FMediaIOCoreSamples::InitializeMetadataBuffer(const FMediaIOSamplingSettings& InSettings)
{
	MetadataSamples.UpdateSettings(InSettings);
}

void FMediaIOCoreSamples::InitializeSubtitlesBuffer(const FMediaIOSamplingSettings& InSettings)
{
	SubtitleSamples.UpdateSettings(InSettings);
}

void FMediaIOCoreSamples::InitializeCaptionBuffer(const FMediaIOSamplingSettings& InSettings)
{
	CaptionSamples.UpdateSettings(InSettings);
}


/* IMediaSamples interface
*****************************************************************************/

bool FMediaIOCoreSamples::FetchAudio(TRange<FTimespan> TimeRange, TSharedPtr<IMediaAudioSample, ESPMode::ThreadSafe>& OutSample)
{
	return AudioSamples.FetchSample(TimeRange, OutSample);
}


bool FMediaIOCoreSamples::FetchCaption(TRange<FTimespan> TimeRange, TSharedPtr<IMediaOverlaySample, ESPMode::ThreadSafe>& OutSample)
{
	return CaptionSamples.FetchSample(TimeRange, OutSample);
}


bool FMediaIOCoreSamples::FetchMetadata(TRange<FTimespan> TimeRange, TSharedPtr<IMediaBinarySample, ESPMode::ThreadSafe>& OutSample)
{
	return MetadataSamples.FetchSample(TimeRange, OutSample);
}


bool FMediaIOCoreSamples::FetchSubtitle(TRange<FTimespan> TimeRange, TSharedPtr<IMediaOverlaySample, ESPMode::ThreadSafe>& OutSample)
{
	return SubtitleSamples.FetchSample(TimeRange, OutSample);
}


bool FMediaIOCoreSamples::FetchVideo(TRange<FTimespan> TimeRange, TSharedPtr<IMediaTextureSample, ESPMode::ThreadSafe>& OutSample)
{
	return VideoSamples.FetchSample(TimeRange, OutSample);
}


void FMediaIOCoreSamples::FlushSamples()
{
	AudioSamples.FlushSamples();
	CaptionSamples.FlushSamples();
	MetadataSamples.FlushSamples();
	SubtitleSamples.FlushSamples();
	VideoSamples.FlushSamples();
}

bool FMediaIOCoreSamples::PeekVideoSampleTime(FMediaTimeStamp & TimeStamp)
{
	// player does not support v2 timing control at this point -> no need for this method, yet
	return false;
}

void FMediaIOCoreSamples::SetSampleBufferSize(int32 BufferSize)
{
	AudioSamples.SetDataBufferSize(BufferSize);
	CaptionSamples.SetDataBufferSize(BufferSize);
	MetadataSamples.SetDataBufferSize(BufferSize);
	SubtitleSamples.SetDataBufferSize(BufferSize);
	VideoSamples.SetDataBufferSize(BufferSize);
}
