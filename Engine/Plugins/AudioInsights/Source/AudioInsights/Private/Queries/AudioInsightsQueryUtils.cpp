// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Queries/AudioInsightsQueryUtils.h"

#include "Math/NumericLimits.h"

#if WITH_EDITOR
#include "AudioDeviceManager.h"
#endif // WITH_EDITOR

namespace UE::Audio::Insights::Queries
{
	bool MatchesFilter(const FAudioInsightsQueryFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName)
	{
		const bool bMatchesAssetPath = InFilter.AssetPaths.IsEmpty() || InFilter.AssetPaths.Contains(InAssetPath);
		const bool bMatchesName      = InFilter.NameContains.IsEmpty() || InDisplayName.Contains(InFilter.NameContains, ESearchCase::IgnoreCase);

		return bMatchesAssetPath && bMatchesName;
	}

	bool IsAudioDeviceIdInRange(const int64 InDeviceId)
	{
		return InDeviceId == INDEX_NONE || (InDeviceId >= 0 && InDeviceId <= static_cast<int64>(MAX_uint32));
	}

	bool IsKnownAudioDevice(const int64 InDeviceId)
	{
		if (InDeviceId == INDEX_NONE)
		{
			return true;
		}

		if (!IsAudioDeviceIdInRange(InDeviceId))
		{
			return false;
		}

#if WITH_EDITOR
		const FAudioDeviceManager* const DeviceManager = FAudioDeviceManager::Get();

		return DeviceManager && DeviceManager->IsValidAudioDevice(static_cast<::Audio::FDeviceId>(InDeviceId));
#else
		return true;
#endif // WITH_EDITOR
	}

	bool IsHistoryTruncated(const FAudioInsightsCacheManager& InCacheManager, const double InStartTime)
	{
		return InStartTime < InCacheManager.GetCacheStartTimeStamp();
	}
} // namespace UE::Audio::Insights::Queries
