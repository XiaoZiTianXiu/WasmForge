// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_PSDDocument.h"

#include "PSDDocument.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_PSDDocument"

FText UAssetDefinition_PSDDocument::GetAssetDisplayName() const
{
	return LOCTEXT("AssetDefinitionDisplayName", "PSD Document");
}

FLinearColor UAssetDefinition_PSDDocument::GetAssetColor() const
{
	return FLinearColor::Blue;
}

TSoftClassPtr<UObject> UAssetDefinition_PSDDocument::GetAssetClass() const
{
	return UPSDDocument::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_PSDDocument::GetAssetCategories() const
{
	static const auto Categories = { EAssetCategoryPaths::Texture };
	return Categories;
}

bool UAssetDefinition_PSDDocument::CanImport() const
{
	return true;
}

#undef LOCTEXT_NAMESPACE
