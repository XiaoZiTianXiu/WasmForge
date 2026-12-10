// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphPin.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CustomizableObjectNodeFloatArithmeticOp.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;
class UEdGraphPin;
class UObject;
struct FPropertyChangedEvent;


UENUM(BlueprintType)
enum class EFloatArithmeticOperation : uint8
{
	E_Add 	UMETA(DisplayName = "+"),
	E_Sub 	UMETA(DisplayName = "-"),
	E_Mul	UMETA(DisplayName = "x"),
	E_Div	UMETA(DisplayName = "/")
};

UCLASS(MinimalAPI)
class UCustomizableObjectNodeFloatArithmeticOp : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()

	UE_API UCustomizableObjectNodeFloatArithmeticOp();

	// Begin EdGraphNode interface
	UE_API virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual FText GetTooltipText() const override;

	// UCustomizableObjectNode interface
	UE_API virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
	UE_API virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	UE_API virtual void AddPinFromUI() override;
	UE_API virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	UE_API virtual bool CustomRemovePin(UEdGraphPin& Pin) override;
	virtual bool IsAffectedByLOD() const override { return false; }

protected:
	UE_API virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	UE_API virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;

private:
	bool IsInputFloatPin(const UEdGraphPin& Pin) const;
	UEdGraphPin* CreateFloatInputPin(const uint16& Index);

public:

	UPROPERTY(EditAnywhere, Category = FloatArithmeticOperation)
	EFloatArithmeticOperation Operation;

	/** The input pins that hold the operands. The node applies the operation from the first pin to the last pin. */
	UPROPERTY()
	TArray<FEdGraphPinReference> InputFloatPinReferences;

private:
	static constexpr uint16 MinInputPinCount = 2;
};

#undef UE_API
