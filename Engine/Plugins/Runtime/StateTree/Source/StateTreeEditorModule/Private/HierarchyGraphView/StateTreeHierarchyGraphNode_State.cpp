// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HierarchyGraphView/StateTreeHierarchyGraphNode_State.h"
#include "HierarchyGraphView/StateTreeHierarchyGraph.h"
#include "HierarchyGraphView/SStateTreeHierarchyGraphNode_State.h"
#include "HierarchyGraphView/StateTreeHierarchyGraphSchema.h"
#include "EdGraph/EdGraphPin.h"
#include "StateTreeState.h"
#include "StateTreeViewModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeHierarchyGraphNode_State)

#define LOCTEXT_NAMESPACE "StateTreeHierarchyGraphNodeState"

namespace UE::StateTree::Editor::GraphView
{
UHierarchyGraphNode_State::UHierarchyGraphNode_State()
{
	bCanRenameNode = false;
}

FText UHierarchyGraphNode_State::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const UStateTreeState* State = GetOuterUHierarchyGraph()->GetState(StateID);
	return State ? FText::FromName(State->Name) : LOCTEXT("InvalidState", "Invalid State");
}

void UHierarchyGraphNode_State::AllocateDefaultPins()
{
	// Transition pins are created per-transition in SyncTransitionPins(); only the Link pins are created here.
	CreatePin(EGPD_Input, PC_Link, TEXT("Link"));
	CreatePin(EGPD_Output, PC_Link, TEXT("Link"));
}

void UHierarchyGraphNode_State::SetOutgoingTransitions(TArray<FGuid> InTransitionIDs)
{
	// Outgoing transitions become the output pins.
	SetTransitionPins(EGPD_Output, InTransitionIDs);
}

void UHierarchyGraphNode_State::SetIncomingTransitions(TArray<FGuid> InTransitionIDs)
{
	// Incoming transitions become the input pins.
	SetTransitionPins(EGPD_Input, InTransitionIDs);
}

void UHierarchyGraphNode_State::SetTransitionPins(EEdGraphPinDirection Direction, TConstArrayView<FGuid> TransitionIDs)
{
	// Replace only this direction's entries; the opposite direction is left intact since incoming and outgoing
	// transitions are set in separate passes.
	TransitionPins.RemoveAll([Direction](const FTransitionPin& TransitionPin)
		{
			return TransitionPin.Direction == Direction;
		});

	TransitionPins.Reserve(TransitionPins.Num() + TransitionIDs.Num());
	for (const FGuid& TransitionID : TransitionIDs)
	{
		TransitionPins.Add(FTransitionPin{ TransitionID, FIntPoint(0, 0), Direction });
	}

	SyncTransitionPins();
}

void UHierarchyGraphNode_State::SyncTransitionPins()
{
	// Remove existing transition pins whose transition no longer exists.
	//The Link pins are left untouched.
	for (int32 PinIndex = Pins.Num() - 1; PinIndex >= 0; --PinIndex)
	{
		UEdGraphPin* Pin = Pins[PinIndex];
		if (Pin && Pin->PinType.PinCategory == PC_Transition)
		{
			const bool bContained = TransitionPins.ContainsByPredicate([Pin](const FTransitionPin& TransitionPin)
				{
					return TransitionPin.Direction == Pin->Direction && TransitionPin.TransitionID == Pin->PersistentGuid;
				});
			if(!bContained)
			{
				constexpr bool bNotifyNodes = false;
				constexpr bool bAlwaysMarkDirty = false;
				Pin->BreakAllPinLinks(bNotifyNodes, bAlwaysMarkDirty);
				RemovePin(Pin);
			}
		}
	}

	// Create a pin for each transition that does not already have one, reusing existing pins (and their links).
	//Each created pin is stamped with its transition ID so the source output and target input pins can be matched.
	for (const FTransitionPin& TransitionPin : TransitionPins)
	{
		const bool bPinExists = Pins.ContainsByPredicate([&TransitionPin](const UEdGraphPin* Pin)
			{
				return Pin
					&& Pin->Direction == TransitionPin.Direction
					&& Pin->PinType.PinCategory == PC_Transition
					&& Pin->PersistentGuid == TransitionPin.TransitionID;
			});

		if (!bPinExists)
		{
			UEdGraphPin* Pin = CreatePin(TransitionPin.Direction, PC_Transition, FName(*TransitionPin.TransitionID.ToString()));
			Pin->PersistentGuid = TransitionPin.TransitionID;
		}
	}
}

UEdGraphPin* UHierarchyGraphNode_State::FindTransitionPin(const FGuid& TransitionID, EEdGraphPinDirection Direction) const
{
	UEdGraphPin* const* FoundPin = Pins.FindByPredicate([&TransitionID, Direction](const UEdGraphPin* Pin)
		{
			return Pin
				&& Pin->Direction == Direction
				&& Pin->PinType.PinCategory == PC_Transition
				&& Pin->PersistentGuid == TransitionID;
		});
	return FoundPin ? *FoundPin : nullptr;
}

void UHierarchyGraphNode_State::SetTransitionPinLocation(const FGuid& TransitionID, EEdGraphPinDirection Direction, FIntPoint Location)
{
	FTransitionPin* Found = TransitionPins.FindByPredicate([&TransitionID, Direction](const FTransitionPin& TransitionPin)
		{
			return TransitionPin.Direction == Direction
				&& TransitionPin.TransitionID == TransitionID;
		});
	if (Found)
	{
		Found->Location = Location;

		// Push the new location straight to the pin slot if the slate node is alive.
		if (TSharedPtr<SHierarchyGraphNode_State> PinnedSlateNode = SlateNode.Pin())
		{
			PinnedSlateNode->SetTransitionPinPosition(TransitionID, Direction, Location);
		}
	}
}

FIntPoint UHierarchyGraphNode_State::GetTransitionPinLocation(const FGuid& TransitionID, EEdGraphPinDirection Direction) const
{
	const FTransitionPin* Found = TransitionPins.FindByPredicate([&TransitionID, Direction](const FTransitionPin& TransitionPin)
		{
			return TransitionPin.Direction == Direction
				&& TransitionPin.TransitionID == TransitionID;
		});
	return Found ? Found->Location : FIntPoint(0, 0);
}

TArray<UHierarchyGraphNode_State*> UHierarchyGraphNode_State::GetChildGraphNodes() const
{
	UHierarchyGraph* Graph = GetOuterUHierarchyGraph();
	const UStateTreeState* State = Graph->GetState(StateID);
	if (!State)
	{
		return TArray<UHierarchyGraphNode_State*>();
	}

	TArray<UHierarchyGraphNode_State*> Result;
	Result.Reserve(State->Children.Num());
	for (const UStateTreeState* ChildState : State->Children)
	{
		if (UHierarchyGraphNode_State* ChildNode = Graph->GetNode(ChildState->ID))
		{
			Result.Add(ChildNode);
		}
	}
	return Result;
}

int32 UHierarchyGraphNode_State::GetStateDepth() const
{
	UHierarchyGraph* Graph = GetOuterUHierarchyGraph();
	if (!ParentStateID.IsValid())
	{
		return 0;
	}

	int32 Depth = 0;
	const UStateTreeState* State = Graph->GetState(ParentStateID);
	while (State)
	{
		++Depth;
		State = State->Parent;
	}
	return Depth;
}

FText UHierarchyGraphNode_State::GetStateDescription() const
{
	UHierarchyGraph* Graph = GetOuterUHierarchyGraph();
	const UStateTreeState* State = Graph->GetState(StateID);
	return State ? FText::FromString(State->Description) : FText::GetEmpty();
}

FLinearColor UHierarchyGraphNode_State::GetStateColor() const
{
	UHierarchyGraph* Graph = GetOuterUHierarchyGraph();
	const UStateTreeState* State = Graph->GetState(StateID);
	return State ? Graph->GetViewModel()->GetStateColor(State) : FLinearColor();
}

bool UHierarchyGraphNode_State::HasChildren() const
{
	UHierarchyGraph* Graph = GetOuterUHierarchyGraph();
	const UStateTreeState* State = Graph->GetState(StateID);
	return State && !State->Children.IsEmpty();
}

TSharedPtr<SGraphNode> UHierarchyGraphNode_State::CreateVisualWidget()
{
	TSharedRef<SHierarchyGraphNode_State> Widget = SNew(SHierarchyGraphNode_State, this);
	SlateNode = Widget;
	return Widget;
}

} //namespace UE::StateTree::Editor::GraphView

#undef LOCTEXT_NAMESPACE
