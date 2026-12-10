// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNodeParameter.h"

#include "CONodeBoolParameter.generated.h"

UCLASS()
class UCONodeBoolParameter : public UCustomizableObjectNodeParameter
{
public:
	GENERATED_BODY()
	
	// CustomizableObjectNodeParameter interface
	virtual FName GetCategory() const override;
	
	/** Default value of the parameter. */
	UPROPERTY(EditAnywhere, Category=CustomizableObject)
	bool DefaultValue;
};