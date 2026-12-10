// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNodeParameter.h"
#include "Templates/SubclassOf.h"

#include "CONodeAnimClassParameter.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API

class UAnimInstance;
class UCustomizableObjectNodeRemapPins;


UCLASS(MinimalAPI)
class UCONodeAnimClassParameter : public UCustomizableObjectNodeParameter
{
public:
	GENERATED_BODY()

	/** Default value of the parameter. */
	UPROPERTY(EditAnywhere, Category = CustomizableObject)
	TSubclassOf<UAnimInstance> DefaultValue;

	// UCustomizableObjectNode interface
	UE_API virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;

	// CustomizableObjectNodeParameter interface
	UE_API virtual FName GetCategory() const override;
};

#undef UE_API
