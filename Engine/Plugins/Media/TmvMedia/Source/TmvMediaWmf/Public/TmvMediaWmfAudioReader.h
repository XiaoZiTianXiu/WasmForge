// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Timespan.h"

#define UE_API TMVMEDIAWMF_API

namespace UE::TmvMedia::Wmf
{
	/** Interleaved 16-bit PCM. */
	struct FAudioPcm
	{
		TArray<int16> Samples;
		uint32 SampleRate = 0;
		uint16 NumChannels = 0;

		int64 GetNumFrames() const
		{
			return NumChannels > 0 ? Samples.Num() / NumChannels : 0;
		}
	};

	/** Outcome of reading a file's audio. */
	enum class EAudioReadResult : uint8
	{
		/** The file's first audio track was decoded. */
		Read,
		/** The file has no audio track. */
		NoAudio,
		/** The file has an audio track Media Foundation could not decode, or could not be opened. */
		Failed,
	};

	/**
	 * Decodes the first audio track of a media file, from InStart for InDuration (zero: to the end), with Media
	 * Foundation. Sample-accurate at both ends; audio that starts after InStart is preceded by silence, so the PCM's
	 * first sample always plays at InStart. Must run on a thread that initialized COM and Media Foundation.
	 */
	UE_API EAudioReadResult ReadAudioPcm(const FString& InFilename, const FTimespan& InStart, const FTimespan& InDuration, FAudioPcm& OutPcm, FString& OutError);

	/**
	 * Conforms PCM to what the AAC encoder takes: 44.1 or 48 kHz, and 1, 2 or 6 channels. Other rates are resampled to
	 * 48 kHz; other channel counts are mixed down to stereo.
	 */
	UE_API void ConformForAac(FAudioPcm& InOutPcm);

	/**
	 * Decodes the first audio track of a media file as ReadAudioPcm does and writes it to InOutput as a 16-bit PCM WAV, at
	 * the track's own rate and channel count. Starts COM and Media Foundation on the calling thread: call it from a worker,
	 * as it reads the whole track.
	 */
	UE_API EAudioReadResult WriteAudioWav(const FString& InSource, const FTimespan& InStart, const FTimespan& InDuration, const FString& InOutput, FString& OutError);
}

#undef UE_API
