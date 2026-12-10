// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HarmonixDsp/FusionSampler/FusionPatch.h"
#include "AssetDefinitionDefault.h"

#include "AssetDefinition_FusionPatch.generated.h"

struct FToolMenuContext;

UCLASS()
class UAssetDefinition_FusionPatch : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:

	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "FusionPatchDefinition", "Fusion Sampler Patch"); }
	virtual FLinearColor GetAssetColor() const override { return FLinearColor(80, 120, 255); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UFusionPatch::StaticClass(); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override
	{
		static const auto Categories = { EAssetCategoryPaths::Audio };
		return Categories;
	}
	virtual bool CanImport() const { return true; }

};

class FFusionPatchExtension
{
public:
	static void RegisterMenus();
	static void ExecuteCreateFusionPatch(const FToolMenuContext& MenuContext);
};