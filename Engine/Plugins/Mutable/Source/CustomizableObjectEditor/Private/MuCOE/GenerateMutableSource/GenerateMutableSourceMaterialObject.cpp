// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenerateMutableSourceMaterialObject.h"

#include "GenerateMutableSource.h"
#include "GenerateMutableSourceBool.h"
#include "GenerateMutableSourceFloat.h"
#include "GenerateMutableSourceMacro.h"
#include "Materials/MaterialInterface.h"
#include "MuCO/LoadUtils.h"
#include "MuCOE/CustomizableObjectCompiler.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/Nodes/CONodeConditional.h"
#include "MuCOE/Nodes/CONodeMaterialConstant.h"
#include "MuCOE/Nodes/CONodeSwitch.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMacroInstance.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMaterialParameter.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTunnel.h"
#include "MuR/MutableTrace.h"
#include "MuT/NodeMaterialObjectConditional.h"
#include "MuT/NodeMaterialObjectReference.h"
#include "MuT/NodeMaterialObjectSwitch.h"
#include "MuT/NodeScalarEnumParameter.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


namespace UE::Mutable::Private
{
	Ptr<NodeMaterialObjectParameter> GenerateMutableSourceMaterialObjectParameter(const UCustomizableObjectNodeMaterialParameter& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		const FString ParameterName = Node.GetParameterName(&GenerationContext.MacroNodesStack);

		const FGeneratedParameterKey Key = { Node.NodeGuid, ParameterName };
		if (const Ptr<NodeMaterialObjectParameter>* Generated = GenerationContext.GeneratedMaterialParameters.Find(Key))
		{
			return *Generated;
		}

		Ptr<NodeMaterialObjectParameter> Result = new NodeMaterialObjectParameter();
		Result->Name = ParameterName;
		Result->UID = GenerationContext.GetNodeIdUnique(&Node).ToString();
		Result->SetMessageContext(&Node);

		GenerationContext.MaterialParameterDefaultValues.Add(ParameterName, LoadObject(Node.DefaultValue));
		GenerationContext.ParameterUIDataMap.Add(ParameterName, FMutableParameterData(
			Node.ParamUIMetadata));

		GenerationContext.GeneratedMaterialParameters.Add(Key, Result);

		return Result;
	}


	Ptr<NodeMaterialObject> GenerateMutableSourceMaterialObjectReference(const UCONodeMaterialConstant& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		Ptr<NodeMaterialObjectReference> Result = new NodeMaterialObjectReference();

		if (UMaterialInterface* Material = GenerationContext.LoadObject(Node.Material))
		{
			constexpr bool bDuplicate = false;
			Result->ObjectId = GenerationContext.CompilationContext->PassthroughObjectFactory.Add(*Material, bDuplicate);
		}

		return Result;
	}


	/** The option connected to Pin, if any. A connected option that generates nothing is an error: it would be taken as a null material. */
	Ptr<NodeMaterialObject> GenerateMutableSourceMaterialObjectOption(const UEdGraphPin& Pin, const UCustomizableObjectNode& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		const UEdGraphPin* ConnectedPin = FollowInputPin(Pin);
		if (!ConnectedPin)
		{
			return nullptr;
		}

		Ptr<NodeMaterialObject> Option = GenerateMutableSourceMaterialObject(ConnectedPin, GenerationContext);
		if (!Option)
		{
			const FText Message = FText::Format(LOCTEXT("MaterialObjectOptionNotSupported", "The Material Object connected to option {0} is not supported here yet."), Pin.GetDisplayName());
			GenerationContext.Log(Message, &Node, EMessageSeverity::Error);
		}

		return Option;
	}


	Ptr<NodeMaterialObjectSwitch> GenerateMutableSourceMaterialObjectSwitch(UCONodeSwitch& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		Ptr<NodeMaterialObjectSwitch> Result = new NodeMaterialObjectSwitch();

		const UEdGraphPin* SwitchParameter = Node.SwitchParameterPinReference.Get();
		check(SwitchParameter);
		const UEdGraphPin* EnumPin = FollowInputPin(*SwitchParameter);
		if (!EnumPin)
		{
			GenerationContext.Log(LOCTEXT("NoEnumParamInSwitch", "Switch nodes must have an enum switch parameter. Please connect an enum and refresh the switch node."), &Node);
			return Result;
		}

		const Ptr<NodeScalar> SwitchParam = GenerateMutableSourceFloat(EnumPin, GenerationContext);
		if (!SwitchParam)
		{
			const FText Message = LOCTEXT("FailedToGenerateSwitchParam", "Could not generate switch enum parameter. Please refresh the switch node and connect an enum.");
			GenerationContext.Log(Message, &Node);
			return Result;
		}

		if (SwitchParam->GetType() != NodeScalarEnumParameter::GetStaticType())
		{
			const FText Message = LOCTEXT("WrongSwitchParamType", "Switch parameter of incorrect type.");
			GenerationContext.Log(Message, &Node);
			return Result;
		}

		const NodeScalarEnumParameter* EnumParameter = static_cast<const NodeScalarEnumParameter*>(SwitchParam.get());
		if (!DoOptionsMatchEnum(Node, *EnumParameter))
		{
			const FText Message = LOCTEXT("MismatchedSwitch", "Switch enum and switch node have different options. Please refresh the switch node to make sure the outcomes are labeled properly.");
			GenerationContext.Log(Message, &Node);
			Node.SetRefreshNodeWarning();
		}

		Result->Parameter = SwitchParam;

		const int32 NumSwitchOptions = Node.SwitchPins.Num();
		Result->Options.SetNum(NumSwitchOptions);
		for (int32 OptionIndex = 0; OptionIndex < NumSwitchOptions; ++OptionIndex)
		{
			const UEdGraphPin* SwitchPin = Node.SwitchPins[OptionIndex].Get();
			check(SwitchPin);
			Result->Options[OptionIndex] = GenerateMutableSourceMaterialObjectOption(*SwitchPin, Node, GenerationContext);
		}

		return Result;
	}


	Ptr<NodeMaterialObjectConditional> GenerateMutableSourceMaterialObjectConditional(const UCONodeConditional& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		Ptr<NodeMaterialObjectConditional> Result = new NodeMaterialObjectConditional();

		const UEdGraphPin* ConditionPin = Node.ConditionPinReference.Get();
		check(ConditionPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*ConditionPin))
		{
			Result->Condition = GenerateMutableSourceBool(ConnectedPin, GenerationContext);
		}
		else
		{
			const FText Message = LOCTEXT("MaterialObjectConditional_MissingCondition", "Unable to generate Material Object conditional node. Required Conditional connection not found.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Error);
		}

		const UEdGraphPin* TruePin = Node.TrueOptionPinReference.Get();
		check(TruePin);
		Result->True = GenerateMutableSourceMaterialObjectOption(*TruePin, Node, GenerationContext);

		const UEdGraphPin* FalsePin = Node.FalseOptionPinReference.Get();
		check(FalsePin);
		Result->False = GenerateMutableSourceMaterialObjectOption(*FalsePin, Node, GenerationContext);

		return Result;
	}


	Ptr<NodeMaterialObject> GenerateMutableSourceMaterialObject(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext)
	{
		MUTABLE_CPUPROFILER_SCOPE(GenerateMutableSourceMaterialObject);

		check(Pin)
		RETURN_ON_CYCLE(*Pin, GenerationContext)

		CheckNode(*Pin, GenerationContext);

		UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());

		const FGeneratedKey Key(reinterpret_cast<void*>(&GenerateMutableSourceMaterialObject), *Pin, *Node, GenerationContext);
		if (const FGeneratedData* Generated = GenerationContext.Generated.Find(Key))
		{
			return static_cast<NodeMaterialObject*>(Generated->Node.get());
		}

		bool bCacheNode = true;
		Ptr<NodeMaterialObject> Result;

		if (const UCustomizableObjectNodeMaterialParameter* MaterialParameterNode = Cast<UCustomizableObjectNodeMaterialParameter>(Node))
		{
			Result = GenerateMutableSourceMaterialObjectParameter(*MaterialParameterNode, GenerationContext);
		}
		else if (const UCONodeMaterialConstant* MaterialConstantNode = Cast<UCONodeMaterialConstant>(Node))
		{
			Result = GenerateMutableSourceMaterialObjectReference(*MaterialConstantNode, GenerationContext);
		}
		else if (UCONodeSwitch* SwitchNode = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_Material_Object))
		{
			Result = GenerateMutableSourceMaterialObjectSwitch(*SwitchNode, GenerationContext);
		}
		else if (const UCONodeConditional* ConditionalNode = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_Material_Object))
		{
			Result = GenerateMutableSourceMaterialObjectConditional(*ConditionalNode, GenerationContext);
		}
		else if (Cast<UCustomizableObjectNodeMacroInstance>(Node) || Cast<UCustomizableObjectNodeTunnel>(Node))
		{
			bCacheNode = false;

			Result = GenerateMutableSourceMacro<NodeMaterialObject>(*Pin, GenerationContext, GenerateMutableSourceMaterialObject);

			// A macro path that reaches no node (e.g. an unconnected macro input) is an empty object, like a Material
			// constant without a material
			if (!Result)
			{
				TArray<const UCustomizableObjectNodeMacroInstance*> MacroContext = GenerationContext.MacroNodesStack;
				if (!GraphTraversal::FindIOPinSourceThroughMacroContext(*Pin, &MacroContext))
				{
					Result = new NodeMaterialObjectReference();
				}
			}
		}
		else
		{
			GenerationContext.Log(LOCTEXT("UnimplementedNode", "Node type not implemented yet."), Node);
		}

		if (Result)
		{
			Result->SetMessageContext(Node);
		}

		if (bCacheNode)
		{
			GenerationContext.Generated.Add(Key, FGeneratedData(Node, Result));
			GenerationContext.GeneratedNodes.Add(Node);
		}

		return Result;
	}
}


#undef LOCTEXT_NAMESPACE
