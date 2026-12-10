// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"
#include "CONodeMaterialConstant.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API

namespace ENodeTitleType { enum Type : int; }
class UCustomizableObjectNodeRemapPins;

UCLASS(MinimalAPI)
class UCONodeMaterialConstant : public UCustomizableObjectNode
{
public:

	GENERATED_BODY()

	// UCustomizableObjectNode interface
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
	
	/** Value of the Node. */
	UPROPERTY(EditAnywhere, Category = CustomizableObject)
	TSoftObjectPtr<UMaterialInterface> Material;

	// Begin EdGraphNode interface
	UE_API virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual FText GetTooltipText() const override;

	// UCustomizableObjectNode interface
	UE_API virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;

	UPROPERTY()
	FEdGraphPinReference MaterialPin;

	UPROPERTY()
	FEdGraphPinReference MaterialObjectPin;
};

#undef UE_API
