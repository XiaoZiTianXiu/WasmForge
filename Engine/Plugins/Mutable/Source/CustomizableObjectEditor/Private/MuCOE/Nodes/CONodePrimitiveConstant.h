// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCO/CustomizableObjectParameterTypeDefinitions.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodePrimitiveConstant.generated.h"

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;


UCLASS()
class UCONodePrimitiveConstant : public UCustomizableObjectNode
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = CustomizableObject, meta = (ExcludeBaseStruct, DisplayName = "Primitive Type"))
	TInstancedStruct<FCustomizableObjectPrimitive> Value;


	UPROPERTY()
	FEdGraphPinReference OutputPin;

	// EdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

	// UCustomizableObjectNode interface
	virtual bool IsAffectedByLOD() const override { return false; }

protected:

	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
};
