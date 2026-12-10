// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaPlateComponent.h"
#include "AssetDefinitionDefault.h"

#include "AssetDefinition_MediaPlate.generated.h"

UCLASS()
class UAssetDefinition_MediaPlate : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_MediaPlate", "Media Plate"); }
	virtual FLinearColor GetAssetColor() const override { return FLinearColor::Red; }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UMediaPlateComponent::StaticClass(); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override
	{
		static const auto Categories = { EAssetCategoryPaths::Media };
		return Categories;
	}
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
	// UAssetDefinition End
};
