// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VectorField/VectorFieldStatic.h"
#include "AssetDefinition_VectorField.h"

#include "AssetDefinition_VectorFieldStatic.generated.h"

UCLASS()
class UAssetDefinition_VectorFieldStatic : public UAssetDefinition_VectorField
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_VectorFieldStatic", "Static Vector Field"); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UVectorFieldStatic::StaticClass(); }
	virtual bool CanImport() const override { return true; }
	// UAssetDefinition End
};
