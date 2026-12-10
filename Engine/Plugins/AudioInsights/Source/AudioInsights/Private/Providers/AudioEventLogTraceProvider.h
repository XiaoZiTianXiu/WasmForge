// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioInsightsTraceProviderBase.h"
#include "Containers/Array.h"
#include "Messages/AudioEventLogTraceMessages.h"
#include "Queries/AudioInsightsQueryTypes.h"

namespace UE::Audio::Insights
{
	class FAudioEventLogTraceProvider
		: public TDeviceDataMapTraceProvider<uint32, TSharedPtr<FAudioEventLogDashboardEntry>>
		, public TSharedFromThis<FAudioEventLogTraceProvider>
	{
	public:
		FAudioEventLogTraceProvider();
		virtual ~FAudioEventLogTraceProvider();

		virtual UE::Trace::IAnalyzer* ConstructAnalyzer(TraceServices::IAnalysisSession& InSession) override;

		static FName GetName_Static();

		virtual void ClearActiveAudioDeviceEntries() override;

		// Events InFilter matches on the device it selects with InStartTime <= Time <= InEndTime, read from the cache in cache order.
		TArray<FAudioInsightsAudioEvent> FindAudioEvents(const FAudioInsightsAudioEventFilter& InFilter, const double InStartTime, const double InEndTime) const;

	protected:
		virtual bool IsMessageProcessingPaused() const override;
		virtual void OnTraceChannelsEnabled() override { /* Do Nothing */ }

	private:
		virtual bool ProcessMessages() override;
		virtual bool ProcessManuallyUpdatedEntries() override;

		TSharedPtr<FAudioEventLogDashboardEntry> CreateNewEntry(const FAudioEventLogMessage& Msg);

		void OnCacheChunkOverwritten(const double NewCacheStartTimestamp);
		double GetAboutToBeDeletedFromCacheTimeThreshold() const;

		FAudioEventLogMessages TraceMessages;

		struct FActorInformation
		{
			const FString ActorLabel;
			const FName ActorIconName;
			const FString AudioComponentName;
			const ::Audio::FDeviceId AudioDeviceId = 0;
		};

		TMap<uint32, FActorInformation> PlayOrderToActorInfoMap;

		double CacheStartTimestamp = 0.0;
		bool bCacheChunksUpdated = false;
	};
} // namespace UE::Audio::Insights
