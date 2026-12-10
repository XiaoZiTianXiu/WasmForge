// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodePrimitiveOp.h"

#include "ScopedTransaction.h"
#include "EdGraph/EdGraphNode.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodePrimitiveOp)


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodePrimitiveOp::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return FText::Format(LOCTEXT("PrimitiveOp_NodeTitle", "{0} {1}"),
		UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(UEdGraphSchema_CustomizableObject::PC_Primitive),
		StaticEnum<EMutablePrimitiveOperation>()->GetDisplayNameTextByValue(static_cast<int64>(Operation)));
}


FLinearColor UCONodePrimitiveOp::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Primitive);
}


FText UCONodePrimitiveOp::GetTooltipText() const
{
	return LOCTEXT("PrimitiveOp_Tooltip", "Combine primitives with a boolean operation, applied to the inputs in pin order.");
}


EAddPinNodeButtonLocation UCONodePrimitiveOp::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::INPUT;
}


void UCONodePrimitiveOp::AddPinFromUI()
{
	Super::AddPinFromUI();

	FScopedTransaction Transaction(LOCTEXT("PrimitiveOp_AddPinFromNodeUITransaction", "Add Pin from Node UI"));
	Modify();

	if (const UEdGraphPin* NewInputPin = CreatePrimitiveInputPin(InputPinReferences.Num()))
	{
		InputPinReferences.Add(NewInputPin);
		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCONodePrimitiveOp::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	return IsInputPrimitivePin(Pin) && InputPinReferences.Contains(&Pin) && InputPinReferences.Num() > MinInputPinCount && !Pin.bOrphanedPin && !Pin.LinkedTo.Num();
}


bool UCONodePrimitiveOp::CustomRemovePin(UEdGraphPin& Pin)
{
	const FEdGraphPinReference InPinReference(&Pin);
	const bool bCouldRemovePin = Super::CustomRemovePin(Pin);
	if (bCouldRemovePin && InputPinReferences.Remove(InPinReference))
	{
		check(IsInputPrimitivePin(Pin));
		ReconstructNode(CreateRemapPinsDefault());
	}
	return bCouldRemovePin;
}


bool UCONodePrimitiveOp::IsInputPrimitivePin(const UEdGraphPin& Pin) const
{
	return Pin.Direction == EEdGraphPinDirection::EGPD_Input && Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Primitive;
}


UEdGraphPin* UCONodePrimitiveOp::CreatePrimitiveInputPin(const uint16& Index)
{
	const FName PinTypeName = UEdGraphSchema_CustomizableObject::GetPinCategoryName(UEdGraphSchema_CustomizableObject::PC_Primitive);
	const FText PinName = FText::Format(INVTEXT("{0} {1}"), FText::FromName(PinTypeName), FText::AsNumber(Index));
	return CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Primitive, *PinName.ToString(), PinName);
}


UCustomizableObjectNodeRemapPins* UCONodePrimitiveOp::CreateRemapPinsDefault() const
{
	return Super::CreateRemapPinsByPosition();
}


void UCONodePrimitiveOp::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	const uint16 PinsToSpawnCount = FMath::Max(MinInputPinCount, static_cast<uint16>(InputPinReferences.Num()));

	InputPinReferences.Reset();
	for (uint16 PinIndex = 0; PinIndex < PinsToSpawnCount; ++PinIndex)
	{
		InputPinReferences.Add(CreatePrimitiveInputPin(PinIndex));
	}

	OutputPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Primitive, TEXT("Result"), LOCTEXT("PrimitiveOp_Result", "Result"));
}

#undef LOCTEXT_NAMESPACE
