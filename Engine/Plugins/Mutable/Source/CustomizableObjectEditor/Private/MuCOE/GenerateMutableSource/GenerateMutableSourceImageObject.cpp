// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenerateMutableSourceImageObject.h"

#include "Engine/Texture.h"
#include "GenerateMutableSource.h"
#include "GenerateMutableSourceBool.h"
#include "GenerateMutableSourceFloat.h"
#include "GenerateMutableSourceImage.h"
#include "GenerateMutableSourceMacro.h"
#include "MuCOE/CustomizableObjectCompiler.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/Nodes/CONodeConditional.h"
#include "MuCOE/Nodes/CONodeSwitch.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMacroInstance.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTexture.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTextureParameter.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTunnel.h"
#include "MuR/MutableTrace.h"
#include "MuT/NodeImageObjectConditional.h"
#include "MuT/NodeImageObjectReference.h"
#include "MuT/NodeImageObjectSwitch.h"
#include "MuT/NodeScalarEnumParameter.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


namespace UE::Mutable::Private
{
	/** The option connected to Pin, if any. A connected option that generates nothing is an error: it would be taken as a null texture. */
	Ptr<NodeImageObject> GenerateMutableSourceImageObjectOption(const UEdGraphPin& Pin, const UCustomizableObjectNode& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		const UEdGraphPin* ConnectedPin = FollowInputPin(Pin);
		if (!ConnectedPin)
		{
			return nullptr;
		}

		Ptr<NodeImageObject> Option = GenerateMutableSourceImageObject(ConnectedPin, GenerationContext);
		if (!Option)
		{
			const FText Message = FText::Format(LOCTEXT("TextureObjectOptionNotSupported", "The Texture Object connected to option {0} is not supported here yet."), Pin.GetDisplayName());
			GenerationContext.Log(Message, &Node, EMessageSeverity::Error);
		}

		return Option;
	}


	Ptr<NodeImageObjectSwitch> GenerateMutableSourceImageObjectSwitch(UCONodeSwitch& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		Ptr<NodeImageObjectSwitch> Result = new NodeImageObjectSwitch();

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
			Result->Options[OptionIndex] = GenerateMutableSourceImageObjectOption(*SwitchPin, Node, GenerationContext);
		}

		return Result;
	}


	Ptr<NodeImageObjectConditional> GenerateMutableSourceImageObjectConditional(const UCONodeConditional& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		Ptr<NodeImageObjectConditional> Result = new NodeImageObjectConditional();

		const UEdGraphPin* ConditionPin = Node.ConditionPinReference.Get();
		check(ConditionPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*ConditionPin))
		{
			Result->Condition = GenerateMutableSourceBool(ConnectedPin, GenerationContext);
		}
		else
		{
			const FText Message = LOCTEXT("TextureObjectConditional_MissingCondition", "Unable to generate Texture Object conditional node. Required Conditional connection not found.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Error);
		}

		const UEdGraphPin* TruePin = Node.TrueOptionPinReference.Get();
		check(TruePin);
		Result->True = GenerateMutableSourceImageObjectOption(*TruePin, Node, GenerationContext);

		const UEdGraphPin* FalsePin = Node.FalseOptionPinReference.Get();
		check(FalsePin);
		Result->False = GenerateMutableSourceImageObjectOption(*FalsePin, Node, GenerationContext);

		return Result;
	}


	Ptr<NodeImageObject> GenerateMutableSourceImageObject(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext)
	{
		MUTABLE_CPUPROFILER_SCOPE(GenerateMutableSourceImageObject);

		check(Pin)
		RETURN_ON_CYCLE(*Pin, GenerationContext)

		CheckNode(*Pin, GenerationContext);

		UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());

		const FGeneratedKey Key(reinterpret_cast<void*>(&GenerateMutableSourceImageObject), *Pin, *Node, GenerationContext);
		if (const FGeneratedData* Generated = GenerationContext.Generated.Find(Key))
		{
			return static_cast<NodeImageObject*>(Generated->Node.get());
		}

		bool bCacheNode = true;
		Ptr<NodeImageObject> Result;

		if (Cast<UCustomizableObjectNodeTextureParameter>(Node))
		{
			Result = GenerateMutableSourceImageParameter(Pin, GenerationContext);
		}
		else if (const UCustomizableObjectNodeTexture* TextureNode = Cast<UCustomizableObjectNodeTexture>(Node))
		{
			Ptr<NodeImageObjectReference> Reference = new NodeImageObjectReference();

			if (UTexture* Texture = TextureNode->Texture)
			{
				constexpr bool bDuplicate = false;
				Reference->ObjectId = GenerationContext.CompilationContext->PassthroughObjectFactory.Add(*Texture, bDuplicate);
			}

			Result = Reference;
		}
		else if (UCONodeSwitch* SwitchNode = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_Texture_Object))
		{
			Result = GenerateMutableSourceImageObjectSwitch(*SwitchNode, GenerationContext);
		}
		else if (const UCONodeConditional* ConditionalNode = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_Texture_Object))
		{
			Result = GenerateMutableSourceImageObjectConditional(*ConditionalNode, GenerationContext);
		}
		else if (Cast<UCustomizableObjectNodeMacroInstance>(Node) || Cast<UCustomizableObjectNodeTunnel>(Node))
		{
			bCacheNode = false;

			Result = GenerateMutableSourceMacro<NodeImageObject>(*Pin, GenerationContext, GenerateMutableSourceImageObject);

			// A macro path that reaches no node (e.g. an unconnected macro input) is an empty object, like a Texture node
			// without a texture
			if (!Result)
			{
				TArray<const UCustomizableObjectNodeMacroInstance*> MacroContext = GenerationContext.MacroNodesStack;
				if (!GraphTraversal::FindIOPinSourceThroughMacroContext(*Pin, &MacroContext))
				{
					Result = new NodeImageObjectReference();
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
