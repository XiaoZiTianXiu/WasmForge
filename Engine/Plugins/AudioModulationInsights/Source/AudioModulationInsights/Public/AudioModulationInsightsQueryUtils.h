// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioModulationInsightsQueryTypes.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

#define UE_API AUDIOMODULATIONINSIGHTS_API

// Modulator query logic over plain data, shared by the provider and the tests.
namespace AudioModulationInsights::Queries
{
	// Applies the modulator filter on top of MatchesFilter: ModulatorTypes and ModulatorIds are exact matches.
	UE_API bool MatchesModulatorFilter(const FAudioModulationInsightsModulatorFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const int64 InModulatorId, const EAudioModulationInsightsModulatorType InModulatorType);
} // namespace AudioModulationInsights::Queries

#undef UE_API
