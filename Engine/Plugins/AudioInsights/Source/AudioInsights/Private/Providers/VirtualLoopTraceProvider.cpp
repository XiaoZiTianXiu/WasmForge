// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Providers/VirtualLoopTraceProvider.h"

#include "Async/ParallelFor.h"
#include "AudioInsightsModule.h"
#include "Cache/AudioInsightsCacheManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Queries/AudioInsightsMixQueryUtils.h"
#include "Queries/AudioInsightsQueryUtils.h"
#include "Queries/AudioInsightsVirtualLoopQueryUtils.h"
#include "Trace/Analyzer.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "UObject/SoftObjectPath.h"

#if !WITH_EDITOR
#include "Common/PagedArray.h"
#endif // !WITH_EDITOR

namespace UE::Audio::Insights
{
	namespace FVirtualLoopTraceProviderPrivate
	{
		// Same derivation as FSoundAssetDashboardEntry::GetDisplayName, so history and live results name a loop alike.
		FString MakeVirtualLoopDisplayName(const FString& InName)
		{
			return FSoftObjectPath(InName).GetAssetName();
		}

		FAudioInsightsVirtualLoop MakeVirtualLoop(const FVirtualLoopDashboardEntry& InEntry, const FString& InDisplayName)
		{
			return FAudioInsightsVirtualLoop{
				.PlayOrderId     = static_cast<int64>(InEntry.PlayOrder),
				.DeviceId        = static_cast<int64>(InEntry.DeviceId),
				.AssetPath       = InEntry.Name,
				.DisplayName     = InDisplayName,
				.TimeVirtualized = InEntry.TimeVirtualized,
				.PlaybackTime    = InEntry.PlaybackTime,
				.UpdateInterval  = InEntry.UpdateInterval,
				.Location        = InEntry.Location,
				.Rotation        = InEntry.Rotator };
		}
	} // namespace FVirtualLoopTraceProviderPrivate

	FName FVirtualLoopTraceProvider::GetName_Static()
	{
		return "AudioVirtualLoopProvider";
	}

	TArray<FAudioInsightsVirtualLoop> FVirtualLoopTraceProvider::Find(const FAudioInsightsVirtualLoopFilter& InFilter) const
	{
		using namespace FVirtualLoopTraceProviderPrivate;
		using namespace Queries;

		TRACE_CPUPROFILER_EVENT_SCOPE(FVirtualLoopTraceProvider::Find);

		TArray<FAudioInsightsVirtualLoop> VirtualLoops;

		const FDeviceData* const DeviceData = FindDeviceData(*this, InFilter.DeviceId);
		if (DeviceData == nullptr)
		{
			return VirtualLoops;
		}

		for (const auto& [PlayOrder, VirtualLoopEntry] : *DeviceData)
		{
			if (!VirtualLoopEntry.IsValid())
			{
				continue;
			}

			const FString DisplayName = MakeVirtualLoopDisplayName(VirtualLoopEntry->Name);

			if (MatchesVirtualLoopFilter(InFilter, VirtualLoopEntry->Name, DisplayName, static_cast<int64>(PlayOrder)))
			{
				VirtualLoops.Add(MakeVirtualLoop(*VirtualLoopEntry, DisplayName));
			}
		}

		return VirtualLoops;
	}

	TArray<FAudioInsightsHistorySeries> FVirtualLoopTraceProvider::GetHistory(const FAudioInsightsVirtualLoopFilter& InFilter, TConstArrayView<EAudioInsightsVirtualLoopParameter> InParameters, const double InStartTime, const double InEndTime) const
	{
		using namespace FVirtualLoopTraceProviderPrivate;
		using namespace Queries;

		TRACE_CPUPROFILER_EVENT_SCOPE(FVirtualLoopTraceProvider::GetHistory);

		const FAudioInsightsCacheManager& CacheManager = FAudioInsightsModule::GetChecked().GetCacheManager();
		FMixHistoryBuilder Builder(IsHistoryTruncated(CacheManager, InStartTime));

		// Still-virtualized pings arrive once a second as virtualize messages; looking back two seconds also finds loops virtualized before the window
		constexpr double AlivePingLookbackSeconds = 2.0;
		const double ResolveStartTime = InStartTime - AlivePingLookbackSeconds;
		const ::Audio::FDeviceId DeviceId = ResolveDeviceId(*this, InFilter.DeviceId);

		CacheManager.IterateOverRange<FVirtualLoopVirtualizeMessage>(VirtualLoopMessageNames::Virtualize, ResolveStartTime, InEndTime, [DeviceId, &InFilter, &Builder](const FVirtualLoopVirtualizeMessage& InMessage)
		{
			if (InMessage.DeviceId != DeviceId || !Builder.MarkSeen(InMessage.PlayOrder))
			{
				return;
			}

			const FString DisplayName = MakeVirtualLoopDisplayName(InMessage.Name);

			if (MatchesVirtualLoopFilter(InFilter, InMessage.Name, DisplayName, static_cast<int64>(InMessage.PlayOrder)))
			{
				Builder.AddEntry(InMessage.PlayOrder, InMessage.Name, DisplayName);
			}
		});

		TArray<TMessageParameter<FVirtualLoopUpdateMessage>> UpdateParameters;
		for (const EAudioInsightsVirtualLoopParameter Parameter : GetUniqueParameters(InParameters))
		{
			const FName ParameterName = GetParameterName(Parameter);

			switch (Parameter)
			{
				case EAudioInsightsVirtualLoopParameter::TimeVirtualized:
					UpdateParameters.Add({ .ParameterName = ParameterName, .GetValue = [](const FVirtualLoopUpdateMessage& InMessage) { return InMessage.TimeVirtualized; } });
					break;

				case EAudioInsightsVirtualLoopParameter::PlaybackTime:
					UpdateParameters.Add({ .ParameterName = ParameterName, .GetValue = [](const FVirtualLoopUpdateMessage& InMessage) { return InMessage.PlaybackTime; } });
					break;

				case EAudioInsightsVirtualLoopParameter::UpdateInterval:
					UpdateParameters.Add({ .ParameterName = ParameterName, .GetValue = [](const FVirtualLoopUpdateMessage& InMessage) { return InMessage.UpdateInterval; } });
					break;
			}
		}

		// Every parameter comes from the update message, so the window is read once for all of them
		AddDeviceHistoryParameters<FVirtualLoopUpdateMessage>(CacheManager, VirtualLoopMessageNames::Update, DeviceId, UpdateParameters, InStartTime, InEndTime, Builder);

		return Builder.Build();
	}

	void FVirtualLoopTraceProvider::OnTimingViewTimeMarkerChanged(double TimeMarker)
	{
		// Helper lambdas
		auto ProcessVirtualizeMessage = [this](const FVirtualLoopVirtualizeMessage& VirtualizeCachedMessage)
		{
			UpdateDeviceEntry(VirtualizeCachedMessage.DeviceId, VirtualizeCachedMessage.PlayOrder, [&VirtualizeCachedMessage](TSharedPtr<FVirtualLoopDashboardEntry>& Entry)
			{
				if (!Entry.IsValid())
				{
					Entry = MakeShared<FVirtualLoopDashboardEntry>();
					Entry->DeviceId  = VirtualizeCachedMessage.DeviceId;
					Entry->PlayOrder = VirtualizeCachedMessage.PlayOrder;
				}
				
				Entry->Timestamp = VirtualizeCachedMessage.Timestamp;

				Entry->Name        = *VirtualizeCachedMessage.Name;
				Entry->ComponentId = VirtualizeCachedMessage.ComponentId;
			});
		};

		auto ProcessStopOrRealizeMessage = [this](const FVirtualLoopStopOrRealizeMessage& StopOrRealizeCachedMessage)
		{
			auto* OutEntry = FindDeviceEntry(StopOrRealizeCachedMessage.DeviceId, StopOrRealizeCachedMessage.PlayOrder);
			
			if (OutEntry && (*OutEntry)->Timestamp < StopOrRealizeCachedMessage.Timestamp)
			{
				RemoveDeviceEntry(StopOrRealizeCachedMessage.DeviceId, StopOrRealizeCachedMessage.PlayOrder);
			}
		};

		// Process cached messages
		DeviceDataMap.Empty();

		const FAudioInsightsCacheManager& CacheManager = FAudioInsightsModule::GetChecked().GetCacheManager();

		// IsAlive pings are sent every second - therefore we should only need to check for alive nodes from the last second
		// Double this to 2s to ensure we do catch all alive sounds
		constexpr double MaxLookbackTime = 2.0;
		const double RangeCheckStart = FMath::Max(TimeMarker - MaxLookbackTime, 0.0);

		// Virtualize cached messages
		CacheManager.IterateOverRange<FVirtualLoopVirtualizeMessage>(VirtualLoopMessageNames::Virtualize, RangeCheckStart, TimeMarker, [&ProcessVirtualizeMessage](const FVirtualLoopVirtualizeMessage& VirtualizeCachedMessage)
		{
			ProcessVirtualizeMessage(VirtualizeCachedMessage);
		});

		// Stop or realize cached messages
		CacheManager.IterateOverRange<FVirtualLoopStopOrRealizeMessage>(VirtualLoopMessageNames::StopOrRealize, RangeCheckStart, TimeMarker, [&ProcessStopOrRealizeMessage](const FVirtualLoopStopOrRealizeMessage& StopOrRealizeCachedMessage)
		{
			ProcessStopOrRealizeMessage(StopOrRealizeCachedMessage);
		});

		CollectParamsForTimestamp(TimeMarker);

		// Call parent method to update LastMessageId
		FTraceProviderBase::OnTimingViewTimeMarkerChanged(TimeMarker);
	}

	void FVirtualLoopTraceProvider::CollectParamsForTimestamp(const double InTimeMarker)
	{
		const FDeviceData* DeviceData = FindFilteredDeviceData();
		if (DeviceData == nullptr)
		{
			return;
		}

		// Collect update messages from virtualized sounds (based on active sounds's PlayOrder)
		struct CachedEntryInfo
		{
			TOptional<FVirtualLoopUpdateMessage> UpdateMessage;
		};

		TArray<uint32> PlayOrderArray;
		DeviceData->GenerateKeyArray(PlayOrderArray);

		TArray<CachedEntryInfo> CachedEntryInfos;
		CachedEntryInfos.SetNum(PlayOrderArray.Num());

		const FAudioInsightsCacheManager& CacheManager = FAudioInsightsModule::GetChecked().GetCacheManager();

		ParallelFor(PlayOrderArray.Num(), [&PlayOrderArray, &CachedEntryInfos, &CacheManager, InTimeMarker, this](const int32 Index)
		{
			const uint32 PlayOrder = PlayOrderArray[Index];

			const FVirtualLoopUpdateMessage* FoundUpdateCachedMessage = CacheManager.FindClosestMessage<FVirtualLoopUpdateMessage>(VirtualLoopMessageNames::Update, InTimeMarker, PlayOrder);
			if (FoundUpdateCachedMessage)
			{
				CachedEntryInfos[Index].UpdateMessage = *FoundUpdateCachedMessage;
			}
		});

		// Update the device entries with the collected info
		for (const CachedEntryInfo& CachedEntryInfo : CachedEntryInfos)
		{
			if (CachedEntryInfo.UpdateMessage.IsSet())
			{
				const FVirtualLoopUpdateMessage& VirtualLoopUpdateMessage = CachedEntryInfo.UpdateMessage.GetValue();

				UpdateDeviceEntry(VirtualLoopUpdateMessage.DeviceId, VirtualLoopUpdateMessage.PlayOrder, [&VirtualLoopUpdateMessage](TSharedPtr<FVirtualLoopDashboardEntry>& Entry)
				{
					if (ensure(Entry.IsValid()))
					{
						Entry->Timestamp = VirtualLoopUpdateMessage.Timestamp;

						Entry->PlaybackTime    = VirtualLoopUpdateMessage.PlaybackTime;
						Entry->TimeVirtualized = VirtualLoopUpdateMessage.TimeVirtualized;
						Entry->UpdateInterval  = VirtualLoopUpdateMessage.UpdateInterval;
						Entry->Location        = FVector{ VirtualLoopUpdateMessage.LocationX, VirtualLoopUpdateMessage.LocationY, VirtualLoopUpdateMessage.LocationZ };
						Entry->Rotator         = FRotator{ VirtualLoopUpdateMessage.RotatorPitch, VirtualLoopUpdateMessage.RotatorYaw, VirtualLoopUpdateMessage.RotatorRoll };
					}
				});
			}
		}
	}

	bool FVirtualLoopTraceProvider::ProcessMessages()
	{
		auto RemoveEntryFunc = [this](const FVirtualLoopStopOrRealizeMessage& Msg, TSharedPtr<FVirtualLoopDashboardEntry>* OutEntry)
		{
			if (OutEntry && (*OutEntry)->Timestamp < Msg.Timestamp)
			{
				RemoveDeviceEntry(Msg.DeviceId, Msg.PlayOrder);
			}
		};

		auto GetEntryFunc = [this](const FVirtualLoopMessageBase& Msg)
		{
			return FindDeviceEntry(Msg.DeviceId, Msg.PlayOrder);
		};

		auto BumpEntryFunc = [this](const FVirtualLoopMessageBase& Msg)
		{
			TSharedPtr<FVirtualLoopDashboardEntry>* ToReturn = nullptr;
			UpdateDeviceEntry(Msg.DeviceId, Msg.PlayOrder, [&ToReturn, &Msg](TSharedPtr<FVirtualLoopDashboardEntry>& Entry)
			{
				if (!Entry.IsValid())
				{
					Entry = MakeShared<FVirtualLoopDashboardEntry>();
					Entry->DeviceId  = Msg.DeviceId;
					Entry->PlayOrder = Msg.PlayOrder;
				}
				Entry->Timestamp = Msg.Timestamp;

				ToReturn = &Entry;
			});

			return ToReturn;
		};

		ProcessMessageQueue<FVirtualLoopVirtualizeMessage>(TraceMessages.VirtualizeMessages,
		BumpEntryFunc,
		[this](const FVirtualLoopVirtualizeMessage& Msg, TSharedPtr<FVirtualLoopDashboardEntry>* OutEntry)
		{
			FVirtualLoopDashboardEntry& EntryRef = *OutEntry->Get();
			EntryRef.Name = Msg.Name;
			EntryRef.ComponentId = Msg.ComponentId;
		});

		ProcessMessageQueue<FVirtualLoopUpdateMessage>(TraceMessages.UpdateMessages,
		GetEntryFunc,
		[this](const FVirtualLoopUpdateMessage& Msg, TSharedPtr<FVirtualLoopDashboardEntry>* OutEntry)
		{
			if (OutEntry)
			{
				FVirtualLoopDashboardEntry& EntryRef = *OutEntry->Get();

				EntryRef.Timestamp = Msg.Timestamp;

				EntryRef.PlaybackTime = Msg.PlaybackTime;
				EntryRef.TimeVirtualized = Msg.TimeVirtualized;
				EntryRef.UpdateInterval = Msg.UpdateInterval;
				EntryRef.Location = FVector{ Msg.LocationX, Msg.LocationY, Msg.LocationZ };
				EntryRef.Rotator = FRotator{ Msg.RotatorPitch, Msg.RotatorYaw, Msg.RotatorRoll };
			}
		});

		ProcessMessageQueue<FVirtualLoopStopOrRealizeMessage>(TraceMessages.StopOrRealizeMessages, GetEntryFunc, RemoveEntryFunc);

		return true;
	}

	UE::Trace::IAnalyzer* FVirtualLoopTraceProvider::ConstructAnalyzer(TraceServices::IAnalysisSession& InSession)
	{
		class FVirtualLoopTraceAnalyzer : public FTraceAnalyzerBase
		{
		public:
			FVirtualLoopTraceAnalyzer(TSharedRef<FVirtualLoopTraceProvider> InProvider, TraceServices::IAnalysisSession& InSession)
				: FTraceAnalyzerBase(InProvider)
				, Session(InSession)
			{
			}

			virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override
			{
				FTraceAnalyzerBase::OnAnalysisBegin(Context);

				UE::Trace::IAnalyzer::FInterfaceBuilder& Builder = Context.InterfaceBuilder;
				Builder.RouteEvent(RouteId_Stop, "Audio", "VirtualLoopStopOrRealize");
				Builder.RouteEvent(RouteId_Update, "Audio", "VirtualLoopUpdate");
				Builder.RouteEvent(RouteId_Virtualize, "Audio", "VirtualLoopVirtualize");
				Builder.RouteEvent(RouteId_IsStillVirtualizedPing, "Audio", "VirtualLoopIsVirtualizedPing");
			}

			virtual bool OnHandleEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override
			{
				LLM_SCOPE_BYNAME(TEXT("Insights/FVirtualLoopTraceAnalyzer"));

				FVirtualLoopMessages& Messages = GetProvider<FVirtualLoopTraceProvider>().TraceMessages;
				switch (RouteId)
				{
					case RouteId_Virtualize:
					case RouteId_IsStillVirtualizedPing:
					{
						CacheMessage<FVirtualLoopVirtualizeMessage>(Context, Messages.VirtualizeMessages);
						break;
					}

					case RouteId_Stop:
					{
						CacheMessage<FVirtualLoopStopOrRealizeMessage>(Context, Messages.StopOrRealizeMessages);
						break;
					}

					case RouteId_Update:
					{
						CacheMessage<FVirtualLoopUpdateMessage>(Context, Messages.UpdateMessages);
						break;
					}

					default:
					{
						return OnEventFailure(RouteId, Style, Context);
					}
				}

				const double Timestamp = Context.EventTime.AsSeconds(Context.EventData.GetValue<uint64>("Timestamp"));

				{
					TraceServices::FAnalysisSessionEditScope SessionEditScope(Session);
					Session.UpdateDurationSeconds(Timestamp);
				}

				return OnEventSuccess(RouteId, Style, Context);
			}

		private:
			enum : uint16
			{
				RouteId_Virtualize,
				RouteId_Update,
				RouteId_Stop,
				RouteId_IsStillVirtualizedPing
			};

			TraceServices::IAnalysisSession& Session;
		};

		return new FVirtualLoopTraceAnalyzer(AsShared(), InSession);
	}
} // namespace UE::Audio::Insights
