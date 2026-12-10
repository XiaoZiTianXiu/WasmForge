// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeBoolAnd.h"

#include "ScopedTransaction.h"
#include "EdGraph/EdGraphNode.h"
#include "Internationalization/Internationalization.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/CustomizableObjectSchemaActions.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/Nodes/CONodeBoolLogicOp.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeBoolAnd)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodeBoolAnd::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("NodeBoolAnd_NodeTitle", "Bool AND");
}


FLinearColor UCONodeBoolAnd::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Bool);
}


FText UCONodeBoolAnd::GetTooltipText() const
{
	return LOCTEXT("NodeBoolAnd_NodeTooltip", "Returns true or false depending on the result of the boolean AND of the input values.");
}


EAddPinNodeButtonLocation UCONodeBoolAnd::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::INPUT;
}


void UCONodeBoolAnd::AddPinFromUI()
{
	Super::AddPinFromUI();

	FScopedTransaction Transaction(LOCTEXT("NodeBoolAnd_AddPinFromNodeUITransaction", "Add Pin from Node UI"));
	Modify();
	
	if (const UEdGraphPin* NewBoolInputPin = CreateBoolInputPin(InputBoolPinReferences.Num()))
	{
		InputBoolPinReferences.Add(NewBoolInputPin);
		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCONodeBoolAnd::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	return IsInputBoolPin(Pin) && InputBoolPinReferences.Contains(&Pin) && InputBoolPinReferences.Num() > MinInputPinCount && !Pin.bOrphanedPin && !Pin.LinkedTo.Num();
}


bool UCONodeBoolAnd::CustomRemovePin(UEdGraphPin& Pin)
{
	const FEdGraphPinReference InPinReference (&Pin);
	const bool bCouldRemovePin = Super::CustomRemovePin(Pin);
	if (bCouldRemovePin && InputBoolPinReferences.Remove(InPinReference))
	{
		check(IsInputBoolPin(Pin));
		ReconstructNode(CreateRemapPinsDefault());
	}
	return bCouldRemovePin;
}


void UCONodeBoolAnd::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MergedBoolAndOrNodes)
	{
		// The Bool Logic Operation node replaces this node. Spawn it with the AND operation and move our data to it.
		UEdGraph* Graph = GetGraph();
		check(Graph);

		UCONodeBoolLogicOp* NodeTemplate = NewObject<UCONodeBoolLogicOp>();
		NodeTemplate->Operation = EBoolLogicOperation::And;

		const FVector2D NodePosition = FVector2D(GetNodePosX(), GetNodePosY());

		UCONodeBoolLogicOp* NewNode = 
			CastChecked<UCONodeBoolLogicOp>(FCustomizableObjectSchemaAction_NewNode::CreateNode(Graph, nullptr, NodePosition, Cast<UEdGraphNode>(NodeTemplate)));

		// The new node spawns with the minimum amount of input pins. Add the pins needed to hold every connection of this node.
		const int32 InputPinCount = InputBoolPinReferences.Num();
		for (int32 PinIndex = NewNode->InputBoolPinReferences.Num(); PinIndex < InputPinCount; ++PinIndex)
		{
			// Extracted from node->CreateBoolInputPin(PinIndex);
			const FName PinTypeName = UEdGraphSchema_CustomizableObject::GetPinCategoryName(UEdGraphSchema_CustomizableObject::PC_Bool);
			const FText PinName = FText::Format(INVTEXT("{0} {1}"), FText::FromName(PinTypeName), FText::AsNumber(PinIndex));
			const UEdGraphPin* NewInputPin = NewNode->CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Bool, *PinName.ToString(), PinName);
			
			NewNode->InputBoolPinReferences.Add(NewInputPin);
		}

		check(NewNode->InputBoolPinReferences.Num() == InputPinCount);

		// Move the connections of the input pins.
		for (int32 PinIndex = 0; PinIndex < InputPinCount; ++PinIndex)
		{
			UEdGraphPin* InputPin = InputBoolPinReferences[PinIndex].Get();
			check(InputPin);

			UEdGraphPin* NewInputPin = NewNode->InputBoolPinReferences[PinIndex].Get();
			check(NewInputPin);

			for (UEdGraphPin* LinkedToPin : InputPin->LinkedTo)
			{
				NewInputPin->MakeLinkTo(LinkedToPin, false);
			}

			InputPin->BreakAllPinLinks(false, false);
		}

		// Move the connections of the output pin.
		{
			const FName BoolPinName = UEdGraphSchema_CustomizableObject::GetPinCategoryName(UEdGraphSchema_CustomizableObject::PC_Bool);

			UEdGraphPin* OutputPin = FindPin(BoolPinName, EGPD_Output);
			check(OutputPin);

			UEdGraphPin* NewOutputPin = NewNode->FindPin(TEXT("Result"), EGPD_Output);
			check(NewOutputPin);

			for (UEdGraphPin* LinkedToPin : OutputPin->LinkedTo)
			{
				NewOutputPin->MakeLinkTo(LinkedToPin, false);
			}

			OutputPin->BreakAllPinLinks(false, false);
		}

		Graph->NotifyNodeChanged(NewNode);

		// Now remove this node as is no longer of use
		Graph->RemoveNode(this, true, false);
	}
}


bool UCONodeBoolAnd::IsInputBoolPin(const UEdGraphPin& Pin) const
{
	return Pin.Direction == EEdGraphPinDirection::EGPD_Input && Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Bool;
}


UEdGraphPin* UCONodeBoolAnd::CreateBoolInputPin(const uint16& Index)
{
	const FName PinTypeName = UEdGraphSchema_CustomizableObject::GetPinCategoryName(UEdGraphSchema_CustomizableObject::PC_Bool);
	const FText PinName = FText::Format(INVTEXT("{0} {1}"), FText::FromName(PinTypeName), FText::AsNumber(Index));
	return CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Bool, *PinName.ToString(), PinName);
}


UCustomizableObjectNodeRemapPins* UCONodeBoolAnd::CreateRemapPinsDefault() const
{
	return Super::CreateRemapPinsByPosition();
}


void UCONodeBoolAnd::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	const uint16 InputBoolPinReferencesCount = InputBoolPinReferences.Num();
	const uint16 PinsToSpawnCount = FMath::Max(MinInputPinCount, InputBoolPinReferencesCount);
	
	InputBoolPinReferences.Reset();
	for (uint16 BoolPinIndex = 0; BoolPinIndex < PinsToSpawnCount ; ++BoolPinIndex)
	{
		UEdGraphPin* GeneratedPin = CreateBoolInputPin(BoolPinIndex);
		InputBoolPinReferences.Add(GeneratedPin);
	}

	// Output
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Bool);
}

#undef LOCTEXT_NAMESPACE
