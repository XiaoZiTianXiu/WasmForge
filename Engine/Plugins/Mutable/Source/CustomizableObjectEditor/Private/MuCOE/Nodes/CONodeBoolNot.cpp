// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CONodeBoolNot.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeBoolNot)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodeBoolNot::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("NodeBoolNot_NodeTitle", "Bool NOT");
}


FLinearColor UCONodeBoolNot::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Bool);
}


FText UCONodeBoolNot::GetTooltipText() const
{
	return LOCTEXT("NodeBoolNot_NodeTooltip", "Returns the inverse of the input bool value. True becomes false and false becomes true.");
}


UCustomizableObjectNodeRemapPins* UCONodeBoolNot::CreateRemapPinsDefault() const
{
	return NewObject<UCustomizableObjectNodeRemapPinsByPosition>();
}


void UCONodeBoolNot::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	Super::AllocateDefaultPins(RemapPins);
	
	// Inputs
	InputBoolPinReference = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Bool);
	
	// Output
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Bool, TEXT("Result"), LOCTEXT("Result", "Result"));
}

#undef LOCTEXT_NAMESPACE
