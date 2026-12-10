// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioDefines.h"
#include "AudioInsightsTraceProviderBase.h"
#include "Cache/AudioInsightsCacheManager.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Queries/AudioInsightsQueryTypes.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/ReflectedTypeAccessors.h"

#define UE_API AUDIOINSIGHTS_API

// Helpers shared by the query functions of this module and of plugins that register their own providers.
namespace UE::Audio::Insights::Queries
{
	// Applies the shared filter fields: AssetPaths is an exact object path match, NameContains a case-insensitive substring of the display name. An empty filter matches everything.
	UE_API bool MatchesFilter(const FAudioInsightsQueryFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName);

	// INDEX_NONE or an id within the FDeviceId range. History queries only check this, since the cache keeps the data of destroyed devices.
	UE_API bool IsAudioDeviceIdInRange(const int64 InDeviceId);

	// INDEX_NONE (the device the UI world filter shows) is always known. In the editor an explicit id must belong to an existing audio device; standalone Unreal Insights has no device list and only rejects ids outside the FDeviceId range.
	UE_API bool IsKnownAudioDevice(const int64 InDeviceId);

	// True when InStartTime is earlier than the oldest data the cache still holds.
	UE_API bool IsHistoryTruncated(const FAudioInsightsCacheManager& InCacheManager, const double InStartTime);

	// Name of a parameter enum value, as reported in FAudioInsightsHistorySeries::ParameterName.
	template <typename ParameterEnumType>
	FName GetParameterName(const ParameterEnumType InParameter)
	{
		return FName(StaticEnum<ParameterEnumType>()->GetNameStringByValue(static_cast<int64>(InParameter)));
	}

	// Expects an id that passes IsAudioDeviceIdInRange; ids outside the FDeviceId range wrap to another device.
	template <typename EntryKey, typename EntryType>
	::Audio::FDeviceId ResolveDeviceId(const TDeviceDataMapTraceProvider<EntryKey, EntryType>& InProvider, const int64 InDeviceId)
	{
		return InDeviceId == INDEX_NONE ? InProvider.GetFilteredAudioDeviceID() : static_cast<::Audio::FDeviceId>(InDeviceId);
	}

	// Null when the provider holds no data for the device, including unknown ids and ids outside the FDeviceId range; check IsKnownAudioDevice first to tell them apart.
	template <typename EntryKey, typename EntryType>
	const typename TDeviceDataMapTraceProvider<EntryKey, EntryType>::FDeviceData* FindDeviceData(const TDeviceDataMapTraceProvider<EntryKey, EntryType>& InProvider, const int64 InDeviceId)
	{
		if (!IsAudioDeviceIdInRange(InDeviceId))
		{
			return nullptr;
		}

		return InProvider.GetDeviceDataMap().Find(ResolveDeviceId(InProvider, InDeviceId));
	}

	// Requested history parameters without repeats, in the order they were first requested.
	template <typename ParameterEnumType>
	TArray<ParameterEnumType> GetUniqueParameters(TConstArrayView<ParameterEnumType> InParameters)
	{
		TArray<ParameterEnumType> UniqueParameters;
		for (const ParameterEnumType Parameter : InParameters)
		{
			UniqueParameters.AddUnique(Parameter);
		}

		return UniqueParameters;
	}
} // namespace UE::Audio::Insights::Queries

#undef UE_API
