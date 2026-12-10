// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosClothAsset/SkeletalMeshConverterClassProvider.h"
#include "SkeletalMeshConverter.generated.h"

UCLASS()
class UClothAssetEditorSkeletalMeshConverter : public UClothAssetSkeletalMeshConverter
{
	GENERATED_BODY()

public:
	/** Build a skeletal mesh from the specified Cloth Asset. */
	virtual bool ExportToSkeletalMesh(const class UChaosClothAssetBase& ClothAssetBase, class USkeletalMesh& SkeletalMesh) const override;
};
