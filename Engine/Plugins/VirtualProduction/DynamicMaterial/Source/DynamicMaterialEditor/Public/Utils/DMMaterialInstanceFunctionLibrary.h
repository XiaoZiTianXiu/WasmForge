// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"

#include "Containers/ContainersFwd.h"
#include "DMEDefs.h"

#include "DMMaterialInstanceFunctionLibrary.generated.h"

class AActor;
class UDynamicMaterialInstance;
class UDynamicMaterialModel;
class UDynamicMaterialModelBase;
class UMaterial;
struct FDMObjectMaterialProperty;

/**
 * Material Instance Function Library
 */
UCLASS()
class UDMMaterialInstanceFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	DYNAMICMATERIALEDITOR_API static TArray<FDMObjectMaterialProperty> GetActorMaterialProperties(AActor* InActor);

	DYNAMICMATERIALEDITOR_API static bool SetMaterialInObject(FDMObjectMaterialProperty& InMaterialProperty, UDynamicMaterialInstance* InInstance);

	DYNAMICMATERIALEDITOR_API static UDynamicMaterialModel* CreateMaterialInObject(FDMObjectMaterialProperty& InMaterialProperty);
};
