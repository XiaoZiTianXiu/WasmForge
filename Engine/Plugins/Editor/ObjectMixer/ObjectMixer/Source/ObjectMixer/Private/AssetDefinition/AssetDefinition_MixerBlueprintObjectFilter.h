// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ObjectFilter/ObjectMixerEditorObjectFilter.h"
#include "Script/AssetDefinition_Blueprint.h"
#include "AssetDefinition_MixerBlueprintObjectFilter.generated.h"

UCLASS()
class UAssetDefinition_MixerBlueprintObjectFilter : public UAssetDefinition_Blueprint
{
	GENERATED_BODY()
public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetDefinition", "AssetDefinition_MixerBlueprintObjectFilter", "Object Mixer Filter"); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UObjectMixerBlueprintObjectFilter::StaticClass(); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override
	{
		static const TArray<FAssetCategoryPath> Categories = 
			{
				FAssetCategoryPath(EAssetCategoryPaths::Misc, NSLOCTEXT("AssetDefinition", "AssetDefinition_MixerBlueprintObjectFilterSubMenu", "Other"), ECategoryMenuType::Section)
			};
		return Categories;
	}
	// UAssetDefinition End
};
