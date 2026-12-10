// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Script/AssetDefinition_Blueprint.h"

#include "AssetDefinition_EditorUtilityBlueprint.generated.h"

UCLASS()
class UAssetDefinition_EditorUtilityBlueprint : public UAssetDefinition_Blueprint
{
	GENERATED_BODY()
public:
	//~ UAssetDefinition_Blueprint Begin
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	//~ UAssetDefinition_Blueprint End
	
};
