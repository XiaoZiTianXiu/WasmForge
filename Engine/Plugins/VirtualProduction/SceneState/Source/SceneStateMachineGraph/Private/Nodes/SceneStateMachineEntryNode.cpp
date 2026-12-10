// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/SceneStateMachineEntryNode.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Nodes/SceneStateMachineStateNode.h"
#include "SceneStateMachineGraphSchema.h"

USceneStateMachineEntryNode::USceneStateMachineEntryNode()
{
	NodeName = TEXT("Entry");
	NodeType = UE::SceneState::Graph::EStateMachineNodeType::Entry;
}

USceneStateMachineStateNode* USceneStateMachineEntryNode::GetStateNode() const
{
	UEdGraphPin* OutputPin = GetOutputPin();
	if (!OutputPin || OutputPin->LinkedTo.IsEmpty())
	{
		return nullptr;
	}

	ensure(OutputPin->LinkedTo.Num() == 1);

	if (UEdGraphPin* LinkedPin = OutputPin->LinkedTo[0])
	{
		return Cast<USceneStateMachineStateNode>(LinkedPin->GetOwningNode());
	}

	return nullptr;
}

UEdGraphPin* USceneStateMachineEntryNode::GetInputPin() const
{
	return nullptr;
}

UEdGraphPin* USceneStateMachineEntryNode::GetOutputPin() const
{
	return Pins[0];
}

bool USceneStateMachineEntryNode::HasValidPins() const
{
	return !!GetOutputPin();
}

void USceneStateMachineEntryNode::AllocateDefaultPins()
{
	CreatePin(EGPD_Output, USceneStateMachineGraphSchema::PC_Transition, TEXT("Entry"));
}
