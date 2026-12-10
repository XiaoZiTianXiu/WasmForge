// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ClothingAssetFactoryInterface.h"
#include "ClothAssetSKMClothingAssetFactory.generated.h"

UCLASS(MinimalAPI)
class UChaosClothAssetSKMClothingAssetFactory : public UClothingAssetFactoryBase
{
	GENERATED_BODY()
public:
	UChaosClothAssetSKMClothingAssetFactory(const FObjectInitializer& ObjectInitializer);

	//~ Begin UClothingAssetFactoryBase Interface
	virtual const UClass* GetSupportedSourceAssetType() const override;

	virtual TArray<UClothingAssetBase*> CreateFromSourceAsset(USkeletalMesh* TargetMesh, const UObject* SourceAsset) const override;

	virtual UClothingAssetBase* CreateFromSkeletalMesh(USkeletalMesh* TargetMesh, FSkeletalMeshClothBuildParams& Params) override
	{
		return nullptr;  // TODO: Implement create from skeletal mesh
	}

	UE_DEPRECATED_OVERRIDE(5.7, "Use UClothingAssetFactory::CreateFromSourceAsset() instead.")
	virtual UClothingAssetBase* CreateFromExistingCloth(USkeletalMesh* /*TargetMesh*/, USkeletalMesh* /*SourceMesh*/, UClothingAssetBase* /*SourceAsset*/) override
	{
		return nullptr;  // TODO: Implement create from another clothing data
	}

	virtual UClothingAssetBase* ImportLodToClothing(USkeletalMesh* TargetMesh, FSkeletalMeshClothBuildParams& Params) override
	{
		return nullptr;
	}
	//~ End UClothingAssetFactoryBase Interface
};
