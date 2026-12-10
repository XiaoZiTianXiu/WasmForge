// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeAnimClassConstant.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeAnimClassConstant)

class UCustomizableObjectNodeRemapPins;

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


void UCONodeAnimClassConstant::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_AnimClass);
}


FText UCONodeAnimClassConstant::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("Anim_Class_Constant", "Anim Class");
}


FLinearColor UCONodeAnimClassConstant::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_AnimClass);
}


FText UCONodeAnimClassConstant::GetTooltipText() const
{
	return LOCTEXT("Anim_Class_Constant_Tooltip", "Define an Unreal Engine Anim Class that does not change at runtime.");
}


#undef LOCTEXT_NAMESPACE
