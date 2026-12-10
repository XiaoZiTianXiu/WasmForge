// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/GenerateMutableSource/GenerateMutableSourceAnimClass.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSource.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceBool.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceFloat.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceSkeletalMesh.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceSkeletalMeshObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/Nodes/CONodeAnimClassConstant.h"
#include "MuCOE/Nodes/CONodeAnimClassParameter.h"
#include "MuCOE/Nodes/CONodeAnimClassLink.h"
#include "MuCOE/Nodes/CONodeAnimClassVariation.h"
#include "MuCOE/Nodes/CONodeConditional.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshBreak_V2.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshObjectBreak.h"
#include "MuCOE/Nodes/CONodeSwitch.h"
#include "MuT/NodeAnimClassConstant.h"
#include "MuT/NodeAnimClassParameter.h"
#include "MuT/NodeAnimClassLink.h"
#include "MuT/NodeAnimClassSwitch.h"
#include "MuT/NodeAnimClassConditional.h"
#include "MuT/NodeAnimClassSkeletalMeshBreak.h"
#include "MuT/NodeAnimClassSkeletalMeshObjectBreak.h"
#include "MuT/NodeAnimClassVariation.h"
#include "MuT/NodeScalarEnumParameter.h"


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClassSwitch> GenerateMutableSourceAnimClassSwitch(UCONodeSwitch& Node, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	Ptr<NodeAnimClassSwitch> Result = new NodeAnimClassSwitch();

	// Check Switch Parameter arity preconditions.
	const UEdGraphPin* SwitchParameter = Node.SwitchParameterPinReference.Get();
	check(SwitchParameter);
	if (const UEdGraphPin* EnumPin = FollowInputPin(*SwitchParameter))
	{
		const Ptr<NodeScalar> SwitchParam = GenerateMutableSourceFloat(EnumPin, GenerationContext);

		// Switch Param not generated
		if (!SwitchParam)
		{
			const FText Message = LOCTEXT("FailedToGenerateSwitchParamAnimClass", "Could not generate switch enum parameter. Please refresh the switch node and connect an enum.");
			GenerationContext.Log(Message, &Node);

			return Result;
		}

		if (SwitchParam->GetType() != NodeScalarEnumParameter::GetStaticType())
		{
			const FText Message = LOCTEXT("WrongSwitchParamTypeAnimClass", "Switch parameter of incorrect type.");
			GenerationContext.Log(Message, &Node);

			return Result;
		}

		{
			const NodeScalarEnumParameter* EnumParameter = static_cast<const NodeScalarEnumParameter*>(SwitchParam.get());
			if (!DoOptionsMatchEnum(Node, *EnumParameter))
			{
				const FText Message = LOCTEXT("MismatchedSwitchAnimClass", "Switch enum and switch node have different options. Please refresh the switch node to make sure the outcomes are labeled properly.");
				GenerationContext.Log(Message, &Node);
				Node.SetRefreshNodeWarning();
			}
		}

		const int32 NumSwitchOptions = Node.SwitchPins.Num();

		Result->Parameter = SwitchParam;
		Result->Options.SetNum(NumSwitchOptions);

		for (int32 SelectorIndex = 0; SelectorIndex < NumSwitchOptions; ++SelectorIndex)
		{
			const UEdGraphPin* SwitchPin = Node.SwitchPins[SelectorIndex].Get();
			check(SwitchPin);
			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*SwitchPin))
			{
				Result->Options[SelectorIndex] = GenerateMutableSourceAnimClass(ConnectedPin, GenerationContext);
			}
		}

		return Result;
	}
	else
	{
		GenerationContext.Log(LOCTEXT("NoEnumParamInSwitchAnimClass", "Switch nodes must have an enum switch parameter. Please connect an enum and refresh the switch node."), &Node);
		return Result;
	}
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClassConditional> GenerateMutableSourceAnimClassConditional(const UCONodeConditional& Node, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	Ptr<NodeAnimClassConditional> Result = new NodeAnimClassConditional();

	// Condition
	{
		const UEdGraphPin* ConditionInputPin = Node.ConditionPinReference.Get();
		check(ConditionInputPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*ConditionInputPin))
		{
			Result->Condition = GenerateMutableSourceBool(ConnectedPin, GenerationContext);
		}
		else
		{
			const FText Message = LOCTEXT("AnimClassConditional_MissingCondition", "Unable to generate Anim Class conditional node. Required Conditional connection not found.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Error);
		}
	}

	// True option
	{
		const UEdGraphPin* TrueOptionPin = Node.TrueOptionPinReference.Get();
		check(TrueOptionPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TrueOptionPin))
		{
			Result->True = GenerateMutableSourceAnimClass(ConnectedPin, GenerationContext);
		}
	}

	// False option
	{
		const UEdGraphPin* FalseOptionPin = Node.FalseOptionPinReference.Get();
		check(FalseOptionPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*FalseOptionPin))
		{
			Result->False = GenerateMutableSourceAnimClass(ConnectedPin, GenerationContext);
		}
	}

	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClassVariation> GenerateMutableSourceAnimClassVariation(const UCONodeAnimClassVariation& Node, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	Ptr<NodeAnimClassVariation> Result = new NodeAnimClassVariation();

	const UEdGraphPin* DefaultPin = Node.DefaultPin();
	check(DefaultPin);
	if (const UEdGraphPin* ConnectedPin = FollowInputPin(*DefaultPin))
	{
		if (Ptr<NodeAnimClass> ChildNode = GenerateMutableSourceAnimClass(ConnectedPin, GenerationContext))
		{
			Result->DefaultAnimClass = ChildNode;
		}
		else
		{
			GenerationContext.Log(LOCTEXT("AnimClassVariationDefaultFailed", "Anim class generation failed."), &Node);
		}
	}

	const int32 NumVariations = Node.GetNumVariations();

	Result->Variations.SetNum(NumVariations);

	for (int32 VariationIndex = 0; VariationIndex < NumVariations; ++VariationIndex)
	{
		const UEdGraphPin* VariationPin = Node.VariationPin(VariationIndex);
		if (!VariationPin)
		{
			continue;
		}

		const FString VariationTag = Node.GetVariationTag(VariationIndex, &GenerationContext.MacroNodesStack);
		Result->Variations[VariationIndex].Tag = StringCast<ANSICHAR>(*VariationTag).Get();

		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*VariationPin))
		{
			Result->Variations[VariationIndex].AnimClass = GenerateMutableSourceAnimClass(ConnectedPin, GenerationContext);
		}
	}

	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClassConstant> GenerateMutableSourceAnimClassConstant(const UCONodeAnimClassConstant& Node, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	UClass* AnimClass = GenerationContext.LoadClass(Node.AnimClass);
	if (!AnimClass)
	{
		GenerationContext.Log(LOCTEXT("AnimClassConstantNotFound", "Could not find the Anim Class of the node."), &Node);
		return nullptr;
	}

	Ptr<NodeAnimClassConstant> Result = new NodeAnimClassConstant();
	Result->AnimClassId = GenerationContext.CompilationContext->PassthroughObjectFactory.Add(*AnimClass, false);

	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClassParameter> GenerateMutableSourceAnimClassParameter(const UCONodeAnimClassParameter& Node, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	const FString ParameterName = Node.GetParameterName(&GenerationContext.MacroNodesStack);
	const FGeneratedParameterKey Key = { Node.NodeGuid, ParameterName };

	if (const Ptr<NodeAnimClassParameter>* GeneratedAnimClassParameter = GenerationContext.GeneratedAnimClassParameters.Find(Key))
	{
		return GeneratedAnimClassParameter->get();
	}

	Ptr<NodeAnimClassParameter> Result = new NodeAnimClassParameter();
	Result->Name = ParameterName;
	Result->UID = GenerationContext.GetNodeIdUnique(&Node).ToString();

	GenerationContext.AnimClassParameterDefaultValues.Add(ParameterName, Node.DefaultValue);

	GenerationContext.ParameterUIDataMap.Add(ParameterName, FMutableParameterData(
		Node.ParamUIMetadata));

	GenerationContext.GeneratedAnimClassParameters.Add(Key, Result);

	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClassLink> GenerateMutableSourceAnimClassLink(const UCONodeAnimClassLink& Node, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	Ptr<NodeAnimClassLink> Result = new NodeAnimClassLink();

	if (const UEdGraphPin* BasePin = Node.GetBasePin())
	{
		if (const UEdGraphPin* ConnectedBasePin = FollowInputPin(*BasePin))
		{
			Result->Base = GenerateMutableSourceAnimClass(ConnectedBasePin, GenerationContext);
		}
	}

	for (const FEdGraphPinReference& AddedPinRef : Node.GetAddedPins())
	{
		const UEdGraphPin* AddedPin = AddedPinRef.Get();
		if (!AddedPin)
		{
			continue;
		}

		const FName Tag = Node.GetPinData<UCONodeAnimClassLinkAddedPinData>(*AddedPin).Tag;
		if (Tag.IsNone())
		{
			// Skip Added pins without a tag.
			continue;
		}

		if (const UEdGraphPin* ConnectedAddedPin = FollowInputPin(*AddedPin))
		{
			if (Ptr<NodeAnimClass> AddedNode = GenerateMutableSourceAnimClass(ConnectedAddedPin, GenerationContext))
			{
				Result->LinkedAnimClasses.Add(Tag, AddedNode);
			}
		}
	}

	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClassSkeletalMeshBreak> GenerateMutableSourceAnimClassSkeletalMeshBreak(const UCONodeSkeletalMeshBreak_V2& Node, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	const UEdGraphPin* ConnectedMeshPin = FollowInputPin(*Node.InputPassthroughMesh.Get());
	if (!ConnectedMeshPin)
	{
		GenerationContext.Log(LOCTEXT("SkeletalMeshBreakPinError", "Skeletal Mesh Break Nodes must be linked to an input Skeletal Mesh Node."), &Node);
		return nullptr;
	}

	Ptr<NodeAnimClassSkeletalMeshBreak> Result = new NodeAnimClassSkeletalMeshBreak();

	FSourceSkeletalMeshOptions Options;
	Options.NumLODs = 0; // Mesh-level data, no LODs required.
	Result->SkeletalMesh = GenerateMutableSourceSkeletalMesh(ConnectedMeshPin, GenerationContext, Options);

	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClassSkeletalMeshObjectBreak> GenerateMutableSourceAnimClassSkeletalMeshObjectBreak(const UCONodeSkeletalMeshObjectBreak& Node, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	const UEdGraphPin* ConnectedMeshPin = FollowInputPin(*Node.InputPassthroughMesh.Get());
	if (!ConnectedMeshPin)
	{
		GenerationContext.Log(LOCTEXT("SkeletalMeshObjectBreakPinError", "Skeletal Mesh Object Break Nodes must be linked to an input Skeletal Mesh Object Node."), &Node);
		return nullptr;
	}

	Ptr<NodeAnimClassSkeletalMeshObjectBreak> Result = new NodeAnimClassSkeletalMeshObjectBreak();
	Result->SkeletalMeshObject = GenerateMutableSourceSkeletalMeshObject(ConnectedMeshPin, GenerationContext, {});

	return Result;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClass> GenerateMutableSourceAnimClass(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext)
{
	check(Pin);
	RETURN_ON_CYCLE(*Pin, GenerationContext)

	CheckNode(*Pin, GenerationContext);

	UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());

	const FGeneratedKey Key(reinterpret_cast<void*>(&GenerateMutableSourceAnimClass), *Pin, *Node, GenerationContext);
	if (const FGeneratedData* Generated = GenerationContext.Generated.Find(Key))
	{
		return static_cast<UE::Mutable::Private::NodeAnimClass*>(Generated->Node.get());
	}

	if (Node->IsNodeOutDatedAndNeedsRefresh())
	{
		Node->SetRefreshNodeWarning();
	}

	bool bCacheNode = true;

	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeAnimClass> Result;

	if (const UCONodeAnimClassConstant* TypedNodeConstant = Cast<UCONodeAnimClassConstant>(Node))
	{
		Result = GenerateMutableSourceAnimClassConstant(*TypedNodeConstant, GenerationContext);
	}

	else if (const UCONodeAnimClassParameter* TypedNodeParam = Cast<UCONodeAnimClassParameter>(Node))
	{
		Result = GenerateMutableSourceAnimClassParameter(*TypedNodeParam, GenerationContext);
	}

	else if (const UCONodeAnimClassLink* TypedNodeLink = Cast<UCONodeAnimClassLink>(Node))
	{
		Result = GenerateMutableSourceAnimClassLink(*TypedNodeLink, GenerationContext);
	}

	else if (UCONodeSwitch* AnimClassSwitchNode = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_AnimClass))
	{
		Result = GenerateMutableSourceAnimClassSwitch(*AnimClassSwitchNode, GenerationContext);
	}

	else if (const UCONodeConditional* AnimClassConditionalNode = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_AnimClass))
	{
		Result = GenerateMutableSourceAnimClassConditional(*AnimClassConditionalNode, GenerationContext);
	}

	else if (const UCONodeAnimClassVariation* TypedNodeVar = Cast<UCONodeAnimClassVariation>(Node))
	{
		Result = GenerateMutableSourceAnimClassVariation(*TypedNodeVar, GenerationContext);
	}

	else if (const UCONodeSkeletalMeshBreak_V2* TypedSkeletalMeshBreakNode = Cast<UCONodeSkeletalMeshBreak_V2>(Node))
	{
		Result = GenerateMutableSourceAnimClassSkeletalMeshBreak(*TypedSkeletalMeshBreakNode, GenerationContext);
	}

	else if (const UCONodeSkeletalMeshObjectBreak* TypedSkeletalMeshObjectBreakNode = Cast<UCONodeSkeletalMeshObjectBreak>(Node))
	{
		Result = GenerateMutableSourceAnimClassSkeletalMeshObjectBreak(*TypedSkeletalMeshObjectBreakNode, GenerationContext);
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
