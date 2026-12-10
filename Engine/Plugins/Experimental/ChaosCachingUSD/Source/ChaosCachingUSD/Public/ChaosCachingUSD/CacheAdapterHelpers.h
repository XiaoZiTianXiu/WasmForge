// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#if USE_USD_SDK

#include "CoreMinimal.h"
#include "UsdWrappers/UsdStage.h"

class UObject;

namespace UE::ChaosCachingUSD
{
	// Reads the recorded extent (frame count and duration) of a points-cached prim from its USD time samples; false if there are none.
	CHAOSCACHINGUSD_API bool ReadRecordedExtent(const UE::FUsdStage& Stage, const FString& PrimPath, uint32& OutNumFrames, float& OutDuration);

	// Reads the shared p.Chaos.Caching.USD.WriteBinary CVar registered by ChaosFlesh, defaulting to true when absent.
	CHAOSCACHINGUSD_API bool GetCacheWriteBinaryUSD();
	// Reads the shared p.Chaos.Caching.USD.NoClobber CVar registered by ChaosFlesh, defaulting to true when absent.
	CHAOSCACHINGUSD_API bool GetCacheNoClobberUSD();
	// Reads the shared p.Chaos.Caching.USD.SaveFrequency CVar registered by ChaosFlesh, defaulting to 10 when absent.
	CHAOSCACHINGUSD_API int32 GetCacheSaveFrequencyUSD();

	// Resolves the on-disk USD cache directory from the FObservedComponent::USDCacheDirectory.Path setting.
	CHAOSCACHINGUSD_API FString GetUSDCacheDirectory(const FString& CacheDirectorySetting);
	// Derives the cache file base name from the component's actor-relative path, falling back to FallbackName.
	CHAOSCACHINGUSD_API FString GetUSDCacheFileName(const UObject* Component, const TCHAR* FallbackName);
	// Builds the read path for an existing cache by probing supported USD formats in CacheDirectory before falling back to the bWriteBinary format.
	CHAOSCACHINGUSD_API FString GetUSDCacheFilePathRO(const FString& CacheDirectory, const UObject* Component, const TCHAR* FallbackName, bool bWriteBinary);
}

#endif // USE_USD_SDK
