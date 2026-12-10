// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioModulationInsightsQueryLibrary.h"

#include "AudioInsightsQuerySubsystem.h"
#include "AudioModulationInsightsQueries.h"
#include "Kismet/KismetSystemLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioModulationInsightsQueryLibrary)

namespace AudioModulationInsightsQueryLibraryPrivate
{
	// Blueprint can pass a null subsystem; Python always calls these on a valid one.
	bool RequireSubsystem(const UAudioInsightsQuerySubsystem* InSubsystem)
	{
		if (InSubsystem == nullptr)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Subsystem must be the Audio Insights query subsystem, not null."));

			return false;
		}

		return true;
	}
} // namespace AudioModulationInsightsQueryLibraryPrivate

TArray<FAudioModulationInsightsModulator> UAudioModulationInsightsQueryLibrary::FindModulators(UAudioInsightsQuerySubsystem* Subsystem, const FAudioModulationInsightsModulatorFilter& Filter)
{
	using namespace AudioModulationInsightsQueryLibraryPrivate;

	if (!RequireSubsystem(Subsystem) || !Subsystem->RequireKnownDevice(Filter.DeviceId) || !Subsystem->RequireAnalysisActive())
	{
		return {};
	}

	return AudioModulationInsights::Queries::FindModulators(Filter);
}

TArray<FAudioInsightsHistorySeries> UAudioModulationInsightsQueryLibrary::GetModulatorHistory(UAudioInsightsQuerySubsystem* Subsystem, const FAudioModulationInsightsModulatorFilter& Filter, const TArray<EAudioModulationInsightsModulatorParameter>& Parameters, double StartTime, double EndTime)
{
	using namespace AudioModulationInsightsQueryLibraryPrivate;

	if (!RequireSubsystem(Subsystem) || !Subsystem->RequireTimeRange(StartTime, EndTime) || !Subsystem->RequireDeviceIdInRange(Filter.DeviceId) || !Subsystem->RequireAnalysisActive())
	{
		return {};
	}

	return AudioModulationInsights::Queries::GetModulatorHistory(Filter, Parameters, StartTime, EndTime);
}
