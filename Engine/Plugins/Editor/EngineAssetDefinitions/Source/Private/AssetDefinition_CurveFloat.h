// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetDefinition_Curve.h"
#include "Curves/CurveFloat.h"

#include "AssetDefinition_CurveFloat.generated.h"

UCLASS()
class UAssetDefinition_CurveFloat : public UAssetDefinition_Curve
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_CurveFloat", "Float Curve"); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UCurveFloat::StaticClass(); }
	// UAssetDefinition End
};
