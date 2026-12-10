// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioModulationInsightsQueryUtils.h"

#include "Queries/AudioInsightsQueryUtils.h"

namespace AudioModulationInsights::Queries
{
	bool MatchesModulatorFilter(const FAudioModulationInsightsModulatorFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const int64 InModulatorId, const EAudioModulationInsightsModulatorType InModulatorType)
	{
		const bool bMatchesModulatorType = InFilter.ModulatorTypes.IsEmpty() || InFilter.ModulatorTypes.Contains(InModulatorType);
		const bool bMatchesModulatorId   = InFilter.ModulatorIds.IsEmpty()   || InFilter.ModulatorIds.Contains(InModulatorId);

		return bMatchesModulatorType && bMatchesModulatorId && UE::Audio::Insights::Queries::MatchesFilter(InFilter, InAssetPath, InDisplayName);
	}
} // namespace AudioModulationInsights::Queries
