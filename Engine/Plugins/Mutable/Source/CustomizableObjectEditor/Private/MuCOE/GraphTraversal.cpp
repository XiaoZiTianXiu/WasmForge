// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/GraphTraversal.h"

#include "Algo/Sort.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "MuCO/CustomizableObjectSystemPrivate.h"
#include "MuCO/LoadUtils.h"
#include "MuCOE/CustomizableObjectMacroLibrary/CustomizableObjectMacroLibrary.h"
#include "MuCOE/CustomizableObjectPin.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/Nodes/CustomizableObjectNodeEnumParameter.h"
#include "MuCOE/Nodes/CustomizableObjectNodeExposePin.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMacroInstance.h"
#include "MuCOE/Nodes/CONodeComponentSkeletalMesh.h"
#include "MuCOE/Nodes/CONodeModifierExtendSkeletalMeshSection.h"
#include "MuCOE/Nodes/CustomizableObjectNodeExternalPin.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshSection.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshSectionVariation.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMeshMorph.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMeshMorphStackApplication.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMeshReshape.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMeshVariation.h"
#include "MuCOE/Nodes/CustomizableObjectNodeSkeletalMeshParameter.h"
#include "MuCOE/Nodes/CustomizableObjectNodeObject.h"
#include "MuCOE/Nodes/CustomizableObjectNodeSkeletalMesh.h"
#include "MuCOE/Nodes/CustomizableObjectNodeStaticMesh.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTable.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTunnel.h"

#include "MuCOE/Nodes/CustomizableObjectNodeAnimationPose.h"
#include "MuCOE/Nodes/CustomizableObjectNodeObjectGroup.h"
#include "MuCOE/Nodes/CustomizableObjectNodeReroute.h"
#include "Nodes/CONodeExternalOperation.h"
#include "Nodes/CONodeClipMeshWithMesh.h"
#include "Nodes/CONodeConditional.h"
#include "Nodes/CONodeRemoveMesh.h"
#include "Nodes/CONodeTransformWithBone.h"
#include "Nodes/CONodeTransformInMesh.h"
#include "Nodes/CONodeSwitch.h"
#include "UObject/UObjectIterator.h"


TArray<UEdGraphPin*> FollowPinArray(const UEdGraphPin& Pin, bool bIgnoreOrphan, bool* bOutCycleDetected)
{
	MUTABLE_CPUPROFILER_SCOPE(FollowPinArray)
	
	bool bCycleDetected = false;
		
	TArray<UEdGraphPin*> Result;

	// Early out optimization
	if (Pin.LinkedTo.IsEmpty())
	{
		if (bOutCycleDetected)
		{
			*bOutCycleDetected = bCycleDetected;	
		}

		return Result;
	}
	
	TSet<const UEdGraphPin*> Visited;
	Visited.Reserve(32);

	TArray<const UEdGraphPin*> PinsToVisit;
	PinsToVisit.Reserve(32);
	
	PinsToVisit.Add(&Pin);
	while (PinsToVisit.Num())
	{
		const UEdGraphPin& CurrentPin = *PinsToVisit.Pop();

		if (bIgnoreOrphan && IsPinOrphan(CurrentPin))
		{
			continue;
		}

		Visited.FindOrAdd(&CurrentPin, &bCycleDetected);
		if (bCycleDetected)
		{
			continue;
		}

		for (UEdGraphPin* LinkedPin : CurrentPin.LinkedTo)
		{
			if (bIgnoreOrphan && IsPinOrphan(*LinkedPin))
			{
				continue;
			}

			if (const UCustomizableObjectNodeReroute* NodeReroute = Cast<UCustomizableObjectNodeReroute>(LinkedPin->GetOwningNodeUnchecked()))
			{
				PinsToVisit.Add(Pin.Direction == EGPD_Input ? NodeReroute->GetInputPin() : NodeReroute->GetOutputPin());
			}
			else if (const UCustomizableObjectNodeExternalPin* ExternalPinNode = Cast<UCustomizableObjectNodeExternalPin>(LinkedPin->GetOwningNodeUnchecked()))
			{
				check(Pin.Direction == EGPD_Input);
				
				if (const UCustomizableObjectNodeExposePin* LinkedNode = ExternalPinNode->GetNodeExposePin())
				{
					const UEdGraphPin* ExposePin = LinkedNode->InputPin();
					check(ExposePin);
					PinsToVisit.Add(ExposePin);
				}
			}
			else if (const UCustomizableObjectNodeExposePin* ExposePinNode = Cast<UCustomizableObjectNodeExposePin>(LinkedPin->GetOwningNodeUnchecked()))
			{
				check(Pin.Direction == EGPD_Output);

				for (TObjectIterator<UCustomizableObjectNodeExternalPin> It; It; ++It)
				{
					const UCustomizableObjectNodeExternalPin* LinkedNode = *It;
					
					if (LinkedNode &&
						LinkedNode->GetNodeExposePin() == ExposePinNode)
					{
						const UEdGraphPin* ExternalPin = LinkedNode->GetExternalPin();
						check(ExternalPin);
						PinsToVisit.Add(ExternalPin);
					}
				}
			}
			else
			{
				Result.Add(LinkedPin);
			}
		}
	}

	if (bOutCycleDetected)
	{
		*bOutCycleDetected = bCycleDetected;	
	}

	return Result;
}


TArray<UEdGraphPin*> FollowInputPinArray(const UEdGraphPin& Pin, bool* bOutCycleDetected)
{
	check(Pin.Direction == EGPD_Input);
	return FollowPinArray(Pin, true, bOutCycleDetected);
}


UEdGraphPin* FollowInputPin(const UEdGraphPin& Pin, bool* CycleDetected)
{
	TArray<UEdGraphPin*> Result = FollowInputPinArray(Pin, CycleDetected);
	check(Result.Num() <= 1); // Use FollowInputPinArray if the pin can have more than one input.

	if (!Result.IsEmpty())
	{
		UEdGraphPin* FoundPin = Result[0];
		if (FoundPin)
		{
			// A reroute node should never be the owner of the returned pin as they only work as intermediary between nodes with no real functionality
			check(!FoundPin->GetOwningNode()->IsA(UCustomizableObjectNodeReroute::StaticClass()));
		}
		return FoundPin;
	}
	else
	{
		return nullptr;
	}
}


TArray<UEdGraphPin*> FollowOutputPinArray(const UEdGraphPin& Pin, bool* bOutCycleDetected)
{
	check(Pin.Direction == EGPD_Output);
	return FollowPinArray(Pin, true, bOutCycleDetected);
}


UEdGraphPin* FollowOutputPin(const UEdGraphPin& Pin, bool* CycleDetected)
{
	TArray<UEdGraphPin*> Result = FollowOutputPinArray(Pin, CycleDetected);
	check(Result.Num() <= 1); // Use FollowInputPinArray if the pin can have more than one input.

	if (!Result.IsEmpty())
	{
		UEdGraphPin* FoundPin = Result[0];
		if (FoundPin)
		{
			// A reroute node should never be the owner of the returned pin as they only work as intermediary between nodes with no real functionality
			check(!FoundPin->GetOwningNode()->IsA(UCustomizableObjectNodeReroute::StaticClass()));
		}
		return FoundPin;
	}
	else
	{
		return nullptr;
	}
}


TArray<UEdGraphPin*> ReverseFollowPinArray(const UEdGraphPin& Pin, bool bIgnoreOrphan, bool* bOutCycleDetected)
{
	bool bCycleDetected = false;
		
	TArray<UEdGraphPin*> Result;
	
	TSet<const UEdGraphPin*> Visited;

	TArray<UEdGraphPin*> PinsToVisit;
	PinsToVisit.Add(const_cast<UEdGraphPin*>(&Pin));
	while (PinsToVisit.Num())
	{
		UEdGraphPin& CurrentPin = *PinsToVisit.Pop();

		if (!bIgnoreOrphan && IsPinOrphan(CurrentPin))
		{
			continue;
		}

		Visited.FindOrAdd(&CurrentPin, &bCycleDetected);
		if (bCycleDetected)
		{
			continue;
		}
		
		if (const UCustomizableObjectNodeExposePin* ExposePinNode = Cast<UCustomizableObjectNodeExposePin>(CurrentPin.GetOwningNodeUnchecked()))
		{
			check(Pin.Direction == EGPD_Input);

			for (TObjectIterator<UCustomizableObjectNodeExternalPin> It; It; ++It)
			{
				const UCustomizableObjectNodeExternalPin* LinkedNode = *It;

				if (IsValid(LinkedNode) &&
					!LinkedNode->IsTemplate() &&
					LinkedNode->GetNodeExposePin() == ExposePinNode)
				{
					const UEdGraphPin* ExternalPin = LinkedNode->GetExternalPin();
					check(ExternalPin);

					for (UEdGraphPin* LinkedPin : ExternalPin->LinkedTo)
					{
						PinsToVisit.Add(LinkedPin);
					}
				}
			}
		}
		else if (const UCustomizableObjectNodeExternalPin* ExternalPinNode = Cast<UCustomizableObjectNodeExternalPin>(CurrentPin.GetOwningNodeUnchecked()))
		{
			check(Pin.Direction == EGPD_Output);
				
			if (const UCustomizableObjectNodeExposePin* LinkedNode = ExternalPinNode->GetNodeExposePin())
			{
				const UEdGraphPin* ExposePin = LinkedNode->InputPin();
				check(ExposePin);

				for (UEdGraphPin* LinkedPin : ExposePin->LinkedTo)
				{
					PinsToVisit.Add(LinkedPin);
				}
			}
		}
		else if (const UCustomizableObjectNodeReroute* NodeReroute = Cast<UCustomizableObjectNodeReroute>(CurrentPin.GetOwningNodeUnchecked()))
		{
			UEdGraphPin* ReroutePin = Pin.Direction == EGPD_Output ? NodeReroute->GetInputPin() : NodeReroute->GetOutputPin();

			for (UEdGraphPin* LinkedPin : ReroutePin->LinkedTo)
			{
				PinsToVisit.Add(LinkedPin);
			}
		}
		else
		{
			if (bIgnoreOrphan || !IsPinOrphan(CurrentPin))
			{
				Result.Add(&CurrentPin);
			}
		}
	}
	
	if (bOutCycleDetected)
	{
		*bOutCycleDetected = bCycleDetected;	
	}
	
	return Result;
}


UCustomizableObjectNodeObject* GetRootNode(const UCustomizableObject* Object)
{
	if (!Object || Object->GetPrivate()->IsCookedForEditor()) // TODO: Review if IsCookedForEditor is needed
	{
		return nullptr;
	}
	
	for (UEdGraphNode* Node : Object->GetPrivate()->GetSource()->Nodes)
	{
		if (UCustomizableObjectNodeObject* NodeObject = Cast<UCustomizableObjectNodeObject>(Node))
		{
			if (NodeObject->bIsBase)
			{
				return NodeObject;
			}
		}
	}

	return nullptr;
}


bool GetParentsUntilRoot(const UCustomizableObject* Object, TArray<UCustomizableObjectNodeObject*>& ArrayNodeObject, TArray<const  UCustomizableObject*>& ArrayCustomizableObject)
{
	UCustomizableObjectNodeObject* Root = GetRootNode(Object);

	bool bSuccess = true;

	if (Root)
	{
		if (!ArrayCustomizableObject.Contains(Object))
		{
			ArrayNodeObject.Add(Root);
			ArrayCustomizableObject.Add(Object);
		}
		else
		{
			// This object has already been visited which means that there is a Cycle between Customizable Objects
			return false;
		}

		if (Root->ParentObject != nullptr)
		{
			bSuccess = GetParentsUntilRoot(Root->ParentObject, ArrayNodeObject, ArrayCustomizableObject);
		}
	}

	return bSuccess;
}


bool HasCandidateAsParent(UCustomizableObjectNodeObject* Node, UCustomizableObject* ParentCandidate)
{
	if (Node->ParentObject == ParentCandidate)
	{
		return true;
	}

	if (Node->ParentObject != nullptr)
	{
		UCustomizableObjectNodeObject* ParentNodeObject = GetRootNode(Node->ParentObject);

		if (ParentNodeObject->ParentObject)
		{
			return HasCandidateAsParent(ParentNodeObject, ParentCandidate);
		}
		else
		{
			return false;
		}
	}

	return false;
}


UCustomizableObject* GetFullGraphRootObject(const UCustomizableObjectNodeObject* Node, TArray<const UObject*>& VisitedObjects)
{
	if (Node && Node->ParentObject != nullptr)
	{
		VisitedObjects.Add(Node->ParentObject);

		UCustomizableObjectNodeObject* Root = GetRootNode(Node->ParentObject);

		if (Root->ParentObject == nullptr)
		{
			return Node->ParentObject;
		}
		else
		{
			if (VisitedObjects.Contains(Root->ParentObject))
			{
				//There is a cycle
				return nullptr;
			}
			else
			{
				return GetFullGraphRootObject(Root, VisitedObjects);
			}
		}
	}

	return nullptr;
}




UCustomizableObject* GraphTraversal::GetObject(const UCustomizableObjectNode& Node)
{
	if (Node.IsInMacro())
	{
		return nullptr;
	}

	return CastChecked<UCustomizableObject>(Node.GetGraph()->GetOuter());
}


UCustomizableObject* GraphTraversal::GetRootObject(UCustomizableObject* ChildObject, TArray<const UObject*>* OutVisitedObjects)
{
	const UCustomizableObject* ConstChildObject = ChildObject;
	return const_cast<UCustomizableObject*>(GetRootObject(ConstChildObject, OutVisitedObjects));
}


const UCustomizableObject* GraphTraversal::GetRootObject(const UCustomizableObject* ChildObject, TArray<const UObject*>* OutVisitedObjects)
{
	if (ChildObject && ChildObject->GetPrivate()->IsCookedForEditor()) // TODO: Review if IsCookedForEditor is needed
	{
		return ChildObject;
	}

	// Grab a node to start the search -> Get the root since it should be always present
	UCustomizableObjectNodeObject* ObjectRootNode = GetRootNode(ChildObject);

	if (ObjectRootNode && ObjectRootNode->ParentObject)
	{
		if (!OutVisitedObjects)	
		{
			TArray<const UObject*> VisitedObjects;
			return GetFullGraphRootObject(ObjectRootNode, VisitedObjects);
		}
		else
		{
			return GetFullGraphRootObject(ObjectRootNode, *OutVisitedObjects);
		}
	}

	// No parent object found, return input as the parent of the graph
	// This can also mean the ObjectRootNode does not exist because it has not been opened yet (so no nodes have been generated)
	return ChildObject;
}


void RecursiveVisitNodes(UCustomizableObjectNode& CurrentNode, const TFunction<void(UCustomizableObjectNode&)>& VisitFunction,
	TArray<const UCustomizableObjectNodeMacroInstance*>& MacroContext, TSet<TPair<UCustomizableObjectNode*, TArray<const UCustomizableObjectNodeMacroInstance*>>>& VisitedNodes, const TMultiMap<FGuid, UCustomizableObjectNodeObject*>& ObjectGroupMap)
{
	// Check if we already visited this node
	if (VisitedNodes.Contains({&CurrentNode, MacroContext}))
	{
		return;
	}

	// Add it to the cache of already visited nodes
	VisitedNodes.Add({ &CurrentNode, MacroContext});

	// Visit the current Node
	VisitFunction(CurrentNode);

	// Iterate through all nodes linked to the current node
	for (UEdGraphPin* Pin : CurrentNode.GetAllNonOrphanPins())
	{
		if (Pin->Direction != EGPD_Input)
		{
			continue;
		}

		for (UEdGraphPin* ConnectedPin : FollowInputPinArray(*Pin))
		{
			UEdGraphNode* ConnectedNode = ConnectedPin->GetOwningNode();

			if (UCustomizableObjectNodeObjectGroup* ObjectGroupNode = Cast<UCustomizableObjectNodeObjectGroup>(ConnectedNode))
			{
				// Visit the pins directly connected to the ObjectGroup node such as the child objects and projectors
				RecursiveVisitNodes(*ObjectGroupNode, VisitFunction, MacroContext, VisitedNodes, ObjectGroupMap);

				// Visit the child objects in other COs
				TArray<UCustomizableObjectNodeObject*> ChildObjectNodes;
				ObjectGroupMap.MultiFind(ObjectGroupNode->NodeGuid, ChildObjectNodes);

				for (UCustomizableObjectNode* ChildObjectNode : ChildObjectNodes)
				{
					RecursiveVisitNodes(*ChildObjectNode, VisitFunction, MacroContext, VisitedNodes, ObjectGroupMap);
				}
			}

			else if (UCustomizableObjectNodeMacroInstance* MacroInstanceNode = Cast<UCustomizableObjectNodeMacroInstance>(ConnectedNode))
			{
				// First visit the graph of the Macro
				if (const UEdGraphPin* OutputPin = MacroInstanceNode->GetMacroTunnelPin(ECOMacroIOType::COMVT_Output, ConnectedPin->PinName))
				{
					if (UCustomizableObjectNode* OutputNode = Cast<UCustomizableObjectNode>(OutputPin->GetOwningNode()))
					{
						MacroContext.Push(MacroInstanceNode);
						RecursiveVisitNodes(*OutputNode, VisitFunction, MacroContext, VisitedNodes, ObjectGroupMap);
						MacroContext.Pop();
					}
				}

				// Continue visiting from the Macro
				RecursiveVisitNodes(*MacroInstanceNode, VisitFunction, MacroContext, VisitedNodes, ObjectGroupMap);
			}

			else if (UCustomizableObjectNode* Node = Cast<UCustomizableObjectNode>(ConnectedNode))
			{
				RecursiveVisitNodes(*Node, VisitFunction, MacroContext, VisitedNodes, ObjectGroupMap);
			}
		}
	}
}


void GraphTraversal::VisitNodes(UCustomizableObjectNode& StartNode, const TFunction<void(UCustomizableObjectNode&)>& VisitFunction, const TMultiMap<FGuid, UCustomizableObjectNodeObject*>* ObjectGroupMap, TArray<const UCustomizableObjectNodeMacroInstance*>* MacroContext)
{
	// Set to keep tracking of the visited nodes. We use the macro context to re-visit macros that can be instantiated more than once.
	TSet<TPair<UCustomizableObjectNode*, TArray<const UCustomizableObjectNodeMacroInstance*>>> VisitedNodes;
	
	TMultiMap<FGuid, UCustomizableObjectNodeObject*> LocalObjectGroupMap;
	TArray<const UCustomizableObjectNodeMacroInstance*> LocalMacroContext;

	if (!ObjectGroupMap)
	{
		LocalObjectGroupMap = GetNodeGroupObjectNodeMapping(GetObject(StartNode));
		ObjectGroupMap = &LocalObjectGroupMap;
	}

	RecursiveVisitNodes(StartNode, VisitFunction, MacroContext ? *MacroContext : LocalMacroContext, VisitedNodes, *ObjectGroupMap);

	check(MacroContext ? MacroContext->IsEmpty() : LocalMacroContext.IsEmpty());
}


const UEdGraphPin* GraphTraversal::FindIOPinSourceThroughMacroContext(const UEdGraphPin& Pin, TArray<const UCustomizableObjectNodeMacroInstance*>* MacroContext)
{
	const UEdGraphPin* ReturnPin = nullptr;
	const UEdGraphNode* Node = Pin.GetOwningNode();
	check(Node);

	if (const UCustomizableObjectNodeMacroInstance* NodeMacro = Cast<UCustomizableObjectNodeMacroInstance>(Node))
	{
		if (const UEdGraphPin* OutputPin = NodeMacro->GetMacroTunnelPin(Pin.Direction == EGPD_Output ? ECOMacroIOType::COMVT_Output : ECOMacroIOType::COMVT_Input, Pin.PinName))
		{
			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*OutputPin))
			{
				TArray<const UCustomizableObjectNodeMacroInstance*> NewMacroContext;

				if (!MacroContext)
				{
					MacroContext = &NewMacroContext;
				}
				else if (MacroContext->Contains(NodeMacro))
				{
					return nullptr;
				}

				MacroContext->Push(NodeMacro);
				ReturnPin = GraphTraversal::FindIOPinSourceThroughMacroContext(*ConnectedPin, MacroContext);
				MacroContext->Pop();
			}
		}
	}

	else if (const UCustomizableObjectNodeTunnel* NodeTunnel = Cast<UCustomizableObjectNodeTunnel>(Node))
	{
		if (MacroContext && MacroContext->Num())
		{
			const UCustomizableObjectNodeMacroInstance* MacroInstanceNode = MacroContext->Pop();

			if (MacroInstanceNode)
			{
				if (const UEdGraphPin* FollowPin = MacroInstanceNode->GetVariablePin(Pin))
				{
					if (const UEdGraphPin* ConnectedPin = NodeTunnel->bIsInputNode ? FollowInputPin(*FollowPin) : FollowOutputPin(*FollowPin))
					{
						ReturnPin = GraphTraversal::FindIOPinSourceThroughMacroContext(*ConnectedPin, MacroContext);
					}
				}
			}

			MacroContext->Push(MacroInstanceNode);
		}
	}

	else
	{
		ReturnPin = &Pin;
	}

	return ReturnPin;
}


UCustomizableObjectNodeObject* GraphTraversal::GetFullGraphRootNode(const UCustomizableObject* Object, TArray<const UCustomizableObject*>& VisitedObjects)
{
	if (Object && !Object->GetPrivate()->IsCookedForEditor()) // TODO: Review if IsCookedForEditor is needed
	{
		VisitedObjects.Add(Object);

		UCustomizableObjectNodeObject* Root = GetRootNode(Object);

		if (Root->ParentObject == nullptr)
		{
			return Root;
		}
		else
		{
			if (VisitedObjects.Contains(Root->ParentObject))
			{
				//There is a cycle
				return nullptr;
			}
			else
			{
				return GraphTraversal::GetFullGraphRootNode(Root->ParentObject, VisitedObjects);
			}
		}
	}

	return nullptr;
}


const UEdGraphPin* FindMeshBaseSource(const UEdGraphPin& Pin, const bool bOnlyLookForStaticMesh, TArray<const UCustomizableObjectNodeMacroInstance*> MacroContext)
{
	check(Pin.Direction == EGPD_Output);
	check(Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Mesh
		||
		Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_MeshSection
		||
		Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Modifier
	);

	const UEdGraphNode* Node = Pin.GetOwningNode();
	check(Node);

	if (Cast<UCustomizableObjectNodeSkeletalMesh>(Node))
	{
		if (!bOnlyLookForStaticMesh)
		{
			return &Pin;
		}
	}

	else if (Cast<UCustomizableObjectNodeStaticMesh>(Node))
	{
		return &Pin;
	}

	else if (const UCustomizableObjectNodeMeshReshape* TypedNodeReshape = Cast<UCustomizableObjectNodeMeshReshape>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeReshape->BaseMeshPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (const UCustomizableObjectNodeMeshMorph* TypedNodeMorph = Cast<UCustomizableObjectNodeMeshMorph>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeMorph->MeshPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (const UCONodeSwitch* TypedNodeSwitch = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_Mesh))
	{
		if (const UEdGraphPin* EnumParameterPin = FollowInputPin(*TypedNodeSwitch->SwitchParameterPinReference.Get()))
		{
			if (const UCustomizableObjectNodeEnumParameter* EnumNode = Cast<UCustomizableObjectNodeEnumParameter>(EnumParameterPin->GetOwningNode()))
			{
				if (const UEdGraphPin* DefaultPin = TypedNodeSwitch->SwitchPins[EnumNode->DefaultIndex].Get())
				{
					if (const UEdGraphPin* ConnectedPin = FollowInputPin(*DefaultPin))
					{
						return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
					}
				}
			}
		}
	}

	else if (const UCustomizableObjectNodeMeshVariation* TypedNodeMeshVar = Cast<UCustomizableObjectNodeMeshVariation>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeMeshVar->DefaultPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}

		for (int32 i = 0; i < TypedNodeMeshVar->GetNumVariations(); ++i)
		{
			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeMeshVar->VariationPin(i)))
			{
				return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
			}
		}
	}

	else if (const UCONodeSkeletalMeshSection* TypedNodeMat = Cast<UCONodeSkeletalMeshSection>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeMat->GetMeshPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (const UCONodeSkeletalMeshSectionVariation* TypedNodeMatVar = Cast<UCONodeSkeletalMeshSectionVariation>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeMatVar->DefaultPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (const UCONodeModifierExtendSkeletalMeshSection* TypedNodeExtend = Cast<UCONodeModifierExtendSkeletalMeshSection>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeExtend->AddMeshPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (const UCustomizableObjectNodeMeshMorphStackApplication* TypedNodeMorphStackApp = Cast<UCustomizableObjectNodeMeshMorphStackApplication>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeMorphStackApp->GetMeshPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (const UCustomizableObjectNodeMeshReshape* NodeMeshReshape = Cast<UCustomizableObjectNodeMeshReshape>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*NodeMeshReshape->BaseMeshPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (Cast<UCustomizableObjectNodeTable>(Node))
	{
		if (!bOnlyLookForStaticMesh)
		{
			return &Pin;
		}
	}

	else if (const UCustomizableObjectNodeAnimationPose* NodeMeshPose = Cast<UCustomizableObjectNodeAnimationPose>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*NodeMeshPose->GetInputMeshPin()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (Cast<UCustomizableObjectNodeSkeletalMeshParameter>(Node))
	{
		if (!bOnlyLookForStaticMesh)
		{
			return &Pin;
		}
	}

	else if (const UCustomizableObjectNodeMacroInstance* NodeMacro = Cast<UCustomizableObjectNodeMacroInstance>(Node))
	{
		if (const UEdGraphPin* OutputPin = NodeMacro->GetMacroTunnelPin(ECOMacroIOType::COMVT_Output, Pin.PinName))
		{
			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*OutputPin))
			{
				MacroContext.Push(NodeMacro);
				return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
			}
		}
	}

	else if (const UCustomizableObjectNodeTunnel* NodeTunnel = Cast<UCustomizableObjectNodeTunnel>(Node))
	{
		const UCustomizableObjectNodeMacroInstance* MacroInstanceNode = MacroContext.Pop();
		check(MacroInstanceNode);

		if (const UEdGraphPin* InputPin = MacroInstanceNode->GetVariablePin(Pin))
		{
			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*InputPin))
			{
				return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
			}
		}
	}
	
	else if (const UCONodeClipMeshWithMesh* NodeClipMeshWithMesh = Cast<UCONodeClipMeshWithMesh>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*NodeClipMeshWithMesh->BaseMeshPin.Get()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}
	
	else if (const UCONodeRemoveMesh* NodeMeshRemoveMesh = Cast<UCONodeRemoveMesh>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*NodeMeshRemoveMesh->BaseMeshPin.Get()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (const UCONodeTransformWithBone* NodeTransformWithBone = Cast<UCONodeTransformWithBone>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*NodeTransformWithBone->BaseMeshPin.Get()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}
	
	else if (const UCONodeTransformInMesh* NodeTransformWithMesh = Cast<UCONodeTransformInMesh>(Node))
	{
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*NodeTransformWithMesh->BaseMeshPin.Get()))
		{
			return FindMeshBaseSource(*ConnectedPin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (const UCONodeConditional* NodeConditional = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_Mesh))
	{
		if (const UEdGraphPin* ConnectedTruePin = FollowInputPin(*NodeConditional->TrueOptionPinReference.Get()))		
		{
			return FindMeshBaseSource(*ConnectedTruePin, bOnlyLookForStaticMesh, MacroContext);
		}
		
		if (const UEdGraphPin* ConnectedFalsePin = FollowInputPin(*NodeConditional->FalseOptionPinReference.Get()))
		{
			return FindMeshBaseSource(*ConnectedFalsePin, bOnlyLookForStaticMesh, MacroContext);
		}
	}

	else if (Cast<UCONodeExternalOperation>(Node))
	{
		if (!bOnlyLookForStaticMesh)
		{
			return &Pin;
		}
	}

	else
	{
		unimplemented(); // Case missing.
	}
	
	return nullptr;
}


namespace GraphTraversal::BackwardsCompatible
{
	UCONodeComponentSkeletalMesh* FindComponentSkeletalMesh(const UEdGraph& Graph, const FName& ComponentName, TSet<const UEdGraph*>& VisitedGraphs, TArray<const UCustomizableObjectNodeMacroInstance*>* MacroContext)
	{
		bool bAlreadyVisited = false;
		VisitedGraphs.Add(&Graph, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			return nullptr;
		}

		TArray<const UCustomizableObjectNodeMacroInstance*> LocalMacroContext;
		if (!MacroContext)
		{
			MacroContext = &LocalMacroContext;
		}

		for (UEdGraphNode* Node : Graph.Nodes)
		{
			UCONodeComponentSkeletalMesh* ComponentNode = Cast<UCONodeComponentSkeletalMesh>(Node);
			
			if (ComponentNode &&
				ComponentNode->GetComponentName(MacroContext) == ComponentName)
			{
				return ComponentNode;
			}
		}
		
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			if (const UCustomizableObjectNodeMacroInstance* MacroInstanceNode = Cast<UCustomizableObjectNodeMacroInstance>(Node))
			{
				const UCustomizableObjectMacro* Macro = MacroInstanceNode->ParentMacro;
				const UCustomizableObjectMacroLibrary* MacroLibrary = MacroInstanceNode->ParentMacroLibrary;

				if (!Macro || !Macro->Graph ||
					Macro->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad) ||
					(MacroLibrary && MacroLibrary->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad)))
				{
					continue;
				}

				MacroContext->Push(MacroInstanceNode);
				UCONodeComponentSkeletalMesh* ComponentNode = FindComponentSkeletalMesh(*Macro->Graph, ComponentName, VisitedGraphs, MacroContext);
				MacroContext->Pop();

				if (ComponentNode)
				{
					return ComponentNode;
				}
			}

			else if (const UCustomizableObjectNodeObject* ObjectNode = Cast<UCustomizableObjectNodeObject>(Node))
			{
				const UCustomizableObject* ParentObject = ObjectNode->ParentObject;
				
				if (!ParentObject || ParentObject->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
				{
					continue;
				}

				const UCustomizableObjectNodeObject* ParentRootNode = GetRootNode(ParentObject);
				if (!ParentRootNode || !ParentRootNode->GetGraph())
				{
					continue;
				}

				// No Macro context is carried over: the parent is a different Customizable Object reached by property,
				// not a Macro this chain entered and has to leave by the same instance.
				if (UCONodeComponentSkeletalMesh* ComponentNode = FindComponentSkeletalMesh(*ParentRootNode->GetGraph(), ComponentName, VisitedGraphs))
				{
					return ComponentNode;
				}
			}
		}

		return nullptr;
	}


	UCONodeComponentSkeletalMesh* FindLinkedComponentSkeletalMesh(const UCustomizableObjectNode& Node)
	{
		using FMacroContext = TArray<const UCustomizableObjectNodeMacroInstance*>;
		using FPinToVisit = TPair<const UEdGraphPin*, FMacroContext>;

		TSet<FPinToVisit> VisitedPins;
		TArray<FPinToVisit> PinsToVisit;

		auto AddOutputPins = [&PinsToVisit](const UEdGraphNode& FromNode, const FMacroContext& MacroContext)
		{
			for (const UEdGraphPin* Pin : FromNode.Pins)
			{
				if (Pin && Pin->Direction == EGPD_Output)
				{
					PinsToVisit.Emplace(Pin, MacroContext);
				}
			}
		};

		AddOutputPins(Node, FMacroContext());

		while (!PinsToVisit.IsEmpty())
		{
			const FPinToVisit Current = PinsToVisit.Pop();
			const UEdGraphPin* Pin = Current.Key;
			const FMacroContext& MacroContext = Current.Value;

			for (const UEdGraphPin* LinkedPin : FollowOutputPinArray(*Pin))
			{
				bool bAlreadyVisited = false;
				VisitedPins.Add(FPinToVisit(LinkedPin, MacroContext), &bAlreadyVisited);
				if (bAlreadyVisited)
				{
					continue;
				}

				UEdGraphNode* LinkedNode = LinkedPin->GetOwningNode();

				if (UCONodeComponentSkeletalMesh* ComponentNode = Cast<UCONodeComponentSkeletalMesh>(LinkedNode))
				{
					return ComponentNode;
				}

				if (const UCustomizableObjectNodeMacroInstance* MacroInstanceNode = Cast<UCustomizableObjectNodeMacroInstance>(LinkedNode))
				{
					const UCustomizableObjectMacro* Macro = MacroInstanceNode->ParentMacro;
					const UCustomizableObjectMacroLibrary* MacroLibrary = MacroInstanceNode->ParentMacroLibrary;

					if (Macro && !Macro->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad) &&
						!(MacroLibrary && MacroLibrary->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad)))
					{
						if (const UEdGraphPin* TunnelPin = MacroInstanceNode->GetMacroTunnelPin(ECOMacroIOType::COMVT_Input, LinkedPin->PinName))
						{
							FMacroContext InnerContext = MacroContext;
							InnerContext.Push(MacroInstanceNode);

							PinsToVisit.Emplace(TunnelPin, MoveTemp(InnerContext));
						}
					}

					continue;
				}

				const UCustomizableObjectNodeTunnel* TunnelNode = Cast<UCustomizableObjectNodeTunnel>(LinkedNode);
				if (TunnelNode && !TunnelNode->bIsInputNode)
				{
					if (!MacroContext.IsEmpty())
					{
						FMacroContext OuterContext = MacroContext;
						const UCustomizableObjectNodeMacroInstance* MacroInstanceNode = OuterContext.Pop();

						if (const UEdGraphPin* InstancePin = MacroInstanceNode->GetVariablePin(*LinkedPin))
						{
							PinsToVisit.Emplace(InstancePin, MoveTemp(OuterContext));
						}
					}
					else if (TunnelNode->ParentMacro)
					{
						for (TObjectIterator<UCustomizableObjectNodeMacroInstance> It; It; ++It)
						{
							const UCustomizableObjectNodeMacroInstance* MacroInstanceNode = *It;
							if (!MacroInstanceNode ||
								MacroInstanceNode->ParentMacro != TunnelNode->ParentMacro)
							{
								continue;
							}

							if (const UEdGraphPin* InstancePin = MacroInstanceNode->GetVariablePin(*LinkedPin))
							{
								PinsToVisit.Emplace(InstancePin, FMacroContext());
							}
						}
					}

					continue;
				}

				AddOutputPins(*LinkedNode, MacroContext);
			}
		}

		return nullptr;
	}


	TArray<UEdGraphPin*> FollowPinArrayThroughReroutes(const UEdGraphPin& Pin)
	{
		TArray<UEdGraphPin*> Result;

		TSet<const UEdGraphPin*> VisitedPins;
		TArray<const UEdGraphPin*> PinsToVisit = { &Pin };
		while (!PinsToVisit.IsEmpty())
		{
			const UEdGraphPin* CurrentPin = PinsToVisit.Pop();

			// Orphaned pins are not used, as for FollowPinArray
			if (IsPinOrphan(*CurrentPin))
			{
				continue;
			}

			bool bAlreadyVisited = false;
			VisitedPins.Add(CurrentPin, &bAlreadyVisited);
			if (bAlreadyVisited)
			{
				continue;
			}

			for (UEdGraphPin* LinkedPin : CurrentPin->LinkedTo)
			{
				// Orphaned pins are not used, as for FollowPinArray
				if (IsPinOrphan(*LinkedPin))
				{
					continue;
				}

				if (const UCustomizableObjectNodeReroute* RerouteNode = Cast<UCustomizableObjectNodeReroute>(LinkedPin->GetOwningNode()))
				{
					PinsToVisit.Add(Pin.Direction == EGPD_Input ? RerouteNode->GetInputPin() : RerouteNode->GetOutputPin());
				}
				else
				{
					Result.Add(LinkedPin);
				}
			}
		}

		return Result;
	}
}



void GetNodeGroupObjectNodeMappingImmersive(UCustomizableObject* Object, IAssetRegistry& AssetRegistry, TSet<UCustomizableObject*>& Visited, TMultiMap<FGuid, UCustomizableObjectNodeObject*>& Mapping, bool bAsync, bool& bPendingLoad)
{
	MUTABLE_CPUPROFILER_SCOPE(GetNodeGroupObjectNodeMappingImmersive);
	
	if (!Object || Object->GetPrivate()->IsCookedForEditor() || Visited.Contains(Object)) // TODO: Review if IsCookedForEditor is needed
	{
		return;
	}

	Visited.Add(Object);
	
	const bool bHasGroupNodes = Object->GetPrivate()->GetSource()->Nodes.ContainsByPredicate([](const TObjectPtr<UEdGraphNode>& Node)
	{
		return Node.IsA(UCustomizableObjectNodeObjectGroup::StaticClass());
	});
	
	if (!bHasGroupNodes)
	{
		return;
	}
	
	TArray<FName> ArrayReferenceNames;
	AssetRegistry.GetReferencers(*Object->GetOuter()->GetPathName(), ArrayReferenceNames, UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Hard);

	FARFilter Filter;
	Filter.bIncludeOnlyOnDiskAssets = IsRunningCookCommandlet();	// when cooking, only search on-disk packages, to ensure deterministic results
	
	for (const FName& ReferenceName : ArrayReferenceNames)
	{
		if (!ReferenceName.ToString().StartsWith(TEXT("/TempAutosave")))
		{
			Filter.PackageNames.Add(ReferenceName);
		}
	}
	
	if (ArrayReferenceNames.IsEmpty())
	{
		return;
	}

	Filter.ClassPaths.Add(UCustomizableObject::StaticClass()->GetClassPathName());
	
	TArray<FAssetData> ArrayAssetData;
	AssetRegistry.GetAssets(Filter, ArrayAssetData);
	// Asset registry results are in hash order; compile order must not depend on it.
	Algo::Sort(ArrayAssetData, [](const FAssetData& A, const FAssetData& B)
	{
		return A.PackageName != B.PackageName ? A.PackageName.LexicalLess(B.PackageName) : A.AssetName.LexicalLess(B.AssetName);
	});

	for (FAssetData& AssetData : ArrayAssetData)
	{
		UCustomizableObject* ChildObject = nullptr;
		{
			MUTABLE_CPUPROFILER_SCOPE(LoadObject);
			
			if (bAsync)
			{
				if (AssetData.IsAssetLoaded())
				{
					ChildObject = Cast<UCustomizableObject>(UE::Mutable::Private::LoadObject(AssetData));
				}
				else
				{
					UCustomizableObjectSystem* System = UCustomizableObjectSystem::GetInstance();
					
					FSoftObjectPath SoftObjectPath = AssetData.ToSoftObjectPath();
					System->GetPrivate()->StreamableManager->RequestAsyncLoad(SoftObjectPath);
					
					bPendingLoad |= true;
				}
			}
			else
			{
				ChildObject = Cast<UCustomizableObject>(UE::Mutable::Private::LoadObject(AssetData));
			}
		}
		
		if (!ChildObject)
		{
			continue;
		}

		if (ChildObject != Object && !ChildObject->HasAnyFlags(RF_Transient))
		{
			if (UCustomizableObjectNodeObject* ChildRoot = GetRootNode(ChildObject))
			{
				if (ChildRoot->ParentObject == Object)
				{
					Mapping.Add(ChildRoot->ParentObjectGroupId, ChildRoot);
				}
			}
		}

		GetNodeGroupObjectNodeMappingImmersive(ChildObject, AssetRegistry, Visited, Mapping, bAsync, bPendingLoad);
	}
}


TMultiMap<FGuid, UCustomizableObjectNodeObject*> GetNodeGroupObjectNodeMapping(UCustomizableObject* Object)
{
	MUTABLE_CPUPROFILER_SCOPE(GetNodeGroupObjectNodeMapping);

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

	TSet<UCustomizableObject*> Visited;
	TMultiMap<FGuid, UCustomizableObjectNodeObject*> Mapping;

	if (Object && !Object->GetPrivate()->IsCookedForEditor()) // TODO: Review if IsCookedForEditor is needed
	{
		bool bPendingLoad = false;
		GetNodeGroupObjectNodeMappingImmersive(Object, AssetRegistry, Visited, Mapping, false, bPendingLoad);
	}

	return Mapping;
}


void GraphTraversal::GetAllObjectsInGraph(UCustomizableObject* Object, TSet<UCustomizableObject*>& OutObjects)
{
	if (!Object || Object->GetPrivate()->IsCookedForEditor()) // TODO: Review if IsCookedForEditor is needed
	{
		return;
	}

	// Search the root of the CO's graph
	UCustomizableObject* RootObject = GraphTraversal::GetRootObject(Object);
	TMultiMap<FGuid, UCustomizableObjectNodeObject*> DummyMap;

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	
	bool bPendingLoad = false;
	GetNodeGroupObjectNodeMappingImmersive(RootObject, AssetRegistry, OutObjects, DummyMap, false, bPendingLoad);
}


bool GraphTraversal::GetAllObjectsInGraphIncremental(UCustomizableObject* Object, TSet<UCustomizableObject*>& OutObjects)
{
	if (!Object || Object->GetPrivate()->IsCookedForEditor()) // TODO: Review if IsCookedForEditor is needed
	{
		return true;
	}

	// Search the root of the CO's graph
	UCustomizableObject* RootObject = GraphTraversal::GetRootObject(Object);
	TMultiMap<FGuid, UCustomizableObjectNodeObject*> DummyMap;

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

	bool bPendingLoad = false;
	GetNodeGroupObjectNodeMappingImmersive(RootObject, AssetRegistry, OutObjects, DummyMap, true, bPendingLoad);
	
	return bPendingLoad;
}


namespace GraphTraversal
{
	bool IsRootObject(const UCustomizableObject& Object)
	{
		if (Object.GetPrivate()->IsCookedForEditor()) // TODO: Review if IsCookedForEditor is needed
		{
			return true;
		}

		const TObjectPtr<UEdGraph> Source = Object.GetPrivate()->GetSource();
		if (!Source || !Source->Nodes.Num())
		{
			// Conservative approach.
			return true;
		}

		TArray<UCustomizableObjectNodeObject*> ObjectNodes;
		Source->GetNodesOfClass<UCustomizableObjectNodeObject>(ObjectNodes);

		// Look for the base object node
		const UCustomizableObjectNodeObject* Root = nullptr;
		for (TArray<UCustomizableObjectNodeObject*>::TIterator It(ObjectNodes); It; ++It)
		{
			if ((*It)->bIsBase)
			{
				Root = *It;
			}
		}

		return Root && !Root->ParentObject;
	}
}


void NodePinConnectionListChanged(const TArray<UEdGraphPin*>& Pins)
{
	TMap<UEdGraphNode*, TSet<UEdGraphPin*>> SortedPins;
	for (UEdGraphPin* Pin : Pins) 
	{
		if (UEdGraphNode* Node = Pin->GetOwningNodeUnchecked())
		{
			SortedPins.FindOrAdd(Node).Add(Pin);
		}
	}

	for (TTuple<UEdGraphNode*, TSet<UEdGraphPin*>> Pair : SortedPins)
	{
		for (UEdGraphPin* ConnectedPin : Pair.Value)
		{
			Pair.Key->PinConnectionListChanged(ConnectedPin);
		}
		
		Pair.Key->NodeConnectionListChanged();
	}
}


