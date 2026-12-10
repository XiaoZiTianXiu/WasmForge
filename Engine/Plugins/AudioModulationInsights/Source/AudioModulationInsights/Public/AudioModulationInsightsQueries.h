// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioModulationInsightsQueryTypes.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Queries/AudioInsightsQueryTypes.h"

#define UE_API AUDIOMODULATIONINSIGHTS_API

// Query functions over the data the modulation providers hold. All timestamps are trace seconds. Game thread only.
// An empty result means nothing matched; these functions never raise or log for that.
namespace AudioModulationInsights::Queries
{
	// Latest values of the active modulators InFilter matches.
	UE_API TArray<FAudioModulationInsightsModulator> FindModulators(const FAudioModulationInsightsModulatorFilter& InFilter);

	// One series per matched modulator and parameter between InStartTime and InEndTime, including modulators deactivated within the window.
	UE_API TArray<FAudioInsightsHistorySeries> GetModulatorHistory(const FAudioModulationInsightsModulatorFilter& InFilter, TConstArrayView<EAudioModulationInsightsModulatorParameter> InParameters, const double InStartTime, const double InEndTime);
} // namespace AudioModulationInsights::Queries

#undef UE_API
