// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "DSP/AlignedBuffer.h"

#define UE_API WAVEFORMTRANSFORMATIONS_API

namespace WaveformAudioAnalysis
{
	// Highest RMS envelope value as a linear amplitude (not dB, unlike the functions below).
	// Returns 0 if the RMS stays below -70 dBFS or the analysis fails.
	UE_API float GetRMSPeak(const Audio::FAlignedFloatBuffer& InputAudio, float SampleRate, int32 NumChannels);

	UE_API float GetLoudnessPeak(const Audio::FAlignedFloatBuffer& InputAudio, float SampleRate, int32 NumChannels);

	UE_API float GetPeakSampleValue(const Audio::FAlignedFloatBuffer& InputAudio);

	// Gated Loudness K-Weighted relative to Full Scale (Not-Real-Time)
	// ChannelWeights is each interleaved channel's loudness weight. If it's empty or doesn't match NumChannels, or
	// au.Loudness.WeightChannelsBySourceLayout is off, channels are weighed in the mixer's channel order.
	UE_API float GetLUFS(const Audio::FAlignedFloatBuffer& InputAudio, float SampleRate, int32 NumChannels, TConstArrayView<float> ChannelWeights = {});
}

#undef UE_API