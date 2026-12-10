// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenerateMutableSourceTransform.h"


#include "GenerateMutableSourceBool.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSource.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceFloat.h"
#include "MuCOE/Nodes/CONodeConditional.h"
#include "MuCOE/Nodes/CONodeSwitch.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTransformConstant.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTransformParameter.h"
#include "MuT/NodeMatrixConstant.h"
#include "MuT/NodeMatrixParameter.h"
#include "MuT/NodeMatrixConditional.h"
#include "MuT/NodeMatrixSwitch.h"
#include "MuT/NodeScalarEnumParameter.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMatrix> GenerateMutableSourceTransform(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext)
{
	check(Pin);

	RETURN_ON_CYCLE(*Pin, GenerationContext)

	CheckNode(*Pin, GenerationContext);

	UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());
	const FGeneratedKey Key(reinterpret_cast<void*>(&GenerateMutableSourceTransform), *Pin, *Node, GenerationContext);
	if (const FGeneratedData* Generated = GenerationContext.Generated.Find(Key))
	{
		return static_cast<UE::Mutable::Private::NodeMatrix*>(Generated->Node.get());
	}

	if (Node->IsNodeOutDatedAndNeedsRefresh())
	{
		Node->SetRefreshNodeWarning();
	}

	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMatrix> Result;
	if (const UCustomizableObjectNodeTransformConstant* TypedNodeTransformConstant = Cast<UCustomizableObjectNodeTransformConstant>(Node))
	{
		UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMatrixConstant> MatrixNode = new UE::Mutable::Private::NodeMatrixConstant{};
		Result = MatrixNode;
		MatrixNode->Value = FMatrix44f(TypedNodeTransformConstant->Value.ToMatrixWithScale());
	}
	else if (const UCustomizableObjectNodeTransformParameter* TypedNodeTransformParameter = Cast<UCustomizableObjectNodeTransformParameter>(Node))
	{
		UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMatrixParameter> MatrixNode = new UE::Mutable::Private::NodeMatrixParameter();
		Result = MatrixNode;
		
		MatrixNode->Name = TypedNodeTransformParameter->GetParameterName(&GenerationContext.MacroNodesStack);
		MatrixNode->Uid = GenerationContext.GetNodeIdUnique(Node).ToString();
		MatrixNode->DefaultValue = FMatrix44f(TypedNodeTransformParameter->DefaultValue.ToMatrixWithScale());

		GenerationContext.ParameterUIDataMap.Add(TypedNodeTransformParameter->GetParameterName(&GenerationContext.MacroNodesStack), FMutableParameterData(
			TypedNodeTransformParameter->ParamUIMetadata));
	}
	else if (const UCONodeSwitch* TypedNodeSwitch = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_Transform))
	{
		// Using a lambda so control flow is easier to manage.
		Result = [Node, TypedNodeSwitch, &GenerationContext]() -> UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMatrixSwitch>
		{
			if (const int32 NumParameters = FollowInputPinArray(*TypedNodeSwitch->SwitchParameterPinReference.Get()).Num();
				NumParameters != 1)
			{
				const FText Message = NumParameters
					? LOCTEXT("InvalidEnumInSwitch", "Switch nodes must have a single enum with all the options inside. Please remove all the enums but one and refresh the switch node.")
					: LOCTEXT("NoEnumParamInSwitch", "Switch nodes must have an enum switch parameter. Please connect an enum and refresh the switch node.");

				GenerationContext.Log(Message, Node);
				return nullptr;
			}

			const UEdGraphPin* EnumPin = FollowInputPin(*TypedNodeSwitch->SwitchParameterPinReference.Get());
			UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeScalar> SwitchParam = EnumPin ? GenerateMutableSourceFloat(EnumPin, GenerationContext) : nullptr;

			if (!SwitchParam)
			{
				if (EnumPin)
				{
					GenerationContext.Log(LOCTEXT("FailedToGenerateSwitchParam", "Could not generate switch enum parameter. Please refresh the switch node and connect an enum."), Node);
				}

				return nullptr;
			}

			if (SwitchParam->GetType() != UE::Mutable::Private::NodeScalarEnumParameter::GetStaticType())
			{
				GenerationContext.Log(LOCTEXT("WrongSwitchParamType", "Switch parameter of incorrect type."), Node);
				return nullptr;
			}

			{
				const UE::Mutable::Private::NodeScalarEnumParameter* EnumParameter = static_cast<UE::Mutable::Private::NodeScalarEnumParameter*>(SwitchParam.get());

				if (!DoOptionsMatchEnum(*TypedNodeSwitch, *EnumParameter))
				{
					GenerationContext.Log(LOCTEXT("MismatchedSwitch", "Switch enum and switch node have different options. Please refresh the switch node to make sure the outcomes are labeled properly."), Node);
					Node->SetRefreshNodeWarning();
				}
			}

			const int32 NumSwitchOptions = TypedNodeSwitch->SwitchPins.Num();

			UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMatrixSwitch> SwitchNode = new UE::Mutable::Private::NodeMatrixSwitch();
			SwitchNode->Parameter = SwitchParam;
			SwitchNode->Options.SetNum(NumSwitchOptions);

			// An unconnected option is left as a null option
			for (int32 SelectorIndex = 0; SelectorIndex < NumSwitchOptions; ++SelectorIndex)
			{
				if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeSwitch->SwitchPins[SelectorIndex].Get()))
				{
					SwitchNode->Options[SelectorIndex] = GenerateMutableSourceTransform(ConnectedPin, GenerationContext);
				}
			}

			return SwitchNode;
		}(); // invoke lambda.
	}
	else if (const UCONodeConditional* ConditionalNode = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_Transform))
	{
		UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMatrixConditional> ConditionalResult = new UE::Mutable::Private::NodeMatrixConditional();
		Result = ConditionalResult;

		// Condition branch
		{
			UEdGraphPin* ConditionalInputPin = ConditionalNode->ConditionPinReference.Get();
			check(ConditionalInputPin);
			if (const UEdGraphPin* ConditionPin = FollowInputPin(*ConditionalInputPin))
			{
				ConditionalResult->Condition = GenerateMutableSourceBool(ConditionPin, GenerationContext);
			}
			else
			{
				const FText Message = LOCTEXT("TransformConditional_MissingCondition", "Unable to generate Transform conditional node. Required Conditional connection not found.");
				GenerationContext.Log(Message, Node, EMessageSeverity::Error);
			}
		}

		// True option
		{
			UEdGraphPin* TrueOptionPin = ConditionalNode->TrueOptionPinReference.Get();
			check(TrueOptionPin);
			if (const UEdGraphPin* TruePin = FollowInputPin(*TrueOptionPin))
			{
				ConditionalResult->True = GenerateMutableSourceTransform(TruePin, GenerationContext);
			}
		}

		// False option
		{
			UEdGraphPin* FalseOptionPin = ConditionalNode->FalseOptionPinReference.Get();
			check(FalseOptionPin);
			if (const UEdGraphPin* FalsePin = FollowInputPin(*FalseOptionPin))
			{
				ConditionalResult->False = GenerateMutableSourceTransform(FalsePin, GenerationContext);
			}
		}
	}
	else
	{
		GenerationContext.Log(LOCTEXT("UnimplementedNode", "Node type not implemented yet."), Node);
	}
	
	FGeneratedData CacheData = FGeneratedData(Node, Result);
	GenerationContext.Generated.Add(Key, CacheData);
	GenerationContext.GeneratedNodes.Add(Node);
	
	if (Result)
	{
		Result->SetMessageContext(Node);
	}

	return Result;
}

#undef LOCTEXT_NAMESPACE
