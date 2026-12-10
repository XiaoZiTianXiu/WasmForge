// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioDefines.h"
#include "Cache/AudioInsightsCacheManager.h"
#include "Cache/IAudioCachedMessage.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"

#define UE_API AUDIOINSIGHTS_API

// Submix, audio bus and output loudness query logic over plain data, shared by their providers and the tests.
namespace UE::Audio::Insights::Queries
{
	// Applies the submix filter on top of MatchesFilter: SubmixIds is an exact match.
	UE_API bool MatchesSubmixFilter(const FAudioInsightsSubmixFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const int64 InSubmixId);

	// Applies the audio bus filter on top of MatchesFilter: AudioBusIds is an exact match.
	UE_API bool MatchesAudioBusFilter(const FAudioInsightsAudioBusFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const int64 InAudioBusId);

	// Assembles history series of virtual loops, submixes, audio buses and output meters from cached messages. The provider adds the entries it matched,
	// then the values of each parameter message; values of entries that were not added are dropped.
	class FMixHistoryBuilder
	{
	public:
		UE_API explicit FMixHistoryBuilder(const bool bInTruncated);

		// True only the first time InId is passed. Entries repeat in every alive ping, so providers resolve names and run the filter only then.
		UE_API bool MarkSeen(const int64 InId);

		// Later calls for a known id are ignored.
		UE_API void AddEntry(const int64 InId, const FString& InAssetPath, const FString& InDisplayName);

		// Call in cache order.
		UE_API void AddValue(const FName& InParameterName, const int64 InId, const double InTime, const float InValue);

		// One value per channel; InValues[Channel] feeds the series of that channel. Call in cache order.
		UE_API void AddChannelValues(const FName& InParameterName, const int64 InId, const double InTime, TConstArrayView<float> InValues);

		// One series per added entry, parameter and channel that received values. Entries keep the order they were added in, and the series
		// of an entry the order of their first value, so the channels of one message ascend.
		UE_API TArray<FAudioInsightsHistorySeries> Build() const;

	private:
		struct FSeries
		{
			FName ParameterName;
			int32 Channel = INDEX_NONE;
			TArray<FAudioInsightsDataPoint> Points;
		};

		struct FEntry
		{
			TArray<FAudioInsightsDataPoint>& FindOrAddPoints(const FName& InParameterName, const int32 InChannel);

			int64 Id = INDEX_NONE;
			FString AssetPath;
			FString DisplayName;
			TArray<FSeries> Series;
		};

		bool bTruncated = false;

		// Arrays keep the documented order of Build; EntryIndices maps an id to its index in Entries.
		TArray<FEntry> Entries;
		TMap<int64, int32> EntryIndices;
		TSet<int64> SeenIds;
	};

	// One parameter read from a message type, as passed to AddDeviceHistoryParameters.
	template <TIsCacheableMessage MessageType>
	struct TMessageParameter
	{
		FName ParameterName;
		TFunction<float(const MessageType&)> GetValue;
	};

	// Feeds the messages of one type in the window to OutBuilder, keyed by message id, reading each message once for every parameter in
	// InParameters. Submix and audio bus ids are the same on every device, so messages of other devices are skipped.
	template <TIsCacheableMessage MessageType>
	void AddDeviceHistoryParameters(const FAudioInsightsCacheManager& InCacheManager, const FName& InMessageName, const ::Audio::FDeviceId InDeviceId, TConstArrayView<TMessageParameter<MessageType>> InParameters, const double InStartTime, const double InEndTime, FMixHistoryBuilder& OutBuilder)
	{
		if (InParameters.IsEmpty())
		{
			return;
		}

		InCacheManager.IterateOverRange<MessageType>(InMessageName, InStartTime, InEndTime, [InDeviceId, InParameters, &OutBuilder](const MessageType& InMessage)
		{
			if (InMessage.DeviceId == InDeviceId)
			{
				for (const TMessageParameter<MessageType>& Parameter : InParameters)
				{
					OutBuilder.AddValue(Parameter.ParameterName, static_cast<int64>(InMessage.GetID()), InMessage.Timestamp, Parameter.GetValue(InMessage));
				}
			}
		});
	}

	// Single-parameter variant of AddDeviceHistoryParameters.
	template <TIsCacheableMessage MessageType>
	void AddDeviceHistoryValues(const FAudioInsightsCacheManager& InCacheManager, const FName& InMessageName, const ::Audio::FDeviceId InDeviceId, const FName& InParameterName, const double InStartTime, const double InEndTime, TFunctionRef<float(const MessageType&)> InGetValue, FMixHistoryBuilder& OutBuilder)
	{
		const TMessageParameter<MessageType> Parameter{ .ParameterName = InParameterName, .GetValue = [&InGetValue](const MessageType& InMessage) { return InGetValue(InMessage); } };

		AddDeviceHistoryParameters<MessageType>(InCacheManager, InMessageName, InDeviceId, MakeArrayView(&Parameter, 1), InStartTime, InEndTime, OutBuilder);
	}

	// Per-channel variant of AddDeviceHistoryValues for envelope messages, which hold one value per channel in EnvelopeValues.
	template <TIsCacheableMessage MessageType>
	void AddDeviceHistoryEnvelopes(const FAudioInsightsCacheManager& InCacheManager, const FName& InMessageName, const ::Audio::FDeviceId InDeviceId, const FName& InParameterName, const double InStartTime, const double InEndTime, FMixHistoryBuilder& OutBuilder)
	{
		InCacheManager.IterateOverRange<MessageType>(InMessageName, InStartTime, InEndTime, [InDeviceId, &InParameterName, &OutBuilder](const MessageType& InMessage)
		{
			if (InMessage.DeviceId == InDeviceId)
			{
				OutBuilder.AddChannelValues(InParameterName, static_cast<int64>(InMessage.GetID()), InMessage.Timestamp, InMessage.EnvelopeValues);
			}
		});
	}
} // namespace UE::Audio::Insights::Queries

#undef UE_API
