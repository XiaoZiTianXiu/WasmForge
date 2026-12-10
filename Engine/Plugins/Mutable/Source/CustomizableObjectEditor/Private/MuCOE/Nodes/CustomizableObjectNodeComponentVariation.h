// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNodeVariation.h"

#include "CustomizableObjectNodeComponentVariation.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API

struct FCustomizableObjectComponentVariation;


UENUM(BlueprintType)
enum class ECustomizableObjectNodeComponentVariationType : uint8
{
	Tag 		UMETA(DisplayName = "Tag"),
	State 		UMETA(DisplayName = "State"),
};


UCLASS(MinimalAPI)
class UCustomizableObjectNodeComponentVariation : public UCustomizableObjectNodeVariation
{
public:
	GENERATED_BODY()

	//UPROPERTY(EditAnywhere, Category = CustomizableObject)
	//ECustomizableObjectNodeComponentVariationType Type = ECustomizableObjectNodeComponentVariationType::Tag;

public:
	// UCustomizableObjectNode interface
	UE_API virtual bool IsSingleOutputNode() const override;
	
	// UCustomizableObjectNodeVariation interface
	UE_API virtual FName GetCategory() const override;
	UE_API virtual bool IsInputPinArray() const override;
};

#undef UE_API
