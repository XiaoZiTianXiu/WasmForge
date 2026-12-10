// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/Texture2D.h"
#include "AssetDefinition_Texture.h"

#include "AssetDefinition_Texture2D.generated.h"

UCLASS(MinimalAPI)
class UAssetDefinition_Texture2D : public UAssetDefinition_Texture
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_Texture2D", "Texture"); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UTexture2D::StaticClass(); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override
	{
		static const auto Categories = { EAssetCategoryPaths::Texture, EAssetCategoryPaths::Basic };
		return Categories;
	}
	// UAssetDefinition End
};
