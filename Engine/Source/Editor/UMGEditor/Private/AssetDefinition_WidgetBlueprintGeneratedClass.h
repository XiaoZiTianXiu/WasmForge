// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WidgetBlueprint.h"
#include "AssetDefinitionDefault.h"

#include "AssetDefinition_WidgetBlueprintGeneratedClass.generated.h"

UCLASS()
class UAssetDefinition_WidgetBlueprintGeneratedClass : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	UAssetDefinition_WidgetBlueprintGeneratedClass();
	virtual ~UAssetDefinition_WidgetBlueprintGeneratedClass() override;
	
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	// UAssetDefinition End
};