// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HierarchyGraphView/StateTreeHierarchyGraph.h"
#include "HierarchyGraphView/StateTreeHierarchyGraphSchema.h"
#include "HierarchyGraphView/StateTreeHierarchyGraphNode_State.h"

#include "EdGraph/EdGraphPin.h"

#include "Editor.h"
#include "SNodePanel.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "StateTreeViewModel.h"

namespace UE::StateTree::Editor::GraphView::Private
{
	FIntPoint ComputeEdgePinLocation(TNotNull<const UHierarchyGraphNode_State*> Node, TNotNull<const UHierarchyGraphNode_State*> Other);
}

namespace UE::StateTree::Editor::GraphView
{
	constexpr int32 PaddingX = 25;
	constexpr int32 HorizontalSpacing = 40;
	constexpr int32 PaddingY = 25;
	constexpr int32 TitleBarHeight = 40;
	const FIntPoint DefaultNodeSize = FIntPoint(300, 50);

	UHierarchyGraph::UHierarchyGraph()
	{
		Schema = UHierarchyGraphSchema::StaticClass();
	}

	UHierarchyGraphNode_State* UHierarchyGraph::GetNode(const FGuid& StateID) const
	{
		if (const TObjectPtr<UHierarchyGraphNode_State>* NodePtr = StateIDToNode.Find(StateID))
		{
			return *NodePtr;
		}
		return nullptr;
	}

	UStateTreeState* UHierarchyGraph::GetState(const FGuid& StateID) const
	{
		TSharedPtr<FStateTreeViewModel> ViewModel = GetViewModel();
		return ViewModel ? ViewModel->GetMutableStateByID(StateID) : nullptr;
	}

	TSharedPtr<FStateTreeViewModel> UHierarchyGraph::GetViewModel() const
	{
		UStateTree* StateTree = GetTypedOuter<UStateTree>();
		UStateTreeEditingSubsystem* EditingSubsystem = GEditor ? GEditor->GetEditorSubsystem<UStateTreeEditingSubsystem>() : nullptr;
		return EditingSubsystem ? EditingSubsystem->FindOrAddViewModel(StateTree) : TSharedPtr<FStateTreeViewModel>();
	}

	void UHierarchyGraph::RebuildNodes()
	{
		TSharedPtr<FStateTreeViewModel> ViewModel = GetViewModel();
		if (!ViewModel)
		{
			return;
		}

		const ::UStateTreeEditorData* EditorData = ViewModel->GetStateTreeEditorData();
		if (!EditorData)
		{
			return;
		}

		// Make a list of the previous nodes
		TArray<UEdGraphNode*> NodesToRemove(Nodes);
		TArray<UEdGraphNode*> NodesToAdd;
		TMap<FGuid, TObjectPtr<UHierarchyGraphNode_State>> PreviousStateIDToNode(StateIDToNode);
		RootNodes.Reset();
		StateIDToNode.Reset();
		ResolvedTransitions.Reset();

		// Create nodes for all states
		EditorData->VisitHierarchy(
			[Self=this, ViewModel=ViewModel.Get(), &NodesToRemove, &NodesToAdd, &PreviousStateIDToNode](UStateTreeState& State, UStateTreeState* ParentState)
			{
				auto AddHierarchyNode = [Self, ID = State.ID, ParentState](TObjectPtr<UHierarchyGraphNode_State> Node)
					{
						Self->StateIDToNode.Add(ID, Node);
						if (ParentState == nullptr)
						{
							Self->RootNodes.Add(Node);
						}
					};

				// Resolve this state's outgoing transitions so links can be built once all nodes exist.
				// Reuse the view model's resolver so the graph matches the rest of the editor (and runtime) behavior.
				TArray<FGuid> TransitionIDs;
				TransitionIDs.Reserve(State.Transitions.Num());
				for (const FStateTreeTransition& Transition : State.Transitions)
				{
					FResolvedTransition& Resolved = Self->ResolvedTransitions.AddDefaulted_GetRef();
					Resolved.SourceStateID = State.ID;
					Resolved.TransitionID = Transition.ID;

					if (const UStateTreeState* TargetState = ViewModel->GetTransitionToState(&State, Transition.ID))
					{
						Resolved.TargetStateID = TargetState->ID;
						Resolved.bParentTransition = ViewModel->GetStateParents(&State).Contains(TargetState);
					}

					TransitionIDs.Add(Transition.ID);
				}

				const FGuid ParentStateID = ParentState ? ParentState->ID : FGuid();

				// Reuse the existing node if it still has the same parent, otherwise create a new one.
				UHierarchyGraphNode_State* GraphNode = nullptr;
				if (TObjectPtr<UHierarchyGraphNode_State> PreviousNode = PreviousStateIDToNode.FindRef(State.ID))
				{
					if (PreviousNode->ParentStateID == ParentStateID)
					{
						NodesToRemove.RemoveSingleSwap(PreviousNode);
						GraphNode = PreviousNode;
					}
				}

				if (GraphNode == nullptr)
				{
					GraphNode = NewObject<UHierarchyGraphNode_State>(Self);
					GraphNode->StateID = State.ID;
					GraphNode->ParentStateID = ParentStateID;
					GraphNode->AllocateDefaultPins();
					NodesToAdd.Add(GraphNode);
				}
				GraphNode->DebugStateName = State.Name;

				// Give the node its transition info and (re)build the transition output pins.
				GraphNode->SetOutgoingTransitions(MoveTemp(TransitionIDs));

				AddHierarchyNode(GraphNode);
				return EStateTreeVisitor::Continue;
			});

		// Build each node's incoming transition pins: a node gets one input pin per transition that targets it.
		// This is a separate pass because incoming transitions are only known once every state has been resolved.
		{
			TMap<FGuid, TArray<FGuid>> IncomingTransitionsByState;
			for (const FResolvedTransition& Resolved : ResolvedTransitions)
			{
				if (Resolved.TargetStateID.IsValid())
				{
					IncomingTransitionsByState.FindOrAdd(Resolved.TargetStateID).Add(Resolved.TransitionID);
				}
			}

			for (const TPair<FGuid, TObjectPtr<UHierarchyGraphNode_State>>& Pair : StateIDToNode)
			{
				TArray<FGuid>* Incoming = IncomingTransitionsByState.Find(Pair.Key);
				Pair.Value->SetIncomingTransitions(Incoming ? MoveTemp(*Incoming) : TArray<FGuid>());
			}
		}

		for (UEdGraphNode* Node : NodesToRemove)
		{
			if (Node)
			{
				RemoveNode(Node);
			}
		}

		for (UEdGraphNode* Node : NodesToAdd)
		{
			AddNode(Node, false, false);
		}

		// Link the transition pins now that every node has its input and output pins. Each resolved transition links
		// the source node's output pin to the target node's input pin (matched by the transition ID). Links are only
		// added when missing, so reused pins do not accumulate duplicate connections across rebuilds.
		for (const FResolvedTransition& Resolved : ResolvedTransitions)
		{
			if (!Resolved.TargetStateID.IsValid())
			{
				continue;
			}

			UHierarchyGraphNode_State* SourceNode = GetNode(Resolved.SourceStateID);
			UHierarchyGraphNode_State* TargetNode = GetNode(Resolved.TargetStateID);
			if (!SourceNode || !TargetNode)
			{
				continue;
			}

			UEdGraphPin* OutputPin = SourceNode->FindTransitionPin(Resolved.TransitionID, EGPD_Output);
			UEdGraphPin* InputPin = TargetNode->FindTransitionPin(Resolved.TransitionID, EGPD_Input);
			if (OutputPin && InputPin && !OutputPin->LinkedTo.Contains(InputPin))
			{
				OutputPin->MakeLinkTo(InputPin);
			}
		}

		// Compute layout after nodes are created
		ComputeLayout(MakeConstArrayView(NodesToAdd));

		// Place the transition pins on the node edges now that the node positions and sizes are final.
		UpdateTransitionPinLocations();
	}

	void UHierarchyGraph::UpdateTransitionPinLocations()
	{
		for (const FResolvedTransition& Resolved : ResolvedTransitions)
		{
			if (!Resolved.TargetStateID.IsValid())
			{
				continue;
			}

			UHierarchyGraphNode_State* SourceNode = GetNode(Resolved.SourceStateID);
			UHierarchyGraphNode_State* TargetNode = GetNode(Resolved.TargetStateID);
			if (!SourceNode || !TargetNode)
			{
				continue;
			}

			// The output pin sits on the source edge facing the target.
			// The input pin sits on the target edge facing the source.
			// When the target is a parent, it always stays on the parent's top edge.
			FIntPoint InputLocation;
			FIntPoint OutputLocation;
			if (Resolved.ParentTransition())
			{
				const int32 SourceCenterX = SourceNode->NodePosX + SourceNode->NodeWidth / 2;
				const int32 TargetX = FMath::Clamp(SourceCenterX - TargetNode->NodePosX, 0, TargetNode->NodeWidth);
				InputLocation = FIntPoint(TargetX, 0);
				OutputLocation = FIntPoint(SourceCenterX - SourceNode->NodePosX, 0);
			}
			else
			{
				InputLocation = Private::ComputeEdgePinLocation(TargetNode, SourceNode);
				OutputLocation = Private::ComputeEdgePinLocation(SourceNode, TargetNode);
			}
			TargetNode->SetTransitionPinLocation(Resolved.TransitionID, EGPD_Input, InputLocation);
			SourceNode->SetTransitionPinLocation(Resolved.TransitionID, EGPD_Output, OutputLocation);
		}
	}

	namespace Private
	{
		// Returns a point on Node's perimeter facing Other, in Node-local coordinates (X in [0, NodeWidth], Y in [0, NodeHeight]).
 		// The edge is chosen from the dominant axis of the direction to Other.
		// Along that edge, the free axis is set to the other state's projected position (clamped to the node).
		FIntPoint ComputeEdgePinLocation(TNotNull<const UHierarchyGraphNode_State*> Node, TNotNull<const UHierarchyGraphNode_State*> Other)
		{
			const FIntPoint Size(Node->NodeWidth, Node->NodeHeight);
			const FIntPoint NodePos(Node->NodePosX, Node->NodePosY);
			const FIntPoint NodeCenter(NodePos.X + Size.X / 2, NodePos.Y + Size.Y / 2);
			const FIntPoint OtherCenter(Other->NodePosX + Other->NodeWidth / 2, Other->NodePosY + Other->NodeHeight / 2);
			const FIntPoint Delta = OtherCenter - NodeCenter;

			if (FMath::Abs(Delta.X) >= FMath::Abs(Delta.Y))
			{
				// Horizontal dominant: right edge if Other is to the right, otherwise left edge. Slide along Y toward Other.
				const int32 X = Delta.X >= 0 ? Size.X : 0;
				const int32 Y = FMath::Clamp(OtherCenter.Y - NodePos.Y, 0, Size.Y);
				return FIntPoint(X, Y);
			}

			// Vertical dominant: bottom edge if Other is below, otherwise top edge. Slide along X toward Other.
			const int32 Y = Delta.Y >= 0 ? Size.Y : 0;
			const int32 X = FMath::Clamp(OtherCenter.X - NodePos.X, 0, Size.X);
			return FIntPoint(X, Y);
		}

		bool UpdateBounds(TNotNull<UHierarchyGraphNode_State*> Node, FIntPoint MinBound, FIntPoint MaxBound)
		{
			bool bUpdate = false;
			FIntPoint NewPosition = FIntPoint(Node->NodePosX, Node->NodePosY);

			const int32 DesiredPosX = MinBound.X - PaddingX;
			if (DesiredPosX != NewPosition.X)
			{
				NewPosition.X = DesiredPosX;
				bUpdate = true;
			}
			const int32 DesiredPosY = MinBound.Y - PaddingY - TitleBarHeight;
			if (DesiredPosY != NewPosition.Y)
			{
				NewPosition.Y = DesiredPosY;
				bUpdate = true;
			}

			FIntPoint NewSize = FIntPoint(Node->NodeWidth, Node->NodeHeight);

			const int32 DesiredBoundMaxX = MaxBound.X + PaddingX;
			if (DesiredBoundMaxX != NewPosition.X + NewSize.X)
			{
				NewSize.X = DesiredBoundMaxX - NewPosition.X;
				bUpdate = true;
			}
			const int32 DesiredBoundMaxY = MaxBound.Y + PaddingY;
			if (DesiredBoundMaxY != NewSize.Y + NewPosition.Y)
			{
				NewSize.Y = DesiredBoundMaxY - NewPosition.Y;
				bUpdate = true;
			}

			if (bUpdate)
			{
				Node->NodePosX = NewPosition.X;
				Node->NodePosY = NewPosition.Y;
				Node->NodeWidth = NewSize.X;
				Node->NodeHeight = NewSize.Y;
			}
			return bUpdate;
		}
	}

	void UHierarchyGraph::ComputeLayout(TConstArrayView<UEdGraphNode*> NewNodes)
	{
		// Layout root nodes horizontally
		if (RootNodes.Num() > 0)
		{
			FIntPoint CurrentPos(0, 0);
			FIntPoint PreviousNodeSize(0, 0);
			UHierarchyGraphNode_State* PreviousNode = nullptr;

			for (UHierarchyGraphNode_State* RootNode : RootNodes)
			{
				FIntPoint PositionToUse = FIntPoint(RootNode->NodePosX, RootNode->NodePosY);

				// If previous node size didn't change and neither node is new, preserve the current node's position
				if (PreviousNode == nullptr
					|| PreviousNodeSize.X != PreviousNode->NodeWidth
					|| PreviousNodeSize.Y != PreviousNode->NodeHeight
					|| NewNodes.Contains(PreviousNode)
					|| NewNodes.Contains(RootNode))
				{
					PositionToUse = CurrentPos;
				}

				PreviousNodeSize = FIntPoint(RootNode->NodeWidth, RootNode->NodeHeight);
				ComputeNodeLayout(NewNodes, RootNode, PositionToUse);

				PreviousNode = RootNode;
				CurrentPos.X = FMath::Max(CurrentPos.X, RootNode->NodePosX + RootNode->NodeWidth + HorizontalSpacing);
			}
		}
	}

	void UHierarchyGraph::ComputeNodeLayout(TConstArrayView<UEdGraphNode*> NewNodes, TNotNull<UHierarchyGraphNode_State*> Node, FIntPoint Position) const
	{
		// Set node position & size
		Node->NodePosX = Position.X;
		Node->NodePosY = Position.Y;
		Node->NodeWidth = DefaultNodeSize.X;
		Node->NodeHeight = DefaultNodeSize.Y;

		// Get child nodes
		TArray<UHierarchyGraphNode_State*> ChildNodes = Node->GetChildGraphNodes();
		if (ChildNodes.IsEmpty())
		{
			return;
		}

		// Layout children horizontally inside the parent
		FIntPoint MaxBound = FIntPoint(TNumericLimits<int32>::Lowest(), TNumericLimits<int32>::Lowest());
		FIntPoint MinBound = FIntPoint(TNumericLimits<int32>::Max(), TNumericLimits<int32>::Max());
		FIntPoint ChildPos = Position + FIntPoint(PaddingX, PaddingY + TitleBarHeight);
		FIntPoint PreviousChildSize(0, 0);
		UHierarchyGraphNode_State* PreviousChild = nullptr;

		for (UHierarchyGraphNode_State* ChildNode : ChildNodes)
		{
			FIntPoint PositionToUse = FIntPoint(ChildNode->NodePosX, ChildNode->NodePosY);

			// If previous child size didn't change and neither node is new, preserve the current child's position
			if (PreviousChild == nullptr
				|| PreviousChildSize.X != PreviousChild->NodeWidth
				|| PreviousChildSize.Y != PreviousChild->NodeHeight
				|| NewNodes.Contains(PreviousChild)
				|| NewNodes.Contains(ChildNode))
			{
				PositionToUse = ChildPos;
			}

			PreviousChildSize = FIntPoint(ChildNode->NodeWidth, ChildNode->NodeHeight);
			ComputeNodeLayout(NewNodes, ChildNode, PositionToUse);

			MinBound.X = FMath::Min(MinBound.X, ChildNode->NodePosX);
			MinBound.Y = FMath::Min(MinBound.Y, ChildNode->NodePosY);
			MaxBound.X = FMath::Max(MaxBound.X, ChildNode->NodePosX + ChildNode->NodeWidth);
			MaxBound.Y = FMath::Max(MaxBound.Y, ChildNode->NodePosY + ChildNode->NodeHeight);
			PreviousChild = ChildNode;
			ChildPos.X = FMath::Max(ChildPos.X, ChildNode->NodePosX + ChildNode->NodeWidth + HorizontalSpacing);
		}

		// Size parent to fit children
		if (!ChildNodes.IsEmpty())
		{
			Private::UpdateBounds(Node, MinBound, MaxBound);
		}
	}

	void UHierarchyGraph::OnNodeMoved(TNotNull<UHierarchyGraphNode_State*> Node, FVector2f PreviousPosition, FVector2f NewPosition)
	{
		const FVector2f DeltaPosition = NewPosition - PreviousPosition;
		UpdateChildPositions(Node, DeltaPosition);
		UpdateParentBounds(Node);
		UpdateTransitionPinLocations();
	}

	void UHierarchyGraph::UpdateChildPositions(TNotNull<UHierarchyGraphNode_State*> Node, const FVector2f DeltaPosition)
	{
		if (!DeltaPosition.IsNearlyZero())
		{
			TArray<const UStateTreeState*, TInlineAllocator<16>> AllChildStates;
			if (const UStateTreeState* State = GetState(Node->StateID))
			{
				AllChildStates.Add(State);
			}

			while (AllChildStates.Num())
			{
				const UStateTreeState* State = AllChildStates.Pop();
				for (const UStateTreeState* ChildState : State->Children)
				{
					if (UHierarchyGraphNode_State* ChildNode = GetNode(ChildState->ID))
					{
						ChildNode->NodePosX += (int32)DeltaPosition.X;
						ChildNode->NodePosY += (int32)DeltaPosition.Y;
						AllChildStates.Add(ChildState);
					}
				}
			}
		}
	}

	void UHierarchyGraph::UpdateParentBounds(TNotNull<UHierarchyGraphNode_State*> ChildNode)
	{
		//1. take parent's bound. bound is the min size to contains all child states
		//2. if new bound != old bound
		//	then update the size, then Parent->MoveTo, that will update the parents parents

		// Find the parent state
		const UStateTreeState* ChildState = GetState(ChildNode->StateID);
		if (!ChildState || !ChildState->Parent)
		{
			return;
		}

		// Get the parent node
		UHierarchyGraphNode_State* ParentNode = GetNode(ChildState->Parent->ID);
		if (!ParentNode)
		{
			return;
		}

		TArray<UHierarchyGraphNode_State*> ChildNodes = ParentNode->GetChildGraphNodes();
		if (ChildNodes.IsEmpty())
		{
			return;
		}

		FIntPoint MaxBound = FIntPoint(TNumericLimits<int32>::Lowest(), TNumericLimits<int32>::Lowest());
		FIntPoint MinBound = FIntPoint(TNumericLimits<int32>::Max(), TNumericLimits<int32>::Max());
		for (UHierarchyGraphNode_State* Child : ChildNodes)
		{
			MinBound.X = FMath::Min(MinBound.X, Child->NodePosX);
			MinBound.Y = FMath::Min(MinBound.Y, Child->NodePosY);
			MaxBound.X = FMath::Max(MaxBound.X, Child->NodePosX + Child->NodeWidth);
			MaxBound.Y = FMath::Max(MaxBound.Y, Child->NodePosY + Child->NodeHeight);
		}

		const bool bUpdate = Private::UpdateBounds(ParentNode, MinBound, MaxBound);
		if (bUpdate)
		{
			// Recursively update parent nodes
			UpdateParentBounds(ParentNode);
		}
	}
}
