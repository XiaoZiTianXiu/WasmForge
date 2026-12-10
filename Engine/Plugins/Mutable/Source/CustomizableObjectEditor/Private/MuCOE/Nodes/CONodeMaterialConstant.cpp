// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeMaterialConstant.h"

#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/CustomizableObjectGraph.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeMaterialConstant)

class UCustomizableObjectNodeRemapPins;
struct FPropertyChangedEvent;
struct FSlateBrush;

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"

void UCONodeMaterialConstant::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{ 
	MaterialPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material);
	MaterialObjectPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material_Object);
}


void UCONodeMaterialConstant::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);
	
	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::StoreMaterialPinReferenceFromConstantMaterialNode)
	{
		for (const UEdGraphPin* NodePin : Pins)
		{
			if (NodePin->PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Material)
			{
				MaterialPin = NodePin;
				break;
			}
		}
	}

	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MaterialObjectPin)
	{
		MaterialObjectPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material_Object);
	}
}


FText UCONodeMaterialConstant::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("Material_Constant", "Material");
}


FLinearColor UCONodeMaterialConstant::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Material);
}


FText UCONodeMaterialConstant::GetTooltipText() const
{
	return LOCTEXT("Material_Constant_Tooltip", "Define an Unreal Engine Material that does not change at runtime.");
}

#undef LOCTEXT_NAMESPACE
