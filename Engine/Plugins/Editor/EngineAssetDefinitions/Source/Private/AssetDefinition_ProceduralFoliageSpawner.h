// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ProceduralFoliageSpawner.h"
#include "AssetDefinitionDefault.h"

#include "AssetDefinition_ProceduralFoliageSpawner.generated.h"

UCLASS()
class UAssetDefinition_ProceduralFoliageSpawner : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_ProceduralFoliageSpawner", "Procedural Foliage Spawner"); }
	virtual FLinearColor GetAssetColor() const override { return FLinearColor(FColor(7, 103, 7)); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UProceduralFoliageSpawner::StaticClass(); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override
	{
		static const auto Categories = { EAssetCategoryPaths::Foliage };
		return Categories;
	}
	//bool FAssetTypeActions_ProceduralFoliageSpawner::CanFilter()
	//{
	//	return GetDefault<UEditorExperimentalSettings>()->bProceduralFoliage;
	//}
	// UAssetDefinition End
};
