// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SearchUserSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SearchUserSettings)

USearchUserSettings::USearchUserSettings()
{
	DefaultOptions.ParallelDownloads = 100;
	DefaultOptions.DownloadProcessRate = 30;
	DefaultOptions.AssetScanRate = 1000;

	BackgroundtOptions.ParallelDownloads = 1;
	BackgroundtOptions.DownloadProcessRate = 30;
	BackgroundtOptions.AssetScanRate = 200;
}

const FSearchPerformance& USearchUserSettings::GetPerformanceOptions() const
{
	return (SearchInForeground > 0) ? DefaultOptions : BackgroundtOptions;
}
