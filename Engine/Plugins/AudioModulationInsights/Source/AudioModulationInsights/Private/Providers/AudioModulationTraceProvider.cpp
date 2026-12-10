// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioModulationTraceProvider.h"

#include "AudioInsightsUtils.h"
#include "AudioModulationInsightsQueryUtils.h"
#include "Cache/AudioInsightsCacheManager.h"
#include "IAudioInsightsModule.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Queries/AudioInsightsMixQueryUtils.h"
#include "Queries/AudioInsightsQueryUtils.h"

namespace AudioModulationInsights
{
	namespace FAudioModulationTraceProviderPrivate
	{
		EAudioModulationInsightsModulatorType ToModulatorType(const EModulatorTraceType InModulatorType)
		{
			switch (InModulatorType)
			{
				case EModulatorTraceType::ControlBus:
					return EAudioModulationInsightsModulatorType::ControlBus;
				case EModulatorTraceType::ControlBusMix:
					return EAudioModulationInsightsModulatorType::ControlBusMix;
				case EModulatorTraceType::Generator:
					return EAudioModulationInsightsModulatorType::Generator;
				case EModulatorTraceType::ParameterPatch:
				default:
					return EAudioModulationInsightsModulatorType::ParameterPatch;
			}
		}

		FAudioModulationInsightsModulator MakeModulator(const FAudioModulationDashboardEntry& InEntry, const EAudioModulationInsightsModulatorType InModulatorType)
		{
			return FAudioModulationInsightsModulator{
				.ModulatorId                 = InEntry.ModulatorId,
				.DeviceId                    = InEntry.DeviceId,
				.AssetPath                   = InEntry.Name,
				.DisplayName                 = InEntry.DisplayName,
				.ModulatorType               = InModulatorType,
				.Value                       = InEntry.Value,
				.bIsBypassed                 = InEntry.bIsBypassed,
				.ContributingModulatorIds    = TArray<int64>(InEntry.ContributingModulatorIds),
				.ContributingModulatorValues = InEntry.ContributingModulatorValues };
		}
	} // namespace FAudioModulationTraceProviderPrivate

	const FAudioModulationDashboardEntry& FAudioModulationDashboardEntry::CastEntry(const UE::Audio::Insights::IDashboardDataViewEntry& InDataViewEntry)
	{
		return static_cast<const FAudioModulationDashboardEntry&>(InDataViewEntry);
	};

	FAudioModulationDashboardEntry& FAudioModulationDashboardEntry::CastEntryMutable(UE::Audio::Insights::IDashboardDataViewEntry& InDataViewEntry)
	{
		return static_cast<FAudioModulationDashboardEntry&>(InDataViewEntry);
	};

	UE::Trace::IAnalyzer* FAudioModulationTraceProvider::ConstructAnalyzer(TraceServices::IAnalysisSession& InSession)
	{
		class FAudioModulationTraceAnalyzer final : public UE::Audio::Insights::FTraceProviderBase::FTraceAnalyzerBase
		{
		public:
			FAudioModulationTraceAnalyzer(TSharedRef<FAudioModulationTraceProvider> InProvider, TraceServices::IAnalysisSession& InSession)
				: UE::Audio::Insights::FTraceProviderBase::FTraceAnalyzerBase(InProvider)
				, Session(InSession)
			{
			}

			virtual void OnAnalysisBegin(const UE::Trace::IAnalyzer::FOnAnalysisContext& Context) override
			{
				UE::Audio::Insights::FTraceProviderBase::FTraceAnalyzerBase::OnAnalysisBegin(Context);
				
				UE::Trace::IAnalyzer::FInterfaceBuilder& Builder = Context.InterfaceBuilder;
				Builder.RouteEvent(RouteId_ActivateModulatorTraceMessage, "Audio", "ActivateModulatorTraceMessage");
				Builder.RouteEvent(RouteId_UpdateModulatorTraceMessage, "Audio", "UpdateModulatorTraceMessage");
				Builder.RouteEvent(RouteId_DeactivateModulatorTraceMessage, "Audio", "DeactivateModulatorTraceMessage");
			}

			virtual bool OnHandleEvent(uint16 RouteId, UE::Trace::IAnalyzer::EStyle Style, const UE::Trace::IAnalyzer::FOnEventContext& Context) override
			{
				LLM_SCOPE_BYNAME(TEXT("Insights/FAudioModulationTraceAnalyzer"));

				FAudioModulationTraceProvider& Provider = GetProvider<FAudioModulationTraceProvider>();
				switch (RouteId)
				{
					case RouteId_ActivateModulatorTraceMessage:
					{
						CacheMessage<FActivateModulatorTraceMessage>(Context, Provider.ActivateModulatorTraceMessages);
						break;
					}

					case RouteId_UpdateModulatorTraceMessage:
					{
						CacheMessage<FUpdateModulatorTraceMessage>(Context, Provider.UpdateModulatorTraceMessages);
						break;
					}

					case RouteId_DeactivateModulatorTraceMessage:
					{
						CacheMessage<FDeactivateModulatorTraceMessage>(Context, Provider.DeactivateModulatorTraceMessages);
						break;
					}

					default:
					{
						return OnEventFailure(RouteId, Style, Context);
					}
				}

				{
					TraceServices::FAnalysisSessionEditScope SessionEditScope(Session);
					const double Timestamp = Context.EventTime.AsSeconds(Context.EventData.GetValue<uint64>("Timestamp"));
					Session.UpdateDurationSeconds(Timestamp);
				}

				return OnEventSuccess(RouteId, Style, Context);
			}

		private:
			enum : uint16
			{
				RouteId_ActivateModulatorTraceMessage,
				RouteId_UpdateModulatorTraceMessage,
				RouteId_DeactivateModulatorTraceMessage
			};

			TraceServices::IAnalysisSession& Session;
		};

		return new FAudioModulationTraceAnalyzer(AsShared(), InSession);
	}

	TSharedPtr<FAudioModulationDashboardEntry>* FAudioModulationTraceProvider::FindOrAddEntry(const FActivateModulatorTraceMessage& InActivateModulatorTraceMessage)
	{
		TSharedPtr<FAudioModulationDashboardEntry>& FoundEntry = FindOrAddDeviceEntry(InActivateModulatorTraceMessage.DeviceId, InActivateModulatorTraceMessage.ModulatorId);

		if (!FoundEntry.IsValid())
		{
			FoundEntry = MakeShared<FAudioModulationDashboardEntry>();
			FoundEntry->DeviceId = InActivateModulatorTraceMessage.DeviceId;
			FoundEntry->ModulatorId = InActivateModulatorTraceMessage.ModulatorId;
		}

		return &FoundEntry;
	}

	void FAudioModulationTraceProvider::ProcessActivateEntry(const FActivateModulatorTraceMessage& InActivateModulatorTraceMessage, const TSharedPtr<FAudioModulationDashboardEntry>* const OutAudioModulationDashboardEntry)
	{
		if (!OutAudioModulationDashboardEntry || !OutAudioModulationDashboardEntry->IsValid())
		{
			return;
		}

		FAudioModulationDashboardEntry& AudioModulationEntry = *OutAudioModulationDashboardEntry->Get();

		AudioModulationEntry.Timestamp = InActivateModulatorTraceMessage.Timestamp;
		AudioModulationEntry.DeviceId = InActivateModulatorTraceMessage.DeviceId;
		AudioModulationEntry.ModulatorId = InActivateModulatorTraceMessage.ModulatorId;
		AudioModulationEntry.ModulatorType = InActivateModulatorTraceMessage.ModulatorType;

		ensure((!InActivateModulatorTraceMessage.ModulatorName.IsEmpty()));
		AudioModulationEntry.Name = InActivateModulatorTraceMessage.ModulatorName;
		AudioModulationEntry.DisplayName = UE::Audio::Insights::AudioInsightsUtils::ResolveObjectDisplayName(AudioModulationEntry.Name);

		if (const UObject* const ResolvedObject = AudioModulationEntry.GetObject())
		{
			AudioModulationEntry.bIsAsset = ResolvedObject->IsAsset();
		}
	}

	void FAudioModulationTraceProvider::ProcessUpdateEntry(const FUpdateModulatorTraceMessage& InUpdateModulatorTraceMessage, const TSharedPtr<FAudioModulationDashboardEntry>* const OutAudioModulationDashboardEntry)
	{
		if (!OutAudioModulationDashboardEntry || !OutAudioModulationDashboardEntry->IsValid())
		{
			return;
		}

		FAudioModulationDashboardEntry& AudioModulationEntry = *OutAudioModulationDashboardEntry->Get();

		// This allows us to handle modulator contributors being added to a currently active modulator. E.g. adding generators to an active control bus.
		AudioModulationEntry.Timestamp = InUpdateModulatorTraceMessage.Timestamp;
		AudioModulationEntry.Value = InUpdateModulatorTraceMessage.ModulatorValue;
		AudioModulationEntry.bIsBypassed = InUpdateModulatorTraceMessage.bIsBypassed;
		AudioModulationEntry.ContributingModulatorIds = InUpdateModulatorTraceMessage.ContributingModulatorIds;
		AudioModulationEntry.ContributingModulatorValues = InUpdateModulatorTraceMessage.ContributingModulatorValues;
	}

	void FAudioModulationTraceProvider::ProcessDeactivateEntry(const FDeactivateModulatorTraceMessage& InDeactivateModulatorTraceMessage, const TSharedPtr<FAudioModulationDashboardEntry>* const OutAudioModulationDashboardEntry)
	{
		if (!OutAudioModulationDashboardEntry || !OutAudioModulationDashboardEntry->IsValid())
		{
			return;
		}

		FAudioModulationDashboardEntry& AudioModulationEntry = *OutAudioModulationDashboardEntry->Get();
	
		if (AudioModulationEntry.Timestamp < InDeactivateModulatorTraceMessage.Timestamp)
		{
			RemoveDeviceEntry(InDeactivateModulatorTraceMessage.DeviceId, InDeactivateModulatorTraceMessage.ModulatorId);
		}
	}

	bool FAudioModulationTraceProvider::ProcessMessages()
	{
		ensure(IsInGameThread());

		ProcessMessageQueue<FActivateModulatorTraceMessage>(ActivateModulatorTraceMessages, 
			[this](const FActivateModulatorTraceMessage& InActivateModulatorTraceMessage)
			{
				return FindOrAddEntry(InActivateModulatorTraceMessage);
			},
			[this](const FActivateModulatorTraceMessage& InActivateModulatorTraceMessage, TSharedPtr<FAudioModulationDashboardEntry>* const OutAudioModulationDashboardEntry)
			{
				ProcessActivateEntry(InActivateModulatorTraceMessage, OutAudioModulationDashboardEntry);
			});

		ProcessMessageQueue<FUpdateModulatorTraceMessage>(UpdateModulatorTraceMessages,
			[this](const FUpdateModulatorTraceMessage& InUpdateModulatorTraceMessage)
			{
				return FindDeviceEntry(InUpdateModulatorTraceMessage.DeviceId, InUpdateModulatorTraceMessage.ModulatorId);
			},
			[this](const FUpdateModulatorTraceMessage& InUpdateModulatorTraceMessage, TSharedPtr<FAudioModulationDashboardEntry>* const OutAudioModulationDashboardEntry)
			{
				ProcessUpdateEntry(InUpdateModulatorTraceMessage, OutAudioModulationDashboardEntry);
			});

		ProcessMessageQueue<FDeactivateModulatorTraceMessage>(DeactivateModulatorTraceMessages, 
			[this](const FDeactivateModulatorTraceMessage& InDeactivateModulatorTraceMessage)
			{
				return FindDeviceEntry(InDeactivateModulatorTraceMessage.DeviceId, InDeactivateModulatorTraceMessage.ModulatorId);
			},
			[this](const FDeactivateModulatorTraceMessage& InDeactivateModulatorTraceMessage, TSharedPtr<FAudioModulationDashboardEntry>* const OutAudioModulationDashboardEntry)
			{
				ProcessDeactivateEntry(InDeactivateModulatorTraceMessage, OutAudioModulationDashboardEntry);
			});

		return true;
	}

	void FAudioModulationTraceProvider::OnTimingViewTimeMarkerChanged(const double InTimeMarker)
	{
		DeviceDataMap.Reset();

		const UE::Audio::Insights::FAudioInsightsCacheManager& AudioInsightsCacheManager = IAudioInsightsModule::GetChecked().GetCacheManager();

		AudioInsightsCacheManager.IterateTo<FActivateModulatorTraceMessage>(ModulatorTraceMessageNames::ActivateModulatorTraceMessage, InTimeMarker, [this, InTimeMarker](const FActivateModulatorTraceMessage& InActivateModulatorTraceMessage)
		{
			TSharedPtr<FAudioModulationDashboardEntry>* const AudioModulationDashboardEntry = FindOrAddEntry(InActivateModulatorTraceMessage);
			ProcessActivateEntry(InActivateModulatorTraceMessage, AudioModulationDashboardEntry);
		});

		AudioInsightsCacheManager.IterateOverRange<FUpdateModulatorTraceMessage>(ModulatorTraceMessageNames::UpdateModulatorTraceMessage, InTimeMarker, (InTimeMarker + CacheHistoryLimitSec), [this](const FUpdateModulatorTraceMessage& InUpdateModulatorTraceMessage)
		{
			TSharedPtr<FAudioModulationDashboardEntry>* const AudioModulationDashboardEntry = FindDeviceEntry(InUpdateModulatorTraceMessage.DeviceId, InUpdateModulatorTraceMessage.ModulatorId);
			ProcessUpdateEntry(InUpdateModulatorTraceMessage, AudioModulationDashboardEntry);
		});

		AudioInsightsCacheManager.IterateTo<FDeactivateModulatorTraceMessage>(ModulatorTraceMessageNames::DeactivateModulatorTraceMessage, InTimeMarker, [this, InTimeMarker](const FDeactivateModulatorTraceMessage& InDeactivateModulatorTraceMessage)
		{
			TSharedPtr<FAudioModulationDashboardEntry>* const AudioModulationDashboardEntry = FindDeviceEntry(InDeactivateModulatorTraceMessage.DeviceId, InDeactivateModulatorTraceMessage.ModulatorId);
			ProcessDeactivateEntry(InDeactivateModulatorTraceMessage, AudioModulationDashboardEntry);
		});

		// Call parent method to update LastMessageId
		FTraceProviderBase::OnTimingViewTimeMarkerChanged(InTimeMarker);
	}

	void FAudioModulationTraceProvider::OnTimeControlMethodReset()
	{
		// When leaving the cache here, we intentionally clear entries, to avoid deactivated runtime modulators staying in the dashboard
		// Since modulators update regularly, any active modulators will be added back in within ProcessMessages()
		Reset();
	}

	TSharedPtr<FAudioModulationDashboardEntry> FAudioModulationTraceProvider::FindEntry(const FModulatorId InModulatorId) const
	{
		const FDeviceData* const DeviceData = FindFilteredDeviceData();
		if (!DeviceData)
		{
			return nullptr;
		}

		const TSharedPtr<FAudioModulationDashboardEntry>* const FoundEntry = DeviceData->Find(InModulatorId);
		if (!FoundEntry)
		{
			return nullptr;
		}

		return *FoundEntry;
	}

	TArray<FAudioModulationInsightsModulator> FAudioModulationTraceProvider::Find(const FAudioModulationInsightsModulatorFilter& InFilter) const
	{
		using namespace FAudioModulationTraceProviderPrivate;
		using namespace Queries;
		using namespace UE::Audio::Insights::Queries;

		TRACE_CPUPROFILER_EVENT_SCOPE(FAudioModulationTraceProvider::Find);

		TArray<FAudioModulationInsightsModulator> Modulators;

		const FDeviceData* const DeviceData = FindDeviceData(*this, InFilter.DeviceId);
		if (DeviceData == nullptr)
		{
			return Modulators;
		}

		for (const auto& [ModulatorId, ModulatorEntry] : *DeviceData)
		{
			if (!ModulatorEntry.IsValid())
			{
				continue;
			}

			const EAudioModulationInsightsModulatorType ModulatorType = ToModulatorType(ModulatorEntry->ModulatorType);

			if (MatchesModulatorFilter(InFilter, ModulatorEntry->Name, ModulatorEntry->DisplayName, static_cast<int64>(ModulatorId), ModulatorType))
			{
				Modulators.Add(MakeModulator(*ModulatorEntry, ModulatorType));
			}
		}

		return Modulators;
	}

	TArray<FAudioInsightsHistorySeries> FAudioModulationTraceProvider::GetHistory(const FAudioModulationInsightsModulatorFilter& InFilter, TConstArrayView<EAudioModulationInsightsModulatorParameter> InParameters, const double InStartTime, const double InEndTime) const
	{
		using namespace FAudioModulationTraceProviderPrivate;
		using namespace Queries;
		using namespace UE::Audio::Insights::Queries;

		TRACE_CPUPROFILER_EVENT_SCOPE(FAudioModulationTraceProvider::GetHistory);

		const UE::Audio::Insights::FAudioInsightsCacheManager& CacheManager = IAudioInsightsModule::GetChecked().GetCacheManager();
		FMixHistoryBuilder Builder(IsHistoryTruncated(CacheManager, InStartTime));

		// Activate messages repeat once a second while a modulator is active; looking back two seconds also finds modulators activated before the window
		constexpr double AlivePingLookbackSeconds = 2.0;
		const double ResolveStartTime = InStartTime - AlivePingLookbackSeconds;
		const ::Audio::FDeviceId DeviceId = ResolveDeviceId(*this, InFilter.DeviceId);

		CacheManager.IterateOverRange<FActivateModulatorTraceMessage>(ModulatorTraceMessageNames::ActivateModulatorTraceMessage, ResolveStartTime, InEndTime, [DeviceId, &InFilter, &Builder](const FActivateModulatorTraceMessage& InMessage)
		{
			if (InMessage.DeviceId != DeviceId || !Builder.MarkSeen(InMessage.ModulatorId))
			{
				return;
			}

			const FString DisplayName = UE::Audio::Insights::AudioInsightsUtils::ResolveObjectDisplayName(InMessage.ModulatorName);

			if (MatchesModulatorFilter(InFilter, InMessage.ModulatorName, DisplayName, static_cast<int64>(InMessage.ModulatorId), ToModulatorType(InMessage.ModulatorType)))
			{
				Builder.AddEntry(InMessage.ModulatorId, InMessage.ModulatorName, DisplayName);
			}
		});

		TArray<TMessageParameter<FUpdateModulatorTraceMessage>> UpdateParameters;
		for (const EAudioModulationInsightsModulatorParameter Parameter : GetUniqueParameters(InParameters))
		{
			const FName ParameterName = GetParameterName(Parameter);

			switch (Parameter)
			{
				case EAudioModulationInsightsModulatorParameter::Value:
					UpdateParameters.Add({ .ParameterName = ParameterName, .GetValue = [](const FUpdateModulatorTraceMessage& InMessage) { return InMessage.ModulatorValue; } });
					break;
				case EAudioModulationInsightsModulatorParameter::IsBypassed:
					UpdateParameters.Add({ .ParameterName = ParameterName, .GetValue = [](const FUpdateModulatorTraceMessage& InMessage) { return InMessage.bIsBypassed ? 1.0f : 0.0f; } });
					break;
			}
		}

		// Every parameter comes from the update message, so the window is read once for all of them
		AddDeviceHistoryParameters<FUpdateModulatorTraceMessage>(CacheManager, ModulatorTraceMessageNames::UpdateModulatorTraceMessage, DeviceId, UpdateParameters, InStartTime, InEndTime, Builder);

		return Builder.Build();
	}

} // namespace AudioModulationInsights
