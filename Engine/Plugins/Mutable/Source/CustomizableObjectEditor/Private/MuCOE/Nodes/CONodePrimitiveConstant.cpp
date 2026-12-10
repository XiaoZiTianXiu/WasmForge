// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodePrimitiveConstant.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodePrimitiveConstant)


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodePrimitiveConstant::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("PrimitiveConstant_NodeTitle", "Primitive");
}


FLinearColor UCONodePrimitiveConstant::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Primitive);
}


FText UCONodePrimitiveConstant::GetTooltipText() const
{
	return LOCTEXT("PrimitiveConstant_Tooltip", "Define a constant primitive made of a single primitive.");
}


void UCONodePrimitiveConstant::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	OutputPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Primitive);
}

#undef LOCTEXT_NAMESPACE
