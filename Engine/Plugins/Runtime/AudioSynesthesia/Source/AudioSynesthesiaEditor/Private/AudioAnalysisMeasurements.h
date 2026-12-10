// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <atomic>

#include "Audio/AudioSpeakers.h"
#include "Containers/ArrayView.h"

struct FAudioAnalysisReport;
struct FAudioAnalysisSettings;
struct FAudioDifferenceReport;
struct FAudioDifferenceSettings;
namespace Audio { class FOnsetNRTSettings; }

namespace Audio::AnalysisSubsystem
{
	/**
	 * Measures interleaved float audio into OutReport, leaving Sound and bRendered to the caller. ChannelOrder gives each
	 * channel's speaker, which sets its BS.1770 weight and its name. bIsFirstOrderAmbisonic, which needs four channels,
	 * instead names them W, Y, Z and X and measures loudness on W alone (ChannelUtils::GetFirstOrderAmbisonicChannelWeights).
	 * OnsetSettings is required when Settings.bAnalyzeOnsets is set. Safe to call off the game thread. Returns false, with
	 * OutReport incomplete, once bCanceled is set.
	 */
	bool Analyze(
		TConstArrayView<float> Interleaved,
		const float SampleRate,
		TConstArrayView<EAudioSpeakers> ChannelOrder,
		const bool bIsFirstOrderAmbisonic,
		const FAudioAnalysisSettings& Settings,
		const FOnsetNRTSettings* OnsetSettings,
		const std::atomic<bool>& bCanceled,
		FAudioAnalysisReport& OutReport);

	/**
	 * Measures Other minus Reference, both interleaved float audio with the channels of ChannelOrder, into OutReport,
	 * leaving the sounds to the caller. Channels are named as Analyze names them. Safe to call off the game thread.
	 * Returns false, with OutReport incomplete, once bCanceled is set.
	 */
	bool AnalyzeDifference(
		TConstArrayView<float> Reference,
		TConstArrayView<float> Other,
		const float SampleRate,
		TConstArrayView<EAudioSpeakers> ChannelOrder,
		const bool bIsFirstOrderAmbisonic,
		const FAudioDifferenceSettings& Settings,
		const std::atomic<bool>& bCanceled,
		FAudioDifferenceReport& OutReport);
}
