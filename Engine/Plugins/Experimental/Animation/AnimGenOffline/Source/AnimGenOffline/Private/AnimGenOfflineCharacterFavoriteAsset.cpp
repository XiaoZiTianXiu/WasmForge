// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "Serialization/Archive.h"

#include "AnimGenOfflineVersion.h"
#include "AssetRegistry/AssetData.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineCharacterFavoriteAsset)

void UAnimGenOfflineCharacterFavoriteAsset::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(UE::AnimGenOffline::FAnimGenOfflineVersion::GUID);
	Super::Serialize(Ar);
}

void UAnimGenOfflineCharacterFavoriteAsset::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);
	FString Metadata;
	FAnimGenOfflineCharacterFavorite RegistryFavorite = Favorite;
	FAnimGenOfflineCharacterFavorite::StaticStruct()->ExportText(Metadata, &RegistryFavorite, &RegistryFavorite, nullptr, PPF_None, nullptr);
	Context.AddTag(FAssetRegistryTag("AnimGenFavoriteV2", Metadata, FAssetRegistryTag::TT_Hidden));
	Context.AddTag(FAssetRegistryTag("AnimGenOverridesDefault", bOverridesPluginDefault ? TEXT("1") : TEXT("0"), FAssetRegistryTag::TT_Hidden));
}

bool UAnimGenOfflineCharacterFavoriteAsset::ReadRegistryFavorite(const FAssetData& AssetData, FAnimGenOfflineCharacterFavorite& OutFavorite)
{
	FString Metadata;
	if (!AssetData.GetTagValue("AnimGenFavoriteV2", Metadata))
	{
		return false;
	}
	FAnimGenOfflineCharacterFavorite Parsed;
	if (!FAnimGenOfflineCharacterFavorite::StaticStruct()->ImportText(*Metadata, &Parsed, nullptr, PPF_None, nullptr, TEXT("AnimGenFavoriteV2")))
	{
		return false;
	}
	OutFavorite = MoveTemp(Parsed);
	return true;
}

