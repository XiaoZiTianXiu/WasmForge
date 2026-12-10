// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Queries/AudioInsightsQueryTypes.h"

#define UE_API AUDIOINSIGHTS_API

// Query functions over the data this module's providers hold. All timestamps are trace seconds. Game thread only.
// An empty result means nothing matched; these functions never raise or log for that.
namespace UE::Audio::Insights::Queries
{
	UE_API FAudioInsightsTimeInfo GetTimeInfo();

	// Audio Insights bookmarks with InStartTime <= Time <= InEndTime, oldest first.
	UE_API TArray<FAudioInsightsBookmark> FindBookmarks(const double InStartTime, const double InEndTime);

	// Latest values of the playing sounds InFilter matches.
	UE_API TArray<FAudioInsightsSound> FindSounds(const FAudioInsightsSoundFilter& InFilter);

	// One series per matched sound and parameter between InStartTime and InEndTime, including sounds that stopped within the window.
	UE_API TArray<FAudioInsightsHistorySeries> GetSoundHistory(const FAudioInsightsSoundFilter& InFilter, TConstArrayView<EAudioInsightsSoundParameter> InParameters, const double InStartTime, const double InEndTime);

	// Latest values of the virtualized loops InFilter matches.
	UE_API TArray<FAudioInsightsVirtualLoop> FindVirtualLoops(const FAudioInsightsVirtualLoopFilter& InFilter);

	// One series per matched virtualized loop and parameter between InStartTime and InEndTime, including loops realized or stopped within the window.
	UE_API TArray<FAudioInsightsHistorySeries> GetVirtualLoopHistory(const FAudioInsightsVirtualLoopFilter& InFilter, TConstArrayView<EAudioInsightsVirtualLoopParameter> InParameters, const double InStartTime, const double InEndTime);

	// Latest values of the submixes InFilter matches.
	UE_API TArray<FAudioInsightsSubmix> FindSubmixes(const FAudioInsightsSubmixFilter& InFilter);

	// One series per matched submix and parameter between InStartTime and InEndTime, one per channel for Envelope.
	UE_API TArray<FAudioInsightsHistorySeries> GetSubmixHistory(const FAudioInsightsSubmixFilter& InFilter, TConstArrayView<EAudioInsightsSubmixParameter> InParameters, const double InStartTime, const double InEndTime);

	// Latest values of the audio buses InFilter matches.
	UE_API TArray<FAudioInsightsAudioBus> FindAudioBuses(const FAudioInsightsAudioBusFilter& InFilter);

	// One series per matched audio bus and parameter between InStartTime and InEndTime, one per channel for Envelope.
	UE_API TArray<FAudioInsightsHistorySeries> GetAudioBusHistory(const FAudioInsightsAudioBusFilter& InFilter, TConstArrayView<EAudioInsightsAudioBusParameter> InParameters, const double InStartTime, const double InEndTime);

	// Latest output loudness of the device InFilter selects, one result per measured main submix (normally one).
	UE_API TArray<FAudioInsightsOutputLoudness> FindOutputLoudness(const FAudioInsightsOutputLoudnessFilter& InFilter);

	// One series per measured main submix and parameter between InStartTime and InEndTime.
	UE_API TArray<FAudioInsightsHistorySeries> GetOutputLoudnessHistory(const FAudioInsightsOutputLoudnessFilter& InFilter, TConstArrayView<EAudioInsightsOutputLoudnessParameter> InParameters, const double InStartTime, const double InEndTime);

	// Event Log events InFilter matches with InStartTime <= Time <= InEndTime, oldest first.
	UE_API TArray<FAudioInsightsAudioEvent> FindAudioEvents(const FAudioInsightsAudioEventFilter& InFilter, const double InStartTime, const double InEndTime);

	// Signal flow nodes InFilter matches plus the nodes directly connected to them, with the connections that touch a matched node. An empty
	// filter returns the whole graph of the device.
	UE_API FAudioInsightsSignalFlowGraph FindSignalFlow(const FAudioInsightsSignalFlowFilter& InFilter);
} // namespace UE::Audio::Insights::Queries

#undef UE_API
