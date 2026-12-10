// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "MaterialEditor/DEditorParameterValue.h"
#include "Materials/MaterialLayersFunctions.h"
#include "DEditorMaterialLayersParameterValue.generated.h"

// FMaterialLayersFunctions are no longer treated as material parameters, so this should maybe be refactored at some point
UCLASS(hidecategories = Object, collapsecategories, MinimalAPI)
class UDEditorMaterialLayersParameterValue : public UDEditorParameterValue
{
	GENERATED_UCLASS_BODY()

	UPROPERTY(EditAnywhere, Category=DEditorMaterialLayersParameterValue)
	struct FMaterialLayersFunctions ParameterValue;

	virtual FName GetDefaultGroupName() const override { return TEXT("Material Layers Parameter Values"); }
};
