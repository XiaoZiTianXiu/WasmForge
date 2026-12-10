// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenerateMutableSourceBool.h"

#include "GenerateMutableSource.h"
#include "GenerateMutableSourceImageObject.h"
#include "GenerateMutableSourceMacro.h"
#include "GenerateMutableSourceMaterialObject.h"
#include "GenerateMutableSourceSkeletalMeshObject.h"
#include "EdGraph/EdGraphPin.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/Nodes/CONodeBoolConstant.h"
#include "MuCOE/Nodes/CONodeBoolParameter.h"
#include "MuCOE/Nodes/CONodeBoolLogicOp.h"
#include "MuCOE/Nodes/CONodeBoolPerPlatform.h"
#include "MuCOE/Nodes/CONodeBoolNot.h"
#include "MuCOE/Nodes/CONodeBoolIsNull.h"
#include "MuT/NodeImageObject.h"
#include "MuT/NodeSkeletalMeshObjectCast.h"
#include "MuR/Ptr.h"
#include "MuT/NodeBool.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> GenerateMutableSourceBoolConstant(const UCONodeBoolConstant& Node, const FMutableGraphGenerationContext& GenerationContext)
{
	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBoolConstant> Constant = new UE::Mutable::Private::NodeBoolConstant();
	Constant->Value = Node.Value;
	
	return Constant;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> GenerateMutableSourceBoolParameter(const UCONodeBoolParameter& Node, FMutableGraphGenerationContext& GenerationContext)
{
	const FGeneratedParameterKey Key = { Node.NodeGuid, Node.GetParameterName(&GenerationContext.MacroNodesStack) };
	if (const UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBoolParameter>* GeneratedBoolParameter = GenerationContext.GeneratedBoolParameters.Find(Key))
	{
		return GeneratedBoolParameter->get();
	}

	const FString ParameterName = Node.GetParameterName(&GenerationContext.MacroNodesStack);

	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBoolParameter> Parameter = new UE::Mutable::Private::NodeBoolParameter();
	Parameter->DefaultValue = Node.DefaultValue;
	Parameter->Name = ParameterName;
	Parameter->UID = GenerationContext.GetNodeIdUnique(&Node).ToString();
	
	GenerationContext.ParameterUIDataMap.Add(ParameterName, FMutableParameterData(
		Node.ParamUIMetadata));
	
	GenerationContext.GeneratedBoolParameters.Add(Key, Parameter);
	
	return Parameter;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> GenerateMutableSourceBoolNot(const UCONodeBoolNot& Node, FMutableGraphGenerationContext& GenerationContext)
{
	const UEdGraphPin* InputPin = Node.InputBoolPinReference.Get();
	check(InputPin);
	
	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBoolNot> NotNode = new UE::Mutable::Private::NodeBoolNot();
	if (const UEdGraphPin* ConnectedPin = FollowInputPin(*InputPin))
	{
		NotNode->Source = GenerateMutableSourceBool(ConnectedPin, GenerationContext);
	}
	
	return NotNode;
}


template <
	typename BoolComparisonNodeType
UE_REQUIRES(
		std::is_base_of_v<UE::Mutable::Private::NodeBool, BoolComparisonNodeType> &&												// must be a bool node
		std::is_same_v<decltype(BoolComparisonNodeType::A), UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool>> &&			// must expose a 'Ptr<NodeBool> A' member
		std::is_same_v<decltype(BoolComparisonNodeType::B), UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool>>				// must expose a 'Ptr<NodeBool> B' member
	)
>
UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> GenerateMutableSourceBoolComparisonNodeTree(const TArray<UEdGraphPin*>& ConnectedOutputPins, FMutableGraphGenerationContext& GenerationContext)
{
	UE::Mutable::Private::Ptr<BoolComparisonNodeType> ToPopulateNode = new BoolComparisonNodeType();

	UE::Mutable::Private::Ptr<BoolComparisonNodeType> Result = ToPopulateNode;
	
	// Generated tree structure if 3 connected output pins are found where A, B and C are the resulting nodes of the evaluation of those pins
	//			AND 
	//		A		AND
	//			B		C
	// Leaf B will always be the one that gets expanded in the form of a tree
	
	// Iterate over the connected output pins to form the tree of AND/OR operations
	for (const UEdGraphPin* ConnectedOutputPin : ConnectedOutputPins)
	{
		check(ConnectedOutputPin);
		check(ConnectedOutputPin->Direction == EEdGraphPinDirection::EGPD_Output);
		
		if (!ToPopulateNode->A)
		{
			ToPopulateNode->A = GenerateMutableSourceBool(ConnectedOutputPin, GenerationContext);
			continue;
		}

		if (!ToPopulateNode->B)
		{
			ToPopulateNode->B = GenerateMutableSourceBool(ConnectedOutputPin, GenerationContext);
			continue;
		}

		// A and B are set, it is time to replace B with the new entry using Op(B, C)
		check(ToPopulateNode->A && ToPopulateNode->B);

		// Both inputs are set, it is time to add a new node to replace B so B turns to be Op(B, C) where C is the new input to be processed
		UE::Mutable::Private::Ptr<BoolComparisonNodeType> ReplacementNode = new BoolComparisonNodeType();
		ReplacementNode->A = ToPopulateNode->B;												// the A will be the current B option already set
		ReplacementNode->B = GenerateMutableSourceBool(ConnectedOutputPin, GenerationContext);	// the B will be the new (C)

		// Now replace from the original node the B option as now the ReplacementNode will take care of that side of the operation
		ToPopulateNode->B = ReplacementNode;

		// Set the current node so is the next to be populated when processing D
		ToPopulateNode = ReplacementNode;
	}
	
	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> GenerateMutableSourceBoolLogicOp(const UCONodeBoolLogicOp& Node, FMutableGraphGenerationContext& GenerationContext)
{
	// Cache the connected pins to the node input bool pins
	TArray<UEdGraphPin*> ConnectedOutputPins;
	for (FEdGraphPinReference InputBoolPin : Node.InputBoolPinReferences)
	{
		const UEdGraphPin* InputBoolPinPointer = InputBoolPin.Get();
		check(InputBoolPinPointer);

		if (UEdGraphPin* ConnectedPin = FollowInputPin(*InputBoolPinPointer))
		{
			ConnectedOutputPins.Add(ConnectedPin);
		}
	}
	
	if (ConnectedOutputPins.Num() < 2)
	{
		GenerationContext.Log(LOCTEXT("NodeBoolLogicOp_InsufficientAmountOfConnections", "The node needs to have at least two connected nodes to function."), &Node, EMessageSeverity::Error);
		return nullptr;
	}

	// Each logic operation compiles to a different Mutable node type
	switch (Node.Operation)
	{
		case EBoolLogicOperation::And:
			return GenerateMutableSourceBoolComparisonNodeTree<UE::Mutable::Private::NodeBoolAnd>(ConnectedOutputPins, GenerationContext);

		case EBoolLogicOperation::Or:
			return GenerateMutableSourceBoolComparisonNodeTree<UE::Mutable::Private::NodeBoolOr>(ConnectedOutputPins, GenerationContext);

		default:
			unimplemented();		// There is not a defined way of generating this logic operation.
			return nullptr;
	}
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> GenerateMutableSourceBoolIsNull(const UCONodeBoolIsNull& Node, FMutableGraphGenerationContext& GenerationContext)
{
	const UEdGraphPin* ResourcePinPointer = Node.ResourcePin.Get();
	check(ResourcePinPointer);

	// Without a connection this node has no use
	const UEdGraphPin* LinkedNodePin = FollowInputPin(*ResourcePinPointer);
	if (!LinkedNodePin)
	{
		return nullptr;
	}

	// Any node with an object output, also through macros
	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> Result;
	const FName PinCategory = LinkedNodePin->PinType.PinCategory;
	if (PinCategory == UEdGraphSchema_CustomizableObject::PC_SkeletalMesh_Object)
	{
		const FSourceSkeletalMeshObjectOptions MeshGenerationOptions;
		if (const UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeSkeletalMeshObject> Object = UE::Mutable::Private::GenerateMutableSourceSkeletalMeshObject(LinkedNodePin, GenerationContext, MeshGenerationOptions))
		{
			UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBoolIsSkeletalMeshObjectNull> IsNull = new UE::Mutable::Private::NodeBoolIsSkeletalMeshObjectNull();
			IsNull->Object = Object;
			Result = IsNull;
		}
	}
	else if (PinCategory == UEdGraphSchema_CustomizableObject::PC_Texture_Object)
	{
		if (const UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeImageObject> Object = UE::Mutable::Private::GenerateMutableSourceImageObject(LinkedNodePin, GenerationContext))
		{
			UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBoolIsImageObjectNull> IsNull = new UE::Mutable::Private::NodeBoolIsImageObjectNull();
			IsNull->Object = Object;
			Result = IsNull;
		}
	}
	else if (PinCategory == UEdGraphSchema_CustomizableObject::PC_Material_Object)
	{
		if (const UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMaterialObject> Object = UE::Mutable::Private::GenerateMutableSourceMaterialObject(LinkedNodePin, GenerationContext))
		{
			UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBoolIsMaterialObjectNull> IsNull = new UE::Mutable::Private::NodeBoolIsMaterialObjectNull();
			IsNull->Object = Object;
			Result = IsNull;
		}
	}

	if (!Result)
	{
		GenerationContext.Log(LOCTEXT("NodeBoolIsNull_ResourceNotGenerated", "Is Null could not use the connected node: it is not a Skeletal Mesh, Texture or Material object supported here yet."), &Node, EMessageSeverity::Error);
	}

	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> GenerateMutableSourceBoolPerPlatform(const UCONodeBoolPerPlatform& Node, FMutableGraphGenerationContext& GenerationContext)
{
	const ITargetPlatform* TargetCompilationPlatform = GenerationContext.CompilationContext->Options.TargetPlatform;
	check(TargetCompilationPlatform);
	
	const FDataDrivenPlatformInfo& TargetPlatformInfo = TargetCompilationPlatform->GetPlatformInfo();
	const FName CurrentPlatformName = TargetPlatformInfo.IniPlatformName;
		
	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBoolConstant> Result = new UE::Mutable::Private::NodeBoolConstant();
	Result->Value = Node.Platforms.GetValueForPlatform(CurrentPlatformName);
	
	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> GenerateMutableSourceBool(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext)	
{
	MUTABLE_CPUPROFILER_SCOPE(GenerateMutableSourceBool);

	check(Pin)
	RETURN_ON_CYCLE(*Pin, GenerationContext)

	CheckNode(*Pin, GenerationContext);
	
	UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());
	const FGeneratedKey Key(reinterpret_cast<void*>(&GenerateMutableSourceBool), *Pin, *Node, GenerationContext);
	if (const FGeneratedData* Generated = GenerationContext.Generated.Find(Key))
	{
		return static_cast<UE::Mutable::Private::NodeBool*>(Generated->Node.get());
	}

	if (Node->IsNodeOutDatedAndNeedsRefresh())
	{
		Node->SetRefreshNodeWarning();
	}

	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeBool> Result;
	bool bCacheNode = true;
	
	if (const UCONodeBoolParameter* BoolParameter = Cast<UCONodeBoolParameter>(Node))
	{
		Result = GenerateMutableSourceBoolParameter(*BoolParameter, GenerationContext);
	}
	else if (const UCONodeBoolConstant* BoolConstant = Cast<UCONodeBoolConstant>(Node))
	{
		Result = GenerateMutableSourceBoolConstant(*BoolConstant, GenerationContext);
	}
	else if (const UCONodeBoolLogicOp* BoolLogicOp = Cast<UCONodeBoolLogicOp>(Node))
	{
		Result = GenerateMutableSourceBoolLogicOp(*BoolLogicOp, GenerationContext);
	}
	else if (const UCONodeBoolNot* BoolNotNode = Cast<UCONodeBoolNot>(Node))
	{
		Result = GenerateMutableSourceBoolNot(*BoolNotNode, GenerationContext);
	}
	else if (const UCONodeBoolIsNull* BoolIsNullNode = Cast<UCONodeBoolIsNull>(Node))
	{
		Result = GenerateMutableSourceBoolIsNull(*BoolIsNullNode, GenerationContext);
	}
	else if (const UCONodeBoolPerPlatform* BoolPerPlatformNode = Cast<UCONodeBoolPerPlatform>(Node))
	{
		Result = GenerateMutableSourceBoolPerPlatform(*BoolPerPlatformNode, GenerationContext);
	}
	else if (Cast<UCustomizableObjectNodeMacroInstance>(Node))
	{
		bCacheNode = false;
			
		Result = GenerateMutableSourceMacro<UE::Mutable::Private::NodeBool>(*Pin, GenerationContext, GenerateMutableSourceBool);
	}
	else if (Cast<UCustomizableObjectNodeTunnel>(Node))
	{
		bCacheNode = false;
			
		Result = GenerateMutableSourceMacro<UE::Mutable::Private::NodeBool>(*Pin, GenerationContext, GenerateMutableSourceBool);
	}
	else
	{
		GenerationContext.Log(LOCTEXT("UnimplementedNode", "Node type not implemented yet."), Node);
	}

	if (bCacheNode)
	{
		FGeneratedData CacheData = FGeneratedData(Node, Result);
		GenerationContext.Generated.Add(Key, CacheData);
		GenerationContext.GeneratedNodes.Add(Node);
	}


	if (Result)
	{
		Result->SetMessageContext(Node);
	}

	return Result;
}


#undef LOCTEXT_NAMESPACE

