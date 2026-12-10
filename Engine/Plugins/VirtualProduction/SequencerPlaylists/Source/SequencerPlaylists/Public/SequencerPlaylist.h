// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SequencerPlaylist.generated.h"


class USequencerPlaylistItem;


UCLASS(BlueprintType)
class USequencerPlaylist : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, AssetRegistrySearchable, BlueprintReadWrite, Category="SequencerPlaylists")
	FText Description;

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category="SequencerPlaylists")
	TArray<TObjectPtr<USequencerPlaylistItem>> Items;
};
