// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphPin.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodePrimitiveUnaryOp.generated.h"

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;


/** Authoring counterpart of FPrimitiveExpr::EOpType, restricted to the operations that take a single
  * operand. The rest fold over any number of operands and live in UCONodePrimitiveOp. */
UENUM()
enum class EMutablePrimitiveUnaryOperation : uint8
{
	Negate			UMETA(DisplayName = "Negate")
};


UCLASS()
class UCONodePrimitiveUnaryOp : public UCustomizableObjectNode
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = PrimitiveOperation)
	EMutablePrimitiveUnaryOperation Operation = EMutablePrimitiveUnaryOperation::Negate;

	UPROPERTY()
	FEdGraphPinReference InputPin;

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
