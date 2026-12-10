// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphPin.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodePrimitiveOp.generated.h"

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;


UENUM()
enum class EMutablePrimitiveOperation : uint8
{
	Union			UMETA(DisplayName = "Union"),
	Intersection	UMETA(DisplayName = "Intersection"),
	Subtraction		UMETA(DisplayName = "Subtraction"),
	ExclusiveOr		UMETA(DisplayName = "Exclusive Or")
};


UCLASS()
class UCONodePrimitiveOp : public UCustomizableObjectNode
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = PrimitiveOperation)
	EMutablePrimitiveOperation Operation = EMutablePrimitiveOperation::Union;

	/** Operands in evaluation order. */
	UPROPERTY()
	TArray<FEdGraphPinReference> InputPinReferences;

	UPROPERTY()
	FEdGraphPinReference OutputPin;

	// EdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

	// UCustomizableObjectNode interface
	virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	virtual void AddPinFromUI() override;
	virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	virtual bool CustomRemovePin(UEdGraphPin& Pin) override;
	virtual bool IsAffectedByLOD() const override { return false; }

protected:

	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;

private:

	bool IsInputPrimitivePin(const UEdGraphPin& Pin) const;
	UEdGraphPin* CreatePrimitiveInputPin(const uint16& Index);

	static constexpr uint16 MinInputPinCount = 2;
};
