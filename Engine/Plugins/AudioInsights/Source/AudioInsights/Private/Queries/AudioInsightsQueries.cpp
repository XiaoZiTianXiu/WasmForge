// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Queries/AudioInsightsQueries.h"

#include "AudioInsightsModule.h"
#include "AudioInsightsTimingViewExtender.h"
#include "AudioInsightsTraceModule.h"
#include "Cache/AudioInsightsCacheManager.h"
#include "CoreGlobals.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Providers/AudioBusTraceProvider.h"
#include "Providers/AudioEventLogTraceProvider.h"
#include "Providers/BookmarkTraceProvider.h"
#include "Providers/OutputMeterTraceProvider.h"
#include "Providers/SignalFlowTraceProvider.h"
#include "Providers/SoundTraceProvider.h"
#include "Providers/SubmixTraceProvider.h"
#include "Providers/VirtualLoopTraceProvider.h"
#include "Queries/AudioInsightsQueryUtils.h"
#include "Templates/SharedPointer.h"

namespace UE::Audio::Insights::QueriesPrivate
{
	// Null until the module and its trace providers exist, and always in commandlets, where the module creates no trace module.
	template <typename ProviderType>
	TSharedPtr<const ProviderType> FindProvider()
	{
		FAudioInsightsModule* const AudioInsightsModule = FAudioInsightsModule::GetModulePtr();
		if (AudioInsightsModule == nullptr || IsRunningCommandlet())
		{
			return nullptr;
		}

		const FTraceModule& TraceModule = static_cast<const FTraceModule&>(AudioInsightsModule->GetTraceModule());

		return TraceModule.FindAudioTraceProvider<ProviderType>();
	}
} // namespace UE::Audio::Insights::QueriesPrivate

namespace UE::Audio::Insights::Queries
{
	FAudioInsightsTimeInfo GetTimeInfo()
	{
		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::GetTimeInfo);

		FAudioInsightsModule* const AudioInsightsModule = FAudioInsightsModule::GetModulePtr();
		
		// The module creates no cache in commandlets
		if (AudioInsightsModule == nullptr || IsRunningCommandlet())
		{
			return {};
		}

		const FAudioInsightsCacheManager& CacheManager = AudioInsightsModule->GetCacheManager();
		
		const bool bHasCachedData = CacheManager.GetNumUsedChunks() > 0u;

		return FAudioInsightsTimeInfo{
			.CacheStartTime = bHasCachedData ? CacheManager.GetCacheStartTimeStamp() : 0.0,
			.CacheEndTime   = bHasCachedData ? CacheManager.GetCacheEndTimeStamp() : 0.0,
			.bIsCachePaused = AudioInsightsModule->GetTimingViewExtender().GetMessageCacheAndProcessingStatus() != ECacheAndProcess::Latest,
			.bHasCachedData = bHasCachedData };
	}

	TArray<FAudioInsightsBookmark> FindBookmarks(const double InStartTime, const double InEndTime)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::FindBookmarks);

		const TSharedPtr<const FBookmarkTraceProvider> BookmarkProvider = FindProvider<FBookmarkTraceProvider>();
		if (!BookmarkProvider.IsValid())
		{
			return {};
		}

		return BookmarkProvider->FindBookmarks(InStartTime, InEndTime);
	}

	TArray<FAudioInsightsSound> FindSounds(const FAudioInsightsSoundFilter& InFilter)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::FindSounds);

		const TSharedPtr<const FSoundTraceProvider> SoundProvider = FindProvider<FSoundTraceProvider>();
		if (!SoundProvider.IsValid())
		{
			return {};
		}

		return SoundProvider->Find(InFilter);
	}

	TArray<FAudioInsightsHistorySeries> GetSoundHistory(const FAudioInsightsSoundFilter& InFilter, TConstArrayView<EAudioInsightsSoundParameter> InParameters, const double InStartTime, const double InEndTime)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::GetSoundHistory);

		if (!IsAudioDeviceIdInRange(InFilter.DeviceId))
		{
			return {};
		}

		const TSharedPtr<const FSoundTraceProvider> SoundProvider = FindProvider<FSoundTraceProvider>();
		if (!SoundProvider.IsValid())
		{
			return {};
		}

		return SoundProvider->GetHistory(InFilter, InParameters, InStartTime, InEndTime);
	}

	TArray<FAudioInsightsVirtualLoop> FindVirtualLoops(const FAudioInsightsVirtualLoopFilter& InFilter)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::FindVirtualLoops);

		const TSharedPtr<const FVirtualLoopTraceProvider> VirtualLoopProvider = FindProvider<FVirtualLoopTraceProvider>();
		if (!VirtualLoopProvider.IsValid())
		{
			return {};
		}

		return VirtualLoopProvider->Find(InFilter);
	}

	TArray<FAudioInsightsHistorySeries> GetVirtualLoopHistory(const FAudioInsightsVirtualLoopFilter& InFilter, TConstArrayView<EAudioInsightsVirtualLoopParameter> InParameters, const double InStartTime, const double InEndTime)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::GetVirtualLoopHistory);

		if (!IsAudioDeviceIdInRange(InFilter.DeviceId))
		{
			return {};
		}

		const TSharedPtr<const FVirtualLoopTraceProvider> VirtualLoopProvider = FindProvider<FVirtualLoopTraceProvider>();
		if (!VirtualLoopProvider.IsValid())
		{
			return {};
		}

		return VirtualLoopProvider->GetHistory(InFilter, InParameters, InStartTime, InEndTime);
	}

	TArray<FAudioInsightsSubmix> FindSubmixes(const FAudioInsightsSubmixFilter& InFilter)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::FindSubmixes);

		const TSharedPtr<const FSubmixTraceProvider> SubmixProvider = FindProvider<FSubmixTraceProvider>();
		if (!SubmixProvider.IsValid())
		{
			return {};
		}

		return SubmixProvider->Find(InFilter);
	}

	TArray<FAudioInsightsHistorySeries> GetSubmixHistory(const FAudioInsightsSubmixFilter& InFilter, TConstArrayView<EAudioInsightsSubmixParameter> InParameters, const double InStartTime, const double InEndTime)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::GetSubmixHistory);

		if (!IsAudioDeviceIdInRange(InFilter.DeviceId))
		{
			return {};
		}

		const TSharedPtr<const FSubmixTraceProvider> SubmixProvider = FindProvider<FSubmixTraceProvider>();
		if (!SubmixProvider.IsValid())
		{
			return {};
		}

		return SubmixProvider->GetHistory(InFilter, InParameters, InStartTime, InEndTime);
	}

	TArray<FAudioInsightsAudioBus> FindAudioBuses(const FAudioInsightsAudioBusFilter& InFilter)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::FindAudioBuses);

		const TSharedPtr<const FAudioBusTraceProvider> AudioBusProvider = FindProvider<FAudioBusTraceProvider>();
		if (!AudioBusProvider.IsValid())
		{
			return {};
		}

		return AudioBusProvider->Find(InFilter);
	}

	TArray<FAudioInsightsHistorySeries> GetAudioBusHistory(const FAudioInsightsAudioBusFilter& InFilter, TConstArrayView<EAudioInsightsAudioBusParameter> InParameters, const double InStartTime, const double InEndTime)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::GetAudioBusHistory);

		if (!IsAudioDeviceIdInRange(InFilter.DeviceId))
		{
			return {};
		}

		const TSharedPtr<const FAudioBusTraceProvider> AudioBusProvider = FindProvider<FAudioBusTraceProvider>();
		if (!AudioBusProvider.IsValid())
		{
			return {};
		}

		return AudioBusProvider->GetHistory(InFilter, InParameters, InStartTime, InEndTime);
	}

	TArray<FAudioInsightsOutputLoudness> FindOutputLoudness(const FAudioInsightsOutputLoudnessFilter& InFilter)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::FindOutputLoudness);

		const TSharedPtr<const FOutputMeterTraceProvider> OutputMeterProvider = FindProvider<FOutputMeterTraceProvider>();
		if (!OutputMeterProvider.IsValid())
		{
			return {};
		}

		return OutputMeterProvider->Find(InFilter);
	}

	TArray<FAudioInsightsHistorySeries> GetOutputLoudnessHistory(const FAudioInsightsOutputLoudnessFilter& InFilter, TConstArrayView<EAudioInsightsOutputLoudnessParameter> InParameters, const double InStartTime, const double InEndTime)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::GetOutputLoudnessHistory);

		if (!IsAudioDeviceIdInRange(InFilter.DeviceId))
		{
			return {};
		}

		const TSharedPtr<const FOutputMeterTraceProvider> OutputMeterProvider = FindProvider<FOutputMeterTraceProvider>();
		if (!OutputMeterProvider.IsValid())
		{
			return {};
		}

		return OutputMeterProvider->GetHistory(InFilter, InParameters, InStartTime, InEndTime);
	}

	TArray<FAudioInsightsAudioEvent> FindAudioEvents(const FAudioInsightsAudioEventFilter& InFilter, const double InStartTime, const double InEndTime)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::FindAudioEvents);

		if (!IsAudioDeviceIdInRange(InFilter.DeviceId))
		{
			return {};
		}

		const TSharedPtr<const FAudioEventLogTraceProvider> AudioEventLogProvider = FindProvider<FAudioEventLogTraceProvider>();
		if (!AudioEventLogProvider.IsValid())
		{
			return {};
		}

		return AudioEventLogProvider->FindAudioEvents(InFilter, InStartTime, InEndTime);
	}

	FAudioInsightsSignalFlowGraph FindSignalFlow(const FAudioInsightsSignalFlowFilter& InFilter)
	{
		using namespace QueriesPrivate;

		check(IsInGameThread());
		TRACE_CPUPROFILER_EVENT_SCOPE(UE::Audio::Insights::Queries::FindSignalFlow);

		const TSharedPtr<const FSignalFlowTraceProvider> SignalFlowProvider = FindProvider<FSignalFlowTraceProvider>();
		if (!SignalFlowProvider.IsValid())
		{
			return {};
		}

		return SignalFlowProvider->FindSignalFlow(InFilter);
	}
} // namespace UE::Audio::Insights::Queries
