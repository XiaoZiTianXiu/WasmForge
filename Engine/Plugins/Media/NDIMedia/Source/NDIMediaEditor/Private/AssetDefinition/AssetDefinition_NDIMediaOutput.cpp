// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_NDIMediaOutput.h"

#include "NDIMediaOutput.h"
#include "ToolMenus.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_NDIMediaOutput"

FText UAssetDefinition_NDIMediaOutput::GetAssetDisplayName() const
{
	return LOCTEXT("AssetDisplayName", "NDI Media Output");
}

FLinearColor UAssetDefinition_NDIMediaOutput::GetAssetColor() const
{
	// From NDI Brand Guidelines:  #6257FF
	return FLinearColor(FColor(98, 87, 255));
}

TSoftClassPtr<UObject> UAssetDefinition_NDIMediaOutput::GetAssetClass() const
{
	return UNDIMediaOutput::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_NDIMediaOutput::GetAssetCategories() const
{
	static const TArray<FAssetCategoryPath> Categories = { FAssetCategoryPath(EAssetCategoryPaths::Media, LOCTEXT("AssetDefinition_NDIMediaOutputSubMenu", "Media Sources + Outputs"), ECategoryMenuType::Section) };
	return Categories;
}

#undef LOCTEXT_NAMESPACE
