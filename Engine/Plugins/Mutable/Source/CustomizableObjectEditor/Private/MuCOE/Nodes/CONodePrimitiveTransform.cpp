// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodePrimitiveTransform.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodePrimitiveTransform)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodePrimitiveTransform::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("PrimitiveTransform_NodeTitle", "Primitive Transform");
}


FLinearColor UCONodePrimitiveTransform::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Primitive);
}


FText UCONodePrimitiveTransform::GetTooltipText() const
{
	return LOCTEXT("PrimitiveTransform_Tooltip", "Transform every primitive in expression space. Non-uniform scaling uses the largest absolute scale component as uniform scale, preserving reflections.");
}


void UCONodePrimitiveTransform::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	InputPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Primitive);
	TransformPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Transform);
	
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Primitive);
}

#undef LOCTEXT_NAMESPACE
