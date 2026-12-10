// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioModulationInsightsQueryTypes.h"
#include "Containers/Array.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Queries/AudioInsightsQueryTypes.h"

#include "AudioModulationInsightsQueryLibrary.generated.h"

class UAudioInsightsQuerySubsystem;

// Modulation queries attached to UAudioInsightsQuerySubsystem as ScriptMethods, so Python calls them on the subsystem like its own queries.
// They raise the same script errors as the subsystem: reversed time range, unknown device, analysis not running.
UCLASS()
class UAudioModulationInsightsQueryLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Latest values of the active modulators the filter matches. An empty filter returns every active modulator.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries|Modulation", meta = (ScriptMethod))
	static TArray<FAudioModulationInsightsModulator> FindModulators(UAudioInsightsQuerySubsystem* Subsystem, const FAudioModulationInsightsModulatorFilter& Filter);

	// One series per matched modulator and parameter between StartTime and EndTime, read from the cache. Covers modulators deactivated within the window.
	UFUNCTION(BlueprintCallable, Category = "Audio Insights|Queries|Modulation", meta = (ScriptMethod))
	static TArray<FAudioInsightsHistorySeries> GetModulatorHistory(UAudioInsightsQuerySubsystem* Subsystem, const FAudioModulationInsightsModulatorFilter& Filter, const TArray<EAudioModulationInsightsModulatorParameter>& Parameters, double StartTime, double EndTime);
};
