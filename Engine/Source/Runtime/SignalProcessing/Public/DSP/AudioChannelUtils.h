// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioMixerChannel.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"

#define UE_API SIGNALPROCESSING_API

namespace Audio::ChannelUtils
{	
	/** Helper function to get the channel map type at the given index. */
	UE_API bool GetChannelTypeAtIndex(const int32 Index, EAudioMixerChannel::Type& OutType);
	
	/** Helper function to get the channel weight given a channel type. */
	UE_API float GetChannelWeight(EAudioMixerChannel::Type InType);

	/** GetChannelWeight for each channel of a layout. */
	UE_API TArray<float> GetChannelWeights(TConstArrayView<EAudioMixerChannel::Type> InTypes);

	/** The mixer plays only first-order ambisonics, so only a four-channel sound flagged as ambisonics is one. */
	constexpr int32 NumFirstOrderAmbisonicChannels = 4;

	/**
	 * Loudness weights for first-order ambisonics in AmbiX (ACN) order W, Y, Z, X: W alone, so a sound reads the same
	 * from any direction. An engine convention, not a BS.1770 measurement: BS.1770 has no method for scene-based audio.
	 */
	UE_API TArray<float> GetFirstOrderAmbisonicChannelWeights();
} // namespace Audio::ChannelUtils

#undef UE_API
