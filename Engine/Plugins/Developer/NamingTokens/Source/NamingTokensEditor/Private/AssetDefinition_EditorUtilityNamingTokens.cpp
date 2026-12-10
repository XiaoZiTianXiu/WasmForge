// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_EditorUtilityNamingTokens.h"

#include "EditorUtilityNamingTokens.h"
#include "NamingTokensStyle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_EditorUtilityNamingTokens)

TSoftClassPtr<UObject> UAssetDefinition_EditorUtilityNamingTokens::GetAssetClass() const
{
	return UEditorUtilityNamingTokens::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_EditorUtilityNamingTokens::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = { FAssetCategoryPath(EAssetCategoryPaths::Misc) };
	return Categories;
}

FText UAssetDefinition_EditorUtilityNamingTokens::GetAssetDisplayName() const
{
	return NSLOCTEXT("AssetDefinition_EditorUtilityNamingTokens", "AssetDefinition_EditorUtilityNamingTokens_DisplayName", "Naming Tokens Editor Utility");
}

const FSlateBrush* UAssetDefinition_EditorUtilityNamingTokens::GetThumbnailBrush(const FAssetData& InAssetData, const FName InClassName) const
{
	return FNamingTokensStyle::Get().GetBrush("ClassThumbnail.NamingTokens");
}
