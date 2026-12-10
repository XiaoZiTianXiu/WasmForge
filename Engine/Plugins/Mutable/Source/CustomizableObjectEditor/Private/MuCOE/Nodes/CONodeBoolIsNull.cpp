// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CONodeBoolIsNull.h"

#include "CustomizableObjectNodeReroute.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeBoolIsNull)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


void UCONodeBoolIsNull::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	Super::AllocateDefaultPins(RemapPins);
	
	ResourcePin = CustomCreatePin(EGPD_Input, PinType, FName("Resource"), FText(LOCTEXT("NodeBoolIsNull_ResourcePinName","Resource")));
	
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Bool);
}


FText UCONodeBoolIsNull::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return FText::Format(LOCTEXT("NodeBoolIsNull_NodeTitle", "{0} Is Null"), UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(PinType));
}


FLinearColor UCONodeBoolIsNull::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(PinType);
}


FText UCONodeBoolIsNull::GetTooltipText() const
{
	return LOCTEXT("NodeBoolIsNull_NodeTooltipText", "Returns true if the given object is not set (null) and false otherwise.");
}


bool UCONodeBoolIsNull::CanConnect(const UEdGraphPin* InInputPin, const UEdGraphPin* InOutputPin, bool& bOutIsOtherNodeBlocklisted, bool& bOutArePinsCompatible) const
{
	check(InOutputPin);
	if (UEdGraphNode* ConnectedNode = InOutputPin->GetOwningNode())
	{
		bOutIsOtherNodeBlocklisted = false;
		
		const FName OtherPinCategory = InOutputPin->PinType.PinCategory;
		if (ConnectedNode->IsA(UCustomizableObjectNodeReroute::StaticClass()))
		{
			bOutArePinsCompatible = OtherPinCategory == PinType || OtherPinCategory == UEdGraphSchema_CustomizableObject::PC_Wildcard;
		}
		else
		{
			bOutArePinsCompatible = OtherPinCategory == PinType;
		}
	}
	
	return bOutArePinsCompatible && !bOutIsOtherNodeBlocklisted;
}

#undef LOCTEXT_NAMESPACE
