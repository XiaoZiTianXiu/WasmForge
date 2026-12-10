// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosCachingUSD/CacheAdapterHelpers.h"

#if USE_USD_SDK

#include "ChaosCachingUSD/Operations.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Paths.h"
#include "UnrealUSDWrapper.h" // for UnrealUSDWrapper::GetNativeFileFormats()
#include "UObject/Object.h"
#include "USDMemory.h"

namespace UE::ChaosCachingUSD
{
	bool ReadRecordedExtent(const UE::FUsdStage& Stage, const FString& PrimPath, uint32& OutNumFrames, float& OutDuration)
	{
		OutNumFrames = 0;
		OutDuration = 0.0f;

		FScopedUsdAllocs UsdAllocs;
		TArray<double> TimeSamples;
		if (!ReadTimeSamples(Stage, PrimPath, GetPointsAttrName(), TimeSamples) || TimeSamples.IsEmpty())
		{
			return false;
		}

		double MinSample = TimeSamples[0];
		double MaxSample = TimeSamples[0];
		for (const double Sample : TimeSamples)
		{
			MinSample = FMath::Min(MinSample, Sample);
			MaxSample = FMath::Max(MaxSample, Sample);
		}
		OutNumFrames = static_cast<uint32>(TimeSamples.Num());
		OutDuration = static_cast<float>(MaxSample - MinSample);
		return true;
	}

	bool GetCacheWriteBinaryUSD()
	{
		static IConsoleVariable* const CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("p.Chaos.Caching.USD.WriteBinary"));
		return CVar ? CVar->GetBool() : true;
	}

	bool GetCacheNoClobberUSD()
	{
		static IConsoleVariable* const CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("p.Chaos.Caching.USD.NoClobber"));
		return CVar ? CVar->GetBool() : true;
	}

	int32 GetCacheSaveFrequencyUSD()
	{
		static IConsoleVariable* const CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("p.Chaos.Caching.USD.SaveFrequency"));
		return CVar ? CVar->GetInt() : 10;
	}

	FString GetUSDCacheDirectory(const FString& CacheDirectorySetting)
	{
		// The setting is relative to the content dir but expressed with a "/Game" prefix rather than a relative path.
		const FString GamePrefix(TEXT("/Game"));
		FString CacheDir = CacheDirectorySetting;
		if (CacheDir.IsEmpty())
		{
			CacheDir = FPaths::Combine(FPaths::ProjectSavedDir(), FString(TEXT("SimCache")));
		}
		FPaths::NormalizeDirectoryName(CacheDir);
		if (CacheDir.StartsWith(GamePrefix))
		{
			CacheDir = FPaths::Combine(FPaths::ProjectContentDir(), CacheDir.RightChop(GamePrefix.Len()));
		}
		return CacheDir;
	}

	FString GetUSDCacheFileName(const UObject* Component, const TCHAR* FallbackName)
	{
		const UObject* CurrObject = Component;
		const AActor* Actor = nullptr;
		do
		{
			CurrObject = CurrObject ? CurrObject->GetOuter() : nullptr;
			Actor = Cast<AActor>(CurrObject);
		} while (CurrObject && !Actor);
		const UObject* ActorParent = Actor ? Actor->GetOuter() : nullptr;

		FString CompName;
		if (Component && ActorParent)
		{
			CompName = Component->GetPathName(ActorParent);
		}
		else if (Component)
		{
			Component->GetName(CompName);
		}
		if (!CompName.Len())
		{
			CompName = FString(FallbackName);
		}
		return CompName;
	}

	FString GetUSDCacheFilePathRO(const FString& CacheDirectory, const UObject* Component, const TCHAR* FallbackName, const bool bWriteBinary)
	{
		const FString CompName = GetUSDCacheFileName(Component, FallbackName);

		// Prefer an existing file in any supported USD format.
		const TArray<FString> SupportedFormats = UnrealUSDWrapper::GetNativeFileFormats();
		for (const FString& Ext : SupportedFormats)
		{
			const FString FilePath = FPaths::Combine(CacheDirectory, FString::Printf(TEXT("%s.%s"), *CompName, *Ext));
			if (FPaths::FileExists(FilePath))
			{
				return FilePath;
			}
		}

		// Fall back on the format we are currently set to write.
		const FString Ext = bWriteBinary ? FString(TEXT("usd")) : FString(TEXT("usda"));
		return FPaths::Combine(CacheDirectory, FString::Printf(TEXT("%s.%s"), *CompName, *Ext));
	}
}

#endif // USE_USD_SDK
