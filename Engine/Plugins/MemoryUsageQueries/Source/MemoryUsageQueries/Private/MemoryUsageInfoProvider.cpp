// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MemoryUsageInfoProvider.h"

uint64 IMemoryUsageInfoProvider::GetAssetMemoryUsage(FName Asset, FOutputDevice* ErrorOutput) const
{
	ErrorOutput->Logf(TEXT("MemoryUsageInfoProvider Error: No provider is available."));
	return 0U;
}
uint64 IMemoryUsageInfoProvider::GetAssetsMemoryUsage(const TSet<FName>& Assets, FOutputDevice* ErrorOutput) const
{
	ErrorOutput->Logf(TEXT("MemoryUsageInfoProvider Error: No provider is available."));
	return 0U;
}
uint64 IMemoryUsageInfoProvider::GetAssetsMemoryUsageWithSize(const TSet<FName>& Assets, TMap<FName, uint64>& OutSizes, FOutputDevice* ErrorOutput) const
{
	ErrorOutput->Logf(TEXT("MemoryUsageInfoProvider Error: No provider is available."));
	return 0U;
}
void IMemoryUsageInfoProvider::GetAllAssetsWithSize(TMap<FName, uint64>& OutAssets, FOutputDevice* ErrorOutput) const
{
	ErrorOutput->Logf(TEXT("MemoryUsageInfoProvider Error: No provider is available."));
}
