// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphPin.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeBoolLogicOp.generated.h"

class UCustomizableObjectNodeRemapPins;

namespace ENodeTitleType { enum Type : int; }


/** The logic operation that the Bool Logic Operation node applies to its inputs. */
UENUM(BlueprintType)
enum class EBoolLogicOperation : uint8
{
	And	UMETA(DisplayName = "AND"),
	Or	UMETA(DisplayName = "OR")
};


UCLASS()
class UCONodeBoolLogicOp : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()

	UCONodeBoolLogicOp();

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

	virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	virtual void AddPinFromUI() override;
	virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	virtual bool CustomRemovePin(UEdGraphPin& Pin) override;

	/** Create a new bool input pin. The Index gives the pin its name. */
	UEdGraphPin* CreateBoolInputPin(const uint16& Index);

protected:
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;

private:
	bool IsInputBoolPin(const UEdGraphPin& Pin) const;

public:

	/** The logic operation that the node applies to the input pins. */
	UPROPERTY(EditAnywhere, Category = BoolLogicOperation)
	EBoolLogicOperation Operation;

	/** The input pins that hold the operands. The node applies the operation from the first pin to the last pin. */
	UPROPERTY()
	TArray<FEdGraphPinReference> InputBoolPinReferences;

private:
	static constexpr uint16 MinInputPinCount = 2;
};
