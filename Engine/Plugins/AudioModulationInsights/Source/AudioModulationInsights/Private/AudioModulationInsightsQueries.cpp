// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioModulationInsightsQueries.h"

#include "AudioInsightsTraceModule.h"
#include "CoreGlobals.h"
#include "IAudioInsightsModule.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Providers/AudioModulationTraceProvider.h"
#include "Queries/AudioInsightsQueryUtils.h"
#include "Templates/SharedPointer.h"

namespace AudioModulationInsights::QueriesPrivate
{
	// Null until Audio Insights and the modulation dashboards that create the providers exist, and always in commandlets,
	// where Audio Insights creates no trace module.
	template <typename ProviderType>
	TSharedPtr<const ProviderType> FindProvider()
	{
		if (!IAudioInsightsModule::IsModuleLoaded() || IsRunningCommandlet())
		{
			return nullptr;
		}

		const UE::Audio::Insights::FTraceModule& TraceModule = static_cast<const UE::Audio::Insights::FTraceModule&>(IAudioInsightsModule::GetChecked().GetTraceModule());

		return TraceModule.FindAudioTraceProvider<ProviderType>();
	}
} // namespace AudioModulationInsights::QueriesPrivate

namespace AudioModulationInsights::Queries
{
	TArray<FAudioModulationInsightsModulator> FindModulators(const FAudioModulationInsightsModulatorFilter& InFilter)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(AudioModulationInsights::Queries::FindModulators);

		const TSharedPtr<const FAudioModulationTraceProvider> ModulatorProvider = FindProvider<FAudioModulationTraceProvider>();
		if (!ModulatorProvider.IsValid())
		{
			return {};
		}

		return ModulatorProvider->Find(InFilter);
	}

	TArray<FAudioInsightsHistorySeries> GetModulatorHistory(const FAudioModulationInsightsModulatorFilter& InFilter, TConstArrayView<EAudioModulationInsightsModulatorParameter> InParameters, const double InStartTime, const double InEndTime)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(AudioModulationInsights::Queries::GetModulatorHistory);

		if (!UE::Audio::Insights::Queries::IsAudioDeviceIdInRange(InFilter.DeviceId))
		{
			return {};
		}

		const TSharedPtr<const FAudioModulationTraceProvider> ModulatorProvider = FindProvider<FAudioModulationTraceProvider>();
		if (!ModulatorProvider.IsValid())
		{
			return {};
		}

		return ModulatorProvider->GetHistory(InFilter, InParameters, InStartTime, InEndTime);
	}
} // namespace AudioModulationInsights::Queries
