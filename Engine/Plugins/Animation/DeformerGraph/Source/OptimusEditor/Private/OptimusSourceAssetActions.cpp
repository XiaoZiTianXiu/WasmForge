// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OptimusSourceAssetActions.h"
#include "OptimusSource.h"

FOptimusSourceAssetActions::FOptimusSourceAssetActions(EAssetTypeCategories::Type InAssetCategoryBit)
	: AssetCategoryBit(InAssetCategoryBit)
{
}

FText FOptimusSourceAssetActions::GetName() const
{
	return NSLOCTEXT("AssetTypeActions", "OptimusSourceAssetName", "Deformer Source Library");
}

FColor FOptimusSourceAssetActions::GetTypeColor() const
{
	return FColor::Turquoise;
}

UClass* FOptimusSourceAssetActions::GetSupportedClass() const
{
	return UOptimusSource::StaticClass();
}

uint32 FOptimusSourceAssetActions::GetCategories()
{
	return AssetCategoryBit;
}

const TArray<FText>& FOptimusSourceAssetActions::GetSubMenus() const
{
	static const TArray<FText> SubMenus
	{
		NSLOCTEXT("AssetTypeActions", "AnimDeformersSubMenu", "Deformers")
	};
	return SubMenus;
}
