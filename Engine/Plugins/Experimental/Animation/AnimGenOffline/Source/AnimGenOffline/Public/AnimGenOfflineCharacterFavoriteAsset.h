// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineEditorOnlyDataAsset.h"
#include "AnimGenOfflineCharacterFavoriteAsset.generated.h"

struct FAssetData;

// A project-owned character favorite. Its captured image is stored as the asset's custom thumbnail.
UCLASS(BlueprintType)
class ANIMGENOFFLINE_API UAnimGenOfflineCharacterFavoriteAsset : public UAnimGenOfflineEditorOnlyDataAsset
{
	GENERATED_BODY()

public:
	virtual void Serialize(FArchive& Ar) override;
	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;
	static bool ReadRegistryFavorite(const FAssetData& AssetData, FAnimGenOfflineCharacterFavorite& OutFavorite);
	UPROPERTY(EditAnywhere, Category="Character Favorite", meta=(ShowOnlyInnerProperties))
	FAnimGenOfflineCharacterFavorite Favorite;

	// True when this asset overrides a registered plugin default. Plugin thumbnails remain read-only.
	UPROPERTY(VisibleAnywhere, Category="Character Favorite")
	bool bOverridesPluginDefault = false;
};
