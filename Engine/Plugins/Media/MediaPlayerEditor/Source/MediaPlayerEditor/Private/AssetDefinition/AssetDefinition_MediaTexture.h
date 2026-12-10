// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "AssetDefinitionDefault.h"
#include "MediaTexture.h"
#include "AssetDefinition_MediaTexture.generated.h"

UCLASS()
class UAssetDefinition_MediaTexture : public UAssetDefinitionDefault
{
	GENERATED_BODY()
public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetDefinition", "AssetDefinition_MediaTexture", "Media Texture"); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UMediaTexture::StaticClass(); }
	virtual FLinearColor GetAssetColor() const override { return FColor::Red; }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override
	{
		static const auto Categories = 
		{
			FAssetCategoryPath(EAssetCategoryPaths::Media, NSLOCTEXT("AssetDefinition", "AssetDefinition_MediaTextureSubMenuMedia", "Basic"), ECategoryMenuType::Section),
			FAssetCategoryPath(EAssetCategoryPaths::Texture, NSLOCTEXT("AssetDefinition", "AssetDefinition_MediaTextureSubMenuTexture", "Other"), ECategoryMenuType::Section)
		};
		return Categories;
	}
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
	// UAssetDefinition End
};
