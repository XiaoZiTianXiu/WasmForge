// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialFunctionInstance.h"
#include "MaterialFunctionMaterialLayer.generated.h"

/**
 * Specialized Material Function that acts as a layer
 */
UCLASS(hidecategories=object, MinimalAPI)
class UMaterialFunctionMaterialLayer : public UMaterialFunction
{
	GENERATED_BODY()
};

/**
* Specialized Material Function Instance that instances a layer
*/
UCLASS(hidecategories = object, MinimalAPI)
class UMaterialFunctionMaterialLayerInstance : public UMaterialFunctionInstance
{
	GENERATED_BODY()
};
