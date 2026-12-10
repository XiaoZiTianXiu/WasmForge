// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Vector2D.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"

namespace UE::AnimGenOffline
{
	struct FAnimGenOfflineCharacterFavoriteUsage
	{
		FName FavoriteId;
		FDateTime LastUsedUtc;

		bool operator==(const FAnimGenOfflineCharacterFavoriteUsage& Other) const
		{
			return FavoriteId == Other.FavoriteId && LastUsedUtc == Other.LastUsedUtc;
		}
	};

	struct FAnimGenOfflineAddCharacterWindowPlacement
	{
		FVector2D ScreenPosition = FVector2D::ZeroVector;
		FVector2D ClientSize = FVector2D::ZeroVector;
		bool bIsMaximized = false;
		float ConfigurationPanelFraction = 0.43f;

		bool IsValid() const;

		bool operator==(const FAnimGenOfflineAddCharacterWindowPlacement& Other) const
		{
			return ScreenPosition == Other.ScreenPosition && ClientSize == Other.ClientSize &&
				bIsMaximized == Other.bIsMaximized && ConfigurationPanelFraction == Other.ConfigurationPanelFraction;
		}
	};

	class FAnimGenOfflineCharacterFavoriteUsageStore
	{
	public:
		static FString GetDefaultFilename();
		explicit FAnimGenOfflineCharacterFavoriteUsageStore(FString InFilename = GetDefaultFilename(), FString InLegacyFilename = FString());

		// Missing state is an empty cache. Malformed state is left untouched and reported in the log.
		bool Load();
		bool RecordUse(FName FavoriteId);

		// Entries are stored in usage order, newest first, including when the system clock changes.
		// Recording a use trims the oldest entries, so the history never grows without bound.
		const TArray<FAnimGenOfflineCharacterFavoriteUsage>& GetEntries() const;
		const TOptional<FAnimGenOfflineAddCharacterWindowPlacement>& GetAddCharacterWindowPlacement() const;
		bool SetAddCharacterWindowPlacement(const FAnimGenOfflineAddCharacterWindowPlacement& Placement);

	private:
		bool Save() const;

		FString Filename;
		FString LegacyFilename;
		bool bLoadedLegacyState = false;
		TArray<FAnimGenOfflineCharacterFavoriteUsage> Entries;
		TOptional<FAnimGenOfflineAddCharacterWindowPlacement> AddCharacterWindowPlacement;
	};
}
