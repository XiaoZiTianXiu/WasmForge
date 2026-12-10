// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Queries/AudioInsightsQueryTypes.h"

#define UE_API AUDIOINSIGHTS_API

namespace UE::Audio::Insights
{
	enum class ESoundDashboardEntryType : uint8;
} // namespace UE::Audio::Insights

// Sound query logic over plain data, shared by FSoundTraceProvider and the tests.
namespace UE::Audio::Insights::Queries
{
	// One parameter message of one wave instance of an active sound.
	struct FSoundWaveInstanceSample
	{
		double Time = 0.0;
		uint32 WaveInstancePlayOrder = INDEX_NONE;
		float Value = 0.0f;
	};

	UE_API EAudioInsightsSoundCategory ToSoundCategory(const ESoundDashboardEntryType InEntryType);

	// Applies the sound filter on top of MatchesFilter: ActorLabels and PlayOrderIds are exact matches, Categories must list InCategory.
	UE_API bool MatchesSoundFilter(const FAudioInsightsSoundFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const FString& InActorLabel, const EAudioInsightsSoundCategory InCategory, const int64 InPlayOrderId);

	// Combines the samples of one active sound, in cache order, into one point per render update the way the Sounds dashboard combines its wave
	// instances: max Volume and Priority, min Distance, summed RelativeRenderCost, every other parameter averaged. Wave instances carry their own
	// timestamps, so an update ends when a wave instance that already contributed reports again.
	UE_API TArray<FAudioInsightsDataPoint> CombineWaveInstanceSamples(const EAudioInsightsSoundParameter InParameter, TConstArrayView<FSoundWaveInstanceSample> InSamples);

	// Assembles sound history series from cached sound messages. The provider adds the sounds it finds in start and alive messages, then the
	// wave-instance samples of each parameter message; the builder keeps the sounds the filter matches and combines their wave instances.
	class FSoundHistoryBuilder
	{
	public:
		UE_API FSoundHistoryBuilder(const FAudioInsightsSoundFilter& InFilter, const bool bInTruncated);

		// Keeps the sound when it matches the filter. The first call for an id decides; later calls for it are ignored.
		UE_API void AddSound(const int64 InPlayOrderId, const FString& InAssetPath, const FString& InActorLabel, const EAudioInsightsSoundCategory InCategory);

		// Samples of sounds that were not kept are dropped. Call in cache order.
		UE_API void AddSample(const EAudioInsightsSoundParameter InParameter, const int64 InPlayOrderId, const uint32 InWaveInstancePlayOrder, const double InTime, const float InValue);

		bool HasSounds() const { return !Sounds.IsEmpty(); }

		// One series per kept sound and parameter that received samples. Sounds keep the order they were added in, parameters the order of their first sample.
		UE_API TArray<FAudioInsightsHistorySeries> Build() const;

	private:
		struct FParameterSamples
		{
			EAudioInsightsSoundParameter Parameter = EAudioInsightsSoundParameter::Volume;
			TArray<FSoundWaveInstanceSample> Samples;
		};

		struct FSound
		{
			int64 PlayOrderId = INDEX_NONE;
			FString AssetPath;
			FString DisplayName;
			TArray<FParameterSamples> Parameters;
		};

		FAudioInsightsSoundFilter Filter;
		bool bTruncated = false;

		// Arrays keep the documented order of Build; SoundIndices maps a play order id to its index in Sounds.
		TArray<FSound> Sounds;
		TMap<int64, int32> SoundIndices;

		// Alive pings repeat every second, so remembering rejected ids skips their display name and filter work.
		TSet<int64> RejectedPlayOrderIds;
	};
} // namespace UE::Audio::Insights::Queries

#undef UE_API
