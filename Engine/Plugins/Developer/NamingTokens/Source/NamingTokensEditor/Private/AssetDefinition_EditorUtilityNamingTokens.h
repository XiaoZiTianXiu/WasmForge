// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Script/AssetDefinition_Blueprint.h"

#include "AssetDefinition_EditorUtilityNamingTokens.generated.h"

/** Asset definition for a UEditorUtilityNamingTokens asset */
UCLASS()
class UAssetDefinition_EditorUtilityNamingTokens : public UAssetDefinition_Blueprint
{
	GENERATED_BODY()

public:
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	virtual FText GetAssetDisplayName() const override;
	virtual const FSlateBrush* GetThumbnailBrush(const FAssetData& InAssetData, const FName InClassName) const override;
};
