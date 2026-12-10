// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeConditional.h"

#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/CustomizableObjectEditor_Deprecated.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/Nodes/CustomizableObjectNodeEnumParameter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeConditional)

class UCustomizableObjectNodeRemapPins;

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodeConditional::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return FText::Format(LOCTEXT("NodeConditional_Title", "{0} Conditional"), UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(GetCategory()));
}


FLinearColor UCONodeConditional::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(GetCategory());
}


FText UCONodeConditional::GetTooltipText() const
{
	return LOCTEXT("NodeConditional_Tooltip", "Change the resulting value depending on the connected conditional evaluates to.");
}


FName UCONodeConditional::GetCategory() const
{
	return PinType;
}


void UCONodeConditional::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::PassthroughTexturePinsAsObjects)
	{
		// The pins are converted by UCustomizableObjectNode.
		if (PinType == UE::Mutable::Private::PC_Texture_Passthrough_DEPRECATED)
		{
			PinType = UEdGraphSchema_CustomizableObject::PC_Texture_Object;
		}
	}
}


void UCONodeConditional::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	Super::AllocateDefaultPins(RemapPins);
	
	// Inputs
	ConditionPinReference = CustomCreatePin(EEdGraphPinDirection::EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Bool);
	TrueOptionPinReference = CustomCreatePin(EEdGraphPinDirection::EGPD_Input, GetCategory(), FName("True"), FText(INVTEXT("True")));
	FalseOptionPinReference = CustomCreatePin(EEdGraphPinDirection::EGPD_Input, GetCategory(), FName("False"), FText(INVTEXT("False")));

	// Outputs
	CustomCreatePin(EEdGraphPinDirection::EGPD_Output, GetCategory());
}


const UCONodeConditional* CastConditional(const UEdGraphNode* Node, FName Type)
{
	const UCONodeConditional* NodeConditional = Cast<const UCONodeConditional>(Node);
	return NodeConditional && NodeConditional->PinType == Type ? NodeConditional : nullptr;
}


UCONodeConditional* CastConditional(UEdGraphNode* Node, FName Type)
{
	UCONodeConditional* NodeConditional = Cast<UCONodeConditional>(Node);
	return NodeConditional && NodeConditional->PinType == Type ? NodeConditional : nullptr;
}

#undef LOCTEXT_NAMESPACE
