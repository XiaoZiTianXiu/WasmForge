// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VectorField/VectorField.h"
#include "AssetDefinitionDefault.h"

#include "AssetDefinition_VectorField.generated.h"

UCLASS()
class UAssetDefinition_VectorField : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_VectorField", "Vector Field"); }
	virtual FLinearColor GetAssetColor() const override { return FLinearColor(FColor(200,128,128)); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UVectorField::StaticClass(); }
	// UAssetDefinition End
};
