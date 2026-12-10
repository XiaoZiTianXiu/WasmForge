// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeBoolPerPlatform.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"


class UCustomizableObjectNodeRemapPins;

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodeBoolPerPlatform::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("BoolPerPlatform_NodeTitle", "Bool Per-Platform");
}


FLinearColor UCONodeBoolPerPlatform::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Bool);
}


FText UCONodeBoolPerPlatform::GetTooltipText() const
{
	return LOCTEXT("BoolPerPlatform_Tooltip", "Define a true/false value to be used based on the platform this CO is being used on. If no platform has been explicitly set the default value will be used instead.");
}


void UCONodeBoolPerPlatform::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Bool);
}


#undef LOCTEXT_NAMESPACE
