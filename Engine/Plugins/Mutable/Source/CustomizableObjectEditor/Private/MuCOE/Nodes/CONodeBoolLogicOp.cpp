// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeBoolLogicOp.h"

#include "ScopedTransaction.h"
#include "EdGraph/EdGraphNode.h"
#include "Internationalization/Internationalization.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeBoolLogicOp)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


UCONodeBoolLogicOp::UCONodeBoolLogicOp()
	: Super()
{
	Operation = EBoolLogicOperation::And;
}


FText UCONodeBoolLogicOp::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const UEnum* EnumPtr = StaticEnum<EBoolLogicOperation>();
	if (!EnumPtr || TitleType == ENodeTitleType::ListView)
	{
		return LOCTEXT("NodeBoolLogicOp_FallbackNodeTitle", "Bool Logic Operation");
	}

	const int32 Index = EnumPtr->GetIndexByValue(static_cast<int32>(Operation));
	const FText OperationText = EnumPtr->GetDisplayNameTextByIndex(Index);

	return FText::Format(LOCTEXT("NodeBoolLogicOp_NodeTitle", "{0} {1}"), UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(UEdGraphSchema_CustomizableObject::PC_Bool), OperationText);
}


FLinearColor UCONodeBoolLogicOp::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Bool);
}


FText UCONodeBoolLogicOp::GetTooltipText() const
{
	return LOCTEXT("NodeBoolLogicOp_NodeTooltip", "Returns true or false depending on the result of the logic operation of the input values. The node applies the operation from the first input to the last input. With the inputs A, B and C the result is (A op B) op C.");
}


EAddPinNodeButtonLocation UCONodeBoolLogicOp::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::INPUT;
}


void UCONodeBoolLogicOp::AddPinFromUI()
{
	Super::AddPinFromUI();

	FScopedTransaction Transaction(LOCTEXT("NodeBoolLogicOp_AddPinFromNodeUITransaction", "Add Pin from Node UI"));
	Modify();

	if (const UEdGraphPin* NewBoolInputPin = CreateBoolInputPin(InputBoolPinReferences.Num()))
	{
		InputBoolPinReferences.Add(NewBoolInputPin);
		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCONodeBoolLogicOp::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	return IsInputBoolPin(Pin) && InputBoolPinReferences.Contains(&Pin) && InputBoolPinReferences.Num() > MinInputPinCount && !Pin.bOrphanedPin && !Pin.LinkedTo.Num();
}


bool UCONodeBoolLogicOp::CustomRemovePin(UEdGraphPin& Pin)
{
	const FEdGraphPinReference InPinReference (&Pin);
	const bool bCouldRemovePin = Super::CustomRemovePin(Pin);
	if (bCouldRemovePin && InputBoolPinReferences.Remove(InPinReference))
	{
		check(IsInputBoolPin(Pin));
		ReconstructNode(CreateRemapPinsDefault());
	}
	return bCouldRemovePin;
}


bool UCONodeBoolLogicOp::IsInputBoolPin(const UEdGraphPin& Pin) const
{
	return Pin.Direction == EEdGraphPinDirection::EGPD_Input && Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Bool;
}


UEdGraphPin* UCONodeBoolLogicOp::CreateBoolInputPin(const uint16& Index)
{
	const FName PinTypeName = UEdGraphSchema_CustomizableObject::GetPinCategoryName(UEdGraphSchema_CustomizableObject::PC_Bool);
	const FText PinName = FText::Format(INVTEXT("{0} {1}"), FText::FromName(PinTypeName), FText::AsNumber(Index));
	return CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Bool, *PinName.ToString(), PinName);
}


UCustomizableObjectNodeRemapPins* UCONodeBoolLogicOp::CreateRemapPinsDefault() const
{
	return Super::CreateRemapPinsByPosition();
}


void UCONodeBoolLogicOp::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	const uint16 InputBoolPinReferencesCount = InputBoolPinReferences.Num();
	const uint16 PinsToSpawnCount = FMath::Max(MinInputPinCount, InputBoolPinReferencesCount);

	InputBoolPinReferences.Reset();
	for (uint16 BoolPinIndex = 0; BoolPinIndex < PinsToSpawnCount ; ++BoolPinIndex)
	{
		UEdGraphPin* GeneratedPin = CreateBoolInputPin(BoolPinIndex);
		InputBoolPinReferences.Add(GeneratedPin);
	}

	// Output
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Bool, TEXT("Result"), LOCTEXT("Result", "Result"));
}

#undef LOCTEXT_NAMESPACE
