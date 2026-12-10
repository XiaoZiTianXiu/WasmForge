// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Interfaces/ITargetPlatformSettings.h"
#include "UObject/NameTypes.h"

class FString;
class FConfigCacheIni;
class USoundWave;
class IAudioFormat;

namespace Audio
{
	class FAudioFormatSettings
	{
	public:
		ENGINE_API FAudioFormatSettings(FConfigCacheIni* InConfigSystem, const FString& InConfigFilename, const FString& IniPlatformName);

		~FAudioFormatSettings() = default;

		ENGINE_API FName GetWaveFormat(const USoundWave* Wave) const;
		ENGINE_API void GetAllWaveFormats(TArray<FName>& OutFormats) const;
		ENGINE_API void GetWaveFormatModuleHints(TArray<FName>& OutHints) const;

		FName GetFallbackFormat() const { return FallbackFormat; }

	private:
		ENGINE_API void ReadConfiguration(FConfigCacheIni*, const FString& InConfigFilename);

		struct FPlatformWaveState;
		friend struct FPlatformWaveState;
				
		bool IsFormatAllowed(const FPlatformWaveState& InWave) const;
		const IAudioFormat* FindFormat(const FName& InFormatName) const;

		FName IniPlatformName;
		TArray<FName> AllWaveFormats;
		TArray<FName> WaveFormatModuleHints;
		FName PlatformFormat;
		FName PlatformStreamingFormat;
		FName FallbackFormat;
		/** [Audio] bRestrictToAllWaveFormats: a wave whose format is not in AllWaveFormats cooks as FallbackFormat (a platform can move
		 *  the waves set to one codec onto another, e.g. BINKA to RADA) */
		bool bRestrictToAllWaveFormats = false;
		mutable FCriticalSection AudioFormatCacheCs;
		mutable TMap<FName, IAudioFormat*> AudioFormatCache;
	};

	
}
