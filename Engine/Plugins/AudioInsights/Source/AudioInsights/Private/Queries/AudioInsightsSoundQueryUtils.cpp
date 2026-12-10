// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Queries/AudioInsightsSoundQueryUtils.h"

#include "Algo/Accumulate.h"
#include "Algo/MaxElement.h"
#include "Algo/MinElement.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Messages/SoundTraceMessages.h"
#include "Queries/AudioInsightsQueryUtils.h"
#include "UObject/SoftObjectPath.h"

namespace UE::Audio::Insights::SoundQueryUtilsPrivate
{
	// Same derivation as FSoundDashboardEntry::SetName, so history and live results name a sound alike.
	FString MakeDisplayName(const FString& InAssetPath)
	{
		const FSoftObjectPath AssetPath(InAssetPath);

		return AssetPath.IsValid() ? AssetPath.GetAssetName() : InAssetPath;
	}

	// Mirrors FSoundTraceProvider::CollectAggregateData. InValues is never empty.
	float CombineUpdateValues(const EAudioInsightsSoundParameter InParameter, TConstArrayView<float> InValues)
	{
		switch (InParameter)
		{
			case EAudioInsightsSoundParameter::Volume:
			case EAudioInsightsSoundParameter::Priority:
				return *Algo::MaxElement(InValues);
			case EAudioInsightsSoundParameter::Distance:
				return *Algo::MinElement(InValues);
			case EAudioInsightsSoundParameter::RelativeRenderCost:
				return Algo::Accumulate(InValues, 0.0f);
			default:
				return Algo::Accumulate(InValues, 0.0f) / static_cast<float>(InValues.Num());
		}
	}
} // namespace UE::Audio::Insights::SoundQueryUtilsPrivate

namespace UE::Audio::Insights::Queries
{
	EAudioInsightsSoundCategory ToSoundCategory(const ESoundDashboardEntryType InEntryType)
	{
		switch (InEntryType)
		{
			case ESoundDashboardEntryType::MetaSound:
				return EAudioInsightsSoundCategory::MetaSound;
			case ESoundDashboardEntryType::SoundCue:
				return EAudioInsightsSoundCategory::SoundCue;
			case ESoundDashboardEntryType::ProceduralSource:
				return EAudioInsightsSoundCategory::ProceduralSource;
			case ESoundDashboardEntryType::SoundWave:
				return EAudioInsightsSoundCategory::SoundWave;
			case ESoundDashboardEntryType::SoundCueTemplate:
				return EAudioInsightsSoundCategory::SoundCueTemplate;
			default:
				return EAudioInsightsSoundCategory::Other;
		}
	}

	bool MatchesSoundFilter(const FAudioInsightsSoundFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const FString& InActorLabel, const EAudioInsightsSoundCategory InCategory, const int64 InPlayOrderId)
	{
		const bool bMatchesActorLabel = InFilter.ActorLabels.IsEmpty() || InFilter.ActorLabels.Contains(InActorLabel);
		const bool bMatchesCategory = InFilter.Categories.IsEmpty() || InFilter.Categories.Contains(InCategory);
		const bool bMatchesPlayOrderId = InFilter.PlayOrderIds.IsEmpty() || InFilter.PlayOrderIds.Contains(InPlayOrderId);

		return bMatchesActorLabel && bMatchesCategory && bMatchesPlayOrderId && MatchesFilter(InFilter, InAssetPath, InDisplayName);
	}

	TArray<FAudioInsightsDataPoint> CombineWaveInstanceSamples(const EAudioInsightsSoundParameter InParameter, TConstArrayView<FSoundWaveInstanceSample> InSamples)
	{
		using namespace SoundQueryUtilsPrivate;

		TArray<FAudioInsightsDataPoint> Points;
		TArray<uint32, TInlineAllocator<8>> UpdateWaveInstances;
		TArray<float, TInlineAllocator<8>> UpdateValues;
		double UpdateTime = 0.0;

		auto FinishUpdate = [InParameter, &Points, &UpdateWaveInstances, &UpdateValues, &UpdateTime]()
		{
			if (UpdateValues.IsEmpty())
			{
				return;
			}

			Points.Add(FAudioInsightsDataPoint{ .Time = UpdateTime, .Value = CombineUpdateValues(InParameter, UpdateValues) });
			UpdateWaveInstances.Reset();
			UpdateValues.Reset();
		};

		for (const FSoundWaveInstanceSample& Sample : InSamples)
		{
			if (UpdateWaveInstances.Contains(Sample.WaveInstancePlayOrder))
			{
				FinishUpdate();
			}

			if (UpdateValues.IsEmpty())
			{
				UpdateTime = Sample.Time;
			}

			UpdateWaveInstances.Add(Sample.WaveInstancePlayOrder);
			UpdateValues.Add(Sample.Value);
		}
		FinishUpdate();

		return Points;
	}

	FSoundHistoryBuilder::FSoundHistoryBuilder(const FAudioInsightsSoundFilter& InFilter, const bool bInTruncated)
		: Filter(InFilter)
		, bTruncated(bInTruncated)
	{
	}

	void FSoundHistoryBuilder::AddSound(const int64 InPlayOrderId, const FString& InAssetPath, const FString& InActorLabel, const EAudioInsightsSoundCategory InCategory)
	{
		using namespace SoundQueryUtilsPrivate;

		if (SoundIndices.Contains(InPlayOrderId) || RejectedPlayOrderIds.Contains(InPlayOrderId))
		{
			return;
		}

		FString DisplayName = MakeDisplayName(InAssetPath);
		if (MatchesSoundFilter(Filter, InAssetPath, DisplayName, InActorLabel, InCategory, InPlayOrderId))
		{
			SoundIndices.Add(InPlayOrderId, Sounds.Add(FSound{ .PlayOrderId = InPlayOrderId, .AssetPath = InAssetPath, .DisplayName = MoveTemp(DisplayName) }));
		}
		else
		{
			RejectedPlayOrderIds.Add(InPlayOrderId);
		}
	}

	void FSoundHistoryBuilder::AddSample(const EAudioInsightsSoundParameter InParameter, const int64 InPlayOrderId, const uint32 InWaveInstancePlayOrder, const double InTime, const float InValue)
	{
		if (const int32* const SoundIndex = SoundIndices.Find(InPlayOrderId))
		{
			TArray<FParameterSamples>& Parameters = Sounds[*SoundIndex].Parameters;
			FParameterSamples* ParameterSamples = Parameters.FindByPredicate([InParameter](const FParameterSamples& InParameterSamples) { return InParameterSamples.Parameter == InParameter; });
			if (ParameterSamples == nullptr)
			{
				ParameterSamples = &Parameters.Add_GetRef(FParameterSamples{ .Parameter = InParameter });
			}

			ParameterSamples->Samples.Add(FSoundWaveInstanceSample{ .Time = InTime, .WaveInstancePlayOrder = InWaveInstancePlayOrder, .Value = InValue });
		}
	}

	TArray<FAudioInsightsHistorySeries> FSoundHistoryBuilder::Build() const
	{
		TArray<FAudioInsightsHistorySeries> Series;
		for (const FSound& Sound : Sounds)
		{
			for (const FParameterSamples& ParameterSamples : Sound.Parameters)
			{
				Series.Add(FAudioInsightsHistorySeries{
					.Id            = Sound.PlayOrderId,
					.AssetPath     = Sound.AssetPath,
					.DisplayName   = Sound.DisplayName,
					.ParameterName = GetParameterName(ParameterSamples.Parameter),
					.bTruncated    = bTruncated,
					.Points        = CombineWaveInstanceSamples(ParameterSamples.Parameter, ParameterSamples.Samples) });
			}
		}

		return Series;
	}
} // namespace UE::Audio::Insights::Queries
