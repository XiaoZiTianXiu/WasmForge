// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CustomizableObjectNodeReroute.h"

#include "SCustomizableObjectNodeReroute.h"
#include "SGraphNodeKnot.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectNodeReroute)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


void UCustomizableObjectNodeReroute::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Wildcard, TEXT("InputPin"), FText::GetEmpty());
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Wildcard, TEXT("OutputPin"), FText::GetEmpty());
}


void UCustomizableObjectNodeReroute::ReconstructNode(UCustomizableObjectNodeRemapPins* RemapPinsMode)
{
	Super::ReconstructNode(RemapPinsMode);
	PropagatePinType();
}


bool UCustomizableObjectNodeReroute::IsSingleOutputNode() const
{
	return false;
}


FText UCustomizableObjectNodeReroute::GetTooltipText() const
{
	return LOCTEXT("KnotTooltip", "Reroute Node (reroutes wires)");
}


FText UCustomizableObjectNodeReroute::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (TitleType == ENodeTitleType::EditableTitle)
	{
		return FText::FromString(NodeComment);
	}
	else if (TitleType == ENodeTitleType::MenuTitle)
	{
		return LOCTEXT("KnotListTitle", "Add Reroute...");
	}
	else
	{
		return LOCTEXT("KnotTitle", "Reroute");
	}
}


bool UCustomizableObjectNodeReroute::ShouldOverridePinNames() const
{
	return true;
}


FText UCustomizableObjectNodeReroute::GetPinNameOverride(const UEdGraphPin& Pin) const
{
	return FText::GetEmpty(); // Keep the pin size tiny
}


void UCustomizableObjectNodeReroute::OnRenameNode(const FString& NewName)
{
	NodeComment = NewName;
}


bool UCustomizableObjectNodeReroute::ShouldDrawNodeAsControlPointOnly(int32& OutInputPinIndex, int32& OutOutputPinIndex) const
{
	OutInputPinIndex = 0;
	OutOutputPinIndex = 1;
	return true;
}


TSharedPtr<SGraphNode> UCustomizableObjectNodeReroute::CreateVisualWidget()
{
	return SNew(SCustomizableObjectNodeReroute, this);
}


void UCustomizableObjectNodeReroute::NodeConnectionListChanged()
{
	Super::NodeConnectionListChanged();
	
	PropagatePinType();
}


UCustomizableObjectNodeRemapPins* UCustomizableObjectNodeReroute::CreateRemapPinsDefault() const
{
	return NewObject<UCustomizableObjectNodeRemapPinsByPosition>();
}


void UCustomizableObjectNodeReroute::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::FixedNoPinsInRerouteNodes)
	{
		// Case where the Pins array is empty when it should not be due to an inconmplete undo operation
		if (Pins.IsEmpty())
		{
			// Extracted from UCustomizableObjectNodeReroute::AllocateDefaultPins
			
			UEdGraphPin* MyInputPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Wildcard, TEXT("InputPin"), FText::GetEmpty());
			MyInputPin->bDefaultValueIsIgnored = true;

			CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Wildcard, TEXT("OutputPin"), FText::GetEmpty());
		}
	}

	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::AnimClassPinCategory)
	{
		for (UEdGraphPin* Pin : Pins)
		{
			if (Pin->PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_AnimClass_Passthrough)
			{
				Pin->PinType.PinCategory = UEdGraphSchema_CustomizableObject::PC_AnimClass;
			}
		}
	}
}


UEdGraphPin* UCustomizableObjectNodeReroute::GetInputPin() const
{
	return Pins[0];
}


UEdGraphPin* UCustomizableObjectNodeReroute::GetOutputPin() const
{
	return Pins[1];
}


void UCustomizableObjectNodeReroute::PropagatePinType()
{
	UEdGraphPin* MyInputPin = GetInputPin();
	UEdGraphPin* MyOutputPin = GetOutputPin();

	for (const UEdGraphPin* Inputs : MyInputPin->LinkedTo)
	{
		if (Inputs->PinType.PinCategory != UEdGraphSchema_CustomizableObject::PC_Wildcard)
		{
			PropagatePinTypeFromDirection(true);
			return;
		}
	}

	for (const UEdGraphPin* Outputs : MyOutputPin->LinkedTo)
	{
		if (Outputs->PinType.PinCategory != UEdGraphSchema_CustomizableObject::PC_Wildcard)
		{
			PropagatePinTypeFromDirection(false);
			return;
		}
	}

	// if all inputs/outputs are wildcards, still favor the inputs first (propagate array/reference/etc. state)
	if (MyInputPin->LinkedTo.Num() > 0)
	{
		// If we can't mirror from output type, we should at least get the type information from the input connection chain
		PropagatePinTypeFromDirection(true);
	}
	else if (MyOutputPin->LinkedTo.Num() > 0)
	{
		// Try to mirror from output first to make sure we get appropriate member references
		PropagatePinTypeFromDirection(false);
	}
	else
	{
		// Revert to wildcard
		MyInputPin->BreakAllPinLinks();
		MyInputPin->PinType.ResetToDefaults();
		MyInputPin->PinType.PinCategory = UEdGraphSchema_CustomizableObject::PC_Wildcard;

		MyOutputPin->BreakAllPinLinks();
		MyOutputPin->PinType.ResetToDefaults();
		MyOutputPin->PinType.PinCategory = UEdGraphSchema_CustomizableObject::PC_Wildcard;
	}
}


void UCustomizableObjectNodeReroute::PropagatePinTypeFromDirection(bool bFromInput)
{
	if (bRecursionGuard)
	{
		return;
	}
	
	// Set the type of the pin based on the source connection, and then percolate
	// that type information up until we no longer reach another Reroute node
	UEdGraphPin* MySourcePin = bFromInput ? GetInputPin() : GetOutputPin();
	UEdGraphPin* MyDestinationPin = bFromInput ? GetOutputPin() : GetInputPin();

	TGuardValue<bool> RecursionGuard(bRecursionGuard, true);

	// Make sure any source knot pins compute their type, this will try to call back
	// into this function but the recursion guard will stop it
	for (const UEdGraphPin* InPin : MySourcePin->LinkedTo)
	{
		if (InPin)
		{
			if (UCustomizableObjectNodeReroute* KnotNode = Cast<UCustomizableObjectNodeReroute>(InPin->GetOwningNode()))
			{
				KnotNode->PropagatePinTypeFromDirection(bFromInput);
			}
		}
	}

	if (const UEdGraphPin* TypeSource = MySourcePin->LinkedTo.Num() ? MySourcePin->LinkedTo[0] : nullptr)
	{
		MySourcePin->PinType = TypeSource->PinType;
		MySourcePin->PinType.ContainerType = EPinContainerType::None;
		
		MyDestinationPin->PinType = TypeSource->PinType;
		MyDestinationPin->PinType.ContainerType = EPinContainerType::None;

		for (const UEdGraphPin* LinkPin : MyDestinationPin->LinkedTo)
		{
			// Order of reconstruction can be such that nulls haven't been cleared out of the destination node's list yet so
			// must protect against null here
			if (LinkPin)
			{
				UEdGraphNode* OwningNode = LinkPin->GetOwningNode();

				// Notify any pins in the destination direction
				if (UCustomizableObjectNodeReroute* KnotNode = Cast<UCustomizableObjectNodeReroute>(OwningNode))
				{
					KnotNode->PropagatePinTypeFromDirection(bFromInput);
				}
			}
		}
	}
}


bool UCustomizableObjectNodeReroute::CanConnect(const UEdGraphPin* InInputPin, const UEdGraphPin* InOutputPin, bool& bOutIsOtherNodeBlocklisted,
                                                bool& bOutArePinsCompatible) const
{
	// Get to the output side in search of the CanConnect of the connected node (if found)
	const UEdGraphPin* OutputPin = GetOutputPin();
	TArray<UEdGraphPin*> ConnectedInputPins = FollowOutputPinArray(*OutputPin);
	if (ConnectedInputPins.Num() > 0)
	{
		// Default values used for the branch we are evaluating. The value we provide is not that important as the nodes store values here, not read
		bool bIsOtherNodeBlocklisted = false;
		bool bArePinsCompatible = false;
		
		// Is the connection allowed?
		bool bCanConnect = true;
		
		// Do follow the default approach if no valid connected pin can be resolved.
		bool bConnectedInputPinFound = false;
		
		// Multiple connected nodes, be as restrictive as possible
		for (const UEdGraphPin* ConnectedInputPin : ConnectedInputPins)
		{
			if (ConnectedInputPin)
			{
				bConnectedInputPinFound = true;
				
				const UCustomizableObjectNode* TypedOwningNode = Cast<UCustomizableObjectNode>(ConnectedInputPin->GetOwningNode());
				check(TypedOwningNode);
				
				if (TypedOwningNode->CanConnect(InInputPin, InOutputPin, bIsOtherNodeBlocklisted, bArePinsCompatible) == false)
				{
					// We will return as outputs the values returned by the CanConnect that determined that a connection can not be established
					bOutIsOtherNodeBlocklisted = bIsOtherNodeBlocklisted;
					bOutArePinsCompatible = bArePinsCompatible;
					bCanConnect = false;
					break;
				}
			}
		}
		
		// We do expect this variable to be set to true but just in case handle the case where it is not as allowing a connection that then raises a compilation check is very bad
		if (bConnectedInputPinFound)
		{
			return bCanConnect;
		}
	}
	
	// No connections found, follow default behavior
	return Super::CanConnect(InInputPin, InOutputPin, bOutIsOtherNodeBlocklisted, bOutArePinsCompatible);
}


#undef LOCTEXT_NAMESPACE
