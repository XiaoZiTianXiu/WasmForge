// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ProfilingDebugging/CookStats.h"

#if ENABLE_COOK_STATS

#include "AnalyticsEventAttribute.h"
#include "Containers/Map.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "DerivedDataCacheUsageStats.h"

namespace CookProfiling
{
	extern const char* AssetTypesToAccumulate[];

	UNREALED_API void CollectAccumulatedDDCStats(
		TArray<FDerivedDataCacheResourceStat> DDCResourceUsageStats,
		TMap<FString, FDerivedDataCacheResourceStat>& StatsPerAssetType);

	UNREALED_API void CollectAttributesForAccumulatedDDCUsageStats(
		TMap<FString, FDerivedDataCacheResourceStat> StatsPerAssetType,
		TArray<FAnalyticsEventAttribute>& Attributes);

	UNREALED_API void GatherAccumulatedDDCStats(
		TArray<FAnalyticsEventAttribute>& Attributes);
}

#endif