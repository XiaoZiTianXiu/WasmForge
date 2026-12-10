// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodePrimitiveUnaryOp.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodePrimitiveUnaryOp)


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodePrimitiveUnaryOp::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return FText::Format(LOCTEXT("PrimitiveUnaryOp_NodeTitle", "{0} {1}"),
		UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(UEdGraphSchema_CustomizableObject::PC_Primitive),
		StaticEnum<EMutablePrimitiveUnaryOperation>()->GetDisplayNameTextByValue(static_cast<int64>(Operation)));
}


FLinearColor UCONodePrimitiveUnaryOp::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Primitive);
}


FText UCONodePrimitiveUnaryOp::GetTooltipText() const
{
	return LOCTEXT("PrimitiveUnaryOp_Tooltip", "Transform a single primitive. Negate turns everything outside the primitive into inside and the other way around.");
}


void UCONodePrimitiveUnaryOp::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	InputPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Primitive, TEXT("A"), LOCTEXT("PrimitiveUnaryOp_A", "A"));

	OutputPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Primitive, TEXT("Result"), LOCTEXT("PrimitiveUnaryOp_Result", "Result"));
}

#undef LOCTEXT_NAMESPACE
