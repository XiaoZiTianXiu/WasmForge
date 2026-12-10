// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNodeParameter.h"
#include "MuCO/CustomizableObjectParameterTypeDefinitions.h"

#include "CONodePrimitiveParameter.generated.h"


UCLASS()
class UCONodePrimitiveParameter : public UCustomizableObjectNodeParameter
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = CustomizableObject, meta = (ExcludeBaseStruct, DisplayName = "Primitive Type"))
	TInstancedStruct<FCustomizableObjectPrimitive> DefaultValue;

	// CustomizableObjectNodeParameter interface
	virtual FName GetCategory() const override;
};
