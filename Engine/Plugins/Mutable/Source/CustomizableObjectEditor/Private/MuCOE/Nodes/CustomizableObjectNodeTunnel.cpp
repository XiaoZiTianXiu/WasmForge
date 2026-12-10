// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CustomizableObjectNodeTunnel.h"

#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectNodeTunnel)

#define LOCTEXT_NAMESPACE "CustomizableObjectNodeTunnel"


bool UCustomizableObjectNodeTunnelRemapPins::Equal(const UCustomizableObjectNode& Node, const UEdGraphPin& OldPin, const UEdGraphPin& NewPin) const
{
	const UCustomizableObjectNodeTunnelPinData* PinDataOldPin = Cast<UCustomizableObjectNodeTunnelPinData>(Node.GetPinData(OldPin));
	const UCustomizableObjectNodeTunnelPinData* PinDataNewPin = Cast<UCustomizableObjectNodeTunnelPinData>(Node.GetPinData(NewPin));

	return PinDataOldPin->VariableId == PinDataNewPin->VariableId && OldPin.PinType.PinCategory == NewPin.PinType.PinCategory;
}


void UCustomizableObjectNodeTunnelRemapPins::RemapPins(const UCustomizableObjectNode& Node, const TArray<UEdGraphPin*>& OldPins, const TArray<UEdGraphPin*>& NewPins, TMap<UEdGraphPin*, UEdGraphPin*>& PinsToRemap, TArray<UEdGraphPin*>& PinsToOrphan)
{
	for (UEdGraphPin* OldPin : OldPins)
	{
		bool bFound = false;

		for (UEdGraphPin* NewPin : NewPins)
		{
			if (Equal(Node, *OldPin, *NewPin))
			{
				bFound = true;

				PinsToRemap.Add(OldPin, NewPin);
				break;
			}
		}

		if (!bFound && OldPin->LinkedTo.Num())
		{
			PinsToOrphan.Add(OldPin);
		}
	}
}


UCustomizableObjectNodeTunnelRemapPins* UCustomizableObjectNodeTunnel::CreateRemapPinsDefault() const
{
	return NewObject<UCustomizableObjectNodeTunnelRemapPins>();
}


FText UCustomizableObjectNodeTunnel::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (bIsInputNode)
	{
		return LOCTEXT("TunnelInput_Text", "Inputs");
	}
	else
	{
		return LOCTEXT("TunnelOutput_Text", "Outputs");
	}
}


FText UCustomizableObjectNodeTunnel::GetTooltipText() const
{
	return LOCTEXT("TunnelTooltipText", "Node Tunnel");
}


FLinearColor UCustomizableObjectNodeTunnel::GetNodeTitleColor() const
{
	return FLinearColor(0.15f, 0.15f, 0.15f);
}


bool UCustomizableObjectNodeTunnel::CanUserDeleteNode() const
{
	return false;
}


bool UCustomizableObjectNodeTunnel::CanDuplicateNode() const
{
	return false;
}


void UCustomizableObjectNodeTunnel::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	for (const UCustomizableObjectMacroInputOutput* Variable : ParentMacro->InputOutputs)
	{
		ECOMacroIOType NodeType = bIsInputNode ? ECOMacroIOType::COMVT_Input : ECOMacroIOType::COMVT_Output;
		EEdGraphPinDirection PinDirection = bIsInputNode ? EEdGraphPinDirection::EGPD_Output : EEdGraphPinDirection::EGPD_Input;

		if (Variable->Type == NodeType)
		{
			UCustomizableObjectNodeTunnelPinData* PinData = NewObject<UCustomizableObjectNodeTunnelPinData>(this);
			PinData->VariableId = Variable->UniqueId;

			CustomCreatePin(PinDirection, Variable->PinCategoryType, Variable->Name, FText::FromName(Variable->Name), PinData);
		}
	}
}


void UCustomizableObjectNodeTunnel::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MacroPinsFollowUniqueVariableNames)
	{
		for (UEdGraphPin* Pin : Pins)
		{
			const UCustomizableObjectNodePinData* NodePinData = GetPinData(*Pin);
			const UCustomizableObjectNodeTunnelPinData* PinData = Cast<UCustomizableObjectNodeTunnelPinData>(NodePinData);
			if (!PinData)
			{
				continue;
			}

			const TObjectPtr<UCustomizableObjectMacroInputOutput>* Variable = ParentMacro->InputOutputs.FindByPredicate(
				[PinData](const UCustomizableObjectMacroInputOutput* Candidate) -> bool
				{
					return Candidate && Candidate->UniqueId == PinData->VariableId;
				});
			if (Variable && !(*Variable)->Name.IsEqual(Pin->PinName, ENameCase::CaseSensitive))
			{
				Pin->PinName = (*Variable)->Name;
				Pin->PinFriendlyName = FText::FromName((*Variable)->Name);
			}
		}
	}
}


#undef LOCTEXT_NAMESPACE
