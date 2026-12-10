// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByName.h"

#include "EdGraph/EdGraphPin.h"
#include "MuCOE/CustomizableObjectEditor_Deprecated.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/UnrealEditorPortabilityHelpers.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectNodeRemapPinsByName)


bool UCustomizableObjectNodeRemapPinsByName::PinTypesMatch(const FEdGraphPinType& OldPinType, const FEdGraphPinType& NewPinType)
{
	if (OldPinType.PinCategory == UE::Mutable::Private::PC_Texture_Passthrough_DEPRECATED && NewPinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Texture_Object)
	{
		FEdGraphPinType OldPinTypeAsObject = OldPinType;
		OldPinTypeAsObject.PinCategory = NewPinType.PinCategory;
		return OldPinTypeAsObject == NewPinType;
	}

	return OldPinType == NewPinType;
}


bool UCustomizableObjectNodeRemapPinsByName::Equal(const UCustomizableObjectNode& Node, const UEdGraphPin& OldPin, const UEdGraphPin& NewPin) const
{
	return Helper_GetPinName(&OldPin) == Helper_GetPinName(&NewPin) &&
				PinTypesMatch(OldPin.PinType, NewPin.PinType) &&
				OldPin.Direction == NewPin.Direction;
}


void UCustomizableObjectNodeRemapPinsByName::RemapPins(const UCustomizableObjectNode& Node, const TArray<UEdGraphPin*>& OldPins, const TArray<UEdGraphPin*>& NewPins, TMap<UEdGraphPin*, UEdGraphPin*>& PinsToRemap, TArray<UEdGraphPin*>& PinsToOrphan)
{
	for (UEdGraphPin* NewPin : NewPins)
	{
		const bool bIsArray = NewPin->PinType.ContainerType == EPinContainerType::Array;

		for (UEdGraphPin* OldPin : OldPins)
		{
			if (PinsToRemap.Contains(OldPin))
			{
				continue;
			}

			if (Equal(Node, *OldPin, *NewPin))
			{
				PinsToRemap.Add(OldPin, NewPin);

				if (!bIsArray)
				{
					break;
				}
			}
		}
	}

	// Any old pin that could not be remapped keeps its connections by being orphaned.
	for (UEdGraphPin* OldPin : OldPins)
	{
		if (OldPin->LinkedTo.Num() && !PinsToRemap.Contains(OldPin))
		{
			PinsToOrphan.Add(OldPin);
		}
	}
}
