// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "AssetDefinitionDefault.h"
#include "Slate/SlateVectorArtData.h"
#include "AssetDefinition_SlateVectorArtData.generated.h"

UCLASS()
class UAssetDefinition_SlateVectorArtData : public UAssetDefinitionDefault
{
	GENERATED_BODY()
public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetDefinition", "AssetDefinition_SlateVectorArtData", "Slate Vector Art Data"); }
	virtual FLinearColor GetAssetColor() const override { return FColor(105, 165, 60); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return USlateVectorArtData::StaticClass(); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override
	{
		static const auto Categories = { FAssetCategoryPath(EAssetCategoryPaths::UI, NSLOCTEXT("AssetDefinition", "AssetDefinition_SlateVectorArtDataSubMenu", "Slate"), ECategoryMenuType::Section) };
		return Categories;
	}
	// UAssetDefinition End
};
