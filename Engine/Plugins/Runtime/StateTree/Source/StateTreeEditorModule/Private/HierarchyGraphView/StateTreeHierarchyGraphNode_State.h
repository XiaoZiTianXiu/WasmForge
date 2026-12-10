// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphNode.h"
#include "StateTreeHierarchyGraphNode_State.generated.h"

class SGraphNode;

namespace UE::StateTree::Editor::GraphView
{
class SHierarchyGraphNode_State;

//UCLASS(Within = "/Script/StateTreeEditorModule.HierarchyGraph")
UCLASS(Within = "HierarchyGraph")
class UHierarchyGraphNode_State : public UEdGraphNode
{
	GENERATED_BODY()

public:
	UHierarchyGraphNode_State();

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual void AllocateDefaultPins() override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;

	/** Sets the outgoing transition IDs and rebuilds the transition output pins to match. */
	void SetOutgoingTransitions(TArray<FGuid> InTransitionIDs);

	/** Sets the incoming transition IDs and rebuilds the transition input pins to match. */
	void SetIncomingTransitions(TArray<FGuid> InTransitionIDs);

	/** Returns the PC_Transition pin matching the given transition ID and direction, or nullptr if there is none. */
	UEdGraphPin* FindTransitionPin(const FGuid& TransitionID, EEdGraphPinDirection Direction) const;

	/** Stores the location of the PC_Transition pin matching the given transition ID and direction. No-op if there is none. */
	void SetTransitionPinLocation(const FGuid& TransitionID, EEdGraphPinDirection Direction, FIntPoint Location);

	/** Returns the location of the PC_Transition pin matching the given transition ID and direction, or zero if there is none. */
	FIntPoint GetTransitionPinLocation(const FGuid& TransitionID, EEdGraphPinDirection Direction) const;

	virtual bool GetCanRenameNode() const override
	{
		return false;
	}
	virtual bool CanUserDeleteNode() const override
	{
		return false;
	}
	virtual bool CanDuplicateNode() const override
	{
		return false;
	}

	/** Returns the depth of this state in the hierarchy (0 for root) */
	int32 GetStateDepth() const;

	FText GetStateDescription() const;
	FLinearColor GetStateColor() const;

	/** Returns whether this node has any children */
	bool HasChildren() const;

	TArray<UHierarchyGraphNode_State*> GetChildGraphNodes() const;

	UPROPERTY()
	FGuid StateID;

	UPROPERTY()
	FGuid ParentStateID;

	/** Used for debugging purposes, it might not be up to date with the UStateTreeState::Name. */
	FName DebugStateName;

	struct FTransitionPin
	{
		FGuid TransitionID;
		FIntPoint Location;
		EEdGraphPinDirection Direction;
	};

private:
	/**
	 * All transition pins (PC_Transition) for this state. 
	 * Output pins (EGPD_Output) are the transitions this state owns.
	 * Input pins (EGPD_Input) are the transitions from other states that target this state.
	 */
	TArray<FTransitionPin> TransitionPins;

	/** Replaces the TransitionPins entries of the given direction with one per transition ID, then re-syncs the pins. */
	void SetTransitionPins(EEdGraphPinDirection Direction, TConstArrayView<FGuid> TransitionIDs);

	/**
	 * Reconciles the PC_Transition pins to TransitionPins.
	 * Existing pins are reused, pin that no longer exists are removed, and missing pins are created.
	 */
	void SyncTransitionPins();

	/** The slate node created in CreateVisualWidget, used to push transition pin locations straight to the pin slots. */
	TWeakPtr<SHierarchyGraphNode_State> SlateNode;
};
} //namespace UE::StateTree::Editor::GraphView
