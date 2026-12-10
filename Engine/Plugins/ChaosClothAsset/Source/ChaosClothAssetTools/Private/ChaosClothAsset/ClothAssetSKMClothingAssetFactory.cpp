// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothAsset/ClothAssetSKMClothingAssetFactory.h"
#include "ChaosClothAsset/ClothAssetBase.h"
#include "Engine/SkeletalMesh.h"
#include "ChaosClothAsset/ClothAssetSKMClothingAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ClothAssetSKMClothingAssetFactory)

UChaosClothAssetSKMClothingAssetFactory::UChaosClothAssetSKMClothingAssetFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

const UClass* UChaosClothAssetSKMClothingAssetFactory::GetSupportedSourceAssetType() const
{
	return UChaosClothAssetBase::StaticClass();
}

TArray<UClothingAssetBase*> UChaosClothAssetSKMClothingAssetFactory::CreateFromSourceAsset(USkeletalMesh* TargetMesh, const UObject* SourceAsset) const
{
	TArray<UClothingAssetBase*> ClothingAssets;
	if (const UChaosClothAssetBase* const ClothAsset = Cast<UChaosClothAssetBase>(SourceAsset))
	{
		const FName AssetName = StaticFindObject(UClothingAssetBase::StaticClass(), TargetMesh, *ClothAsset->GetName()) ?
			MakeUniqueObjectName(TargetMesh, UClothingAssetBase::StaticClass(), ClothAsset->GetFName()) :
			ClothAsset->GetFName();
		UChaosClothAssetSKMClothingAsset* const ClothAssetSKMClothingAsset = NewObject<UChaosClothAssetSKMClothingAsset>(TargetMesh, AssetName);
		ClothAssetSKMClothingAsset->SetAsset(Cast<UChaosClothAssetBase>(SourceAsset));
		ClothingAssets.Emplace(ClothAssetSKMClothingAsset);
	}
	return ClothingAssets;
}
