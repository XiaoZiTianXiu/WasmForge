// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Queries/AudioInsightsMixQueryUtils.h"

#include "Queries/AudioInsightsQueryUtils.h"

namespace UE::Audio::Insights::Queries
{
	bool MatchesSubmixFilter(const FAudioInsightsSubmixFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const int64 InSubmixId)
	{
		const bool bMatchesSubmixId = InFilter.SubmixIds.IsEmpty() || InFilter.SubmixIds.Contains(InSubmixId);

		return bMatchesSubmixId && MatchesFilter(InFilter, InAssetPath, InDisplayName);
	}

	bool MatchesAudioBusFilter(const FAudioInsightsAudioBusFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const int64 InAudioBusId)
	{
		const bool bMatchesAudioBusId = InFilter.AudioBusIds.IsEmpty() || InFilter.AudioBusIds.Contains(InAudioBusId);

		return bMatchesAudioBusId && MatchesFilter(InFilter, InAssetPath, InDisplayName);
	}

	FMixHistoryBuilder::FMixHistoryBuilder(const bool bInTruncated)
		: bTruncated(bInTruncated)
	{
	}

	bool FMixHistoryBuilder::MarkSeen(const int64 InId)
	{
		bool bIsAlreadySeen = false;
		SeenIds.Add(InId, &bIsAlreadySeen);

		return !bIsAlreadySeen;
	}

	void FMixHistoryBuilder::AddEntry(const int64 InId, const FString& InAssetPath, const FString& InDisplayName)
	{
		if (!EntryIndices.Contains(InId))
		{
			EntryIndices.Add(InId, Entries.Add(FEntry{ .Id = InId, .AssetPath = InAssetPath, .DisplayName = InDisplayName }));
		}
	}

	void FMixHistoryBuilder::AddValue(const FName& InParameterName, const int64 InId, const double InTime, const float InValue)
	{
		if (const int32* const EntryIndex = EntryIndices.Find(InId))
		{
			Entries[*EntryIndex].FindOrAddPoints(InParameterName, INDEX_NONE).Add(FAudioInsightsDataPoint{ .Time = InTime, .Value = InValue });
		}
	}

	void FMixHistoryBuilder::AddChannelValues(const FName& InParameterName, const int64 InId, const double InTime, TConstArrayView<float> InValues)
	{
		const int32* const EntryIndex = EntryIndices.Find(InId);
		if (EntryIndex == nullptr)
		{
			return;
		}

		FEntry& Entry = Entries[*EntryIndex];
		for (int32 Channel = 0; Channel < InValues.Num(); ++Channel)
		{
			Entry.FindOrAddPoints(InParameterName, Channel).Add(FAudioInsightsDataPoint{ .Time = InTime, .Value = InValues[Channel] });
		}
	}

	TArray<FAudioInsightsHistorySeries> FMixHistoryBuilder::Build() const
	{
		TArray<FAudioInsightsHistorySeries> Series;
		for (const FEntry& Entry : Entries)
		{
			for (const FSeries& EntrySeries : Entry.Series)
			{
				Series.Add(FAudioInsightsHistorySeries{
					.Id            = Entry.Id,
					.AssetPath     = Entry.AssetPath,
					.DisplayName   = Entry.DisplayName,
					.ParameterName = EntrySeries.ParameterName,
					.bTruncated    = bTruncated,
					.Points        = EntrySeries.Points,
					.Channel       = EntrySeries.Channel });
			}
		}

		return Series;
	}

	TArray<FAudioInsightsDataPoint>& FMixHistoryBuilder::FEntry::FindOrAddPoints(const FName& InParameterName, const int32 InChannel)
	{
		FSeries* const ExistingSeries = Series.FindByPredicate([&InParameterName, InChannel](const FSeries& InSeries)
		{
			return InSeries.ParameterName == InParameterName && InSeries.Channel == InChannel;
		});

		if (ExistingSeries)
		{
			return ExistingSeries->Points;
		}

		return Series.Add_GetRef(FSeries{ .ParameterName = InParameterName, .Channel = InChannel }).Points;
	}
} // namespace UE::Audio::Insights::Queries
