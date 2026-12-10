// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/GenerateMutableSource/GenerateMutableSourceProjector.h"

#include "MuCO/MutableProjectorTypeUtils.h"
#include "MuCOE/CustomizableObjectCompiler.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceBool.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceFloat.h"
#include "MuCOE/Nodes/CONodeConditional.h"
#include "MuCOE/Nodes/CONodeSwitch.h"
#include "MuCOE/Nodes/CustomizableObjectNodeProjectorConstant.h"
#include "MuCOE/Nodes/CustomizableObjectNodeProjectorParameter.h"
#include "MuR/Parameters.h"
#include "MuT/NodeProjectorConditional.h"
#include "MuT/NodeProjectorSwitch.h"
#include "MuT/NodeScalarEnumParameter.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeProjector> GenerateMutableSourceProjector(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext)
{
	check(Pin)
	RETURN_ON_CYCLE(*Pin, GenerationContext)
	
	CheckNode(*Pin, GenerationContext);
	
	UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());

	const FGeneratedKey Key(reinterpret_cast<void*>(&GenerateMutableSourceProjector), *Pin, *Node, GenerationContext, true);
	if (const FGeneratedData* Generated = GenerationContext.Generated.Find(Key))
	{
		return static_cast<UE::Mutable::Private::NodeProjector*>(Generated->Node.get());
	}

	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeProjector> Result;
	
	if (const UCustomizableObjectNodeProjectorConstant* TypedNodeConst = Cast<UCustomizableObjectNodeProjectorConstant>(Node))
	{
		UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeProjectorConstant> ProjectorNode = new UE::Mutable::Private::NodeProjectorConstant();
		Result = ProjectorNode;

		const UE::Mutable::Private::EProjectorType ProjectorType = ProjectorUtils::GetEquivalentProjectorType(TypedNodeConst->Value.ProjectionType);
		switch (ProjectorType) 
		{ 
			case UE::Mutable::Private::EProjectorType::Planar:
				ProjectorNode->SetValue(
					ProjectorType,
					TypedNodeConst->Value.Position,
					TypedNodeConst->Value.Direction,
					TypedNodeConst->Value.Up,
					TypedNodeConst->Value.Scale,
					TypedNodeConst->Value.Angle);
				break;
			
			case UE::Mutable::Private::EProjectorType::Cylindrical:
				{
					// Apply strange swizzle for scales
					// TODO: try to avoid this
					const float Radius = FMath::Abs(TypedNodeConst->Value.Scale[0] / 2.0f);
					const float Height = TypedNodeConst->Value.Scale[2];
					ProjectorNode->SetValue(
						ProjectorType,
						TypedNodeConst->Value.Position,
						-TypedNodeConst->Value.Direction,
						-TypedNodeConst->Value.Up,
						FVector3f( -Height, Radius, Radius ),
						TypedNodeConst->Value.Angle);
				}
				break;
			
			case UE::Mutable::Private::EProjectorType::Wrapping:
				ProjectorNode->SetValue(
					ProjectorType,
					TypedNodeConst->Value.Position,
					TypedNodeConst->Value.Direction,
					TypedNodeConst->Value.Up,
					TypedNodeConst->Value.Scale,
					TypedNodeConst->Value.Angle);
				break;
			
			case UE::Mutable::Private::EProjectorType::Count: 
			default:
				checkNoEntry();
		}
	}

	else if (const UCustomizableObjectNodeProjectorParameter* TypedNodeParam = Cast<UCustomizableObjectNodeProjectorParameter>(Node))
	{
		UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeProjectorParameter> ProjectorNode = new UE::Mutable::Private::NodeProjectorParameter();
		Result = ProjectorNode;

		ProjectorNode->SetName(TypedNodeParam->GetParameterName(&GenerationContext.MacroNodesStack));
		ProjectorNode->SetUid(GenerationContext.GetNodeIdUnique(Node).ToString());
		switch ((int)TypedNodeParam->DefaultValue.ProjectionType)
		{
		case 0:
			ProjectorNode->SetDefaultValue(
				UE::Mutable::Private::EProjectorType::Planar,
				TypedNodeParam->DefaultValue.Position,
				TypedNodeParam->DefaultValue.Direction,
				TypedNodeParam->DefaultValue.Up,
				TypedNodeParam->DefaultValue.Scale,
				TypedNodeParam->DefaultValue.Angle);
			break;

		case 1:
		{
			// Apply strange swizzle for scales
			// TODO: try to avoid this
			float Radius = FMath::Abs(TypedNodeParam->DefaultValue.Scale[0] / 2.0f);
			float Height = TypedNodeParam->DefaultValue.Scale[2];
			ProjectorNode->SetDefaultValue(
				UE::Mutable::Private::EProjectorType::Cylindrical,
				TypedNodeParam->DefaultValue.Position,
				-TypedNodeParam->DefaultValue.Direction,
				-TypedNodeParam->DefaultValue.Up,
				FVector3f( -Height, Radius, Radius ),
				TypedNodeParam->DefaultValue.Angle);
			break;
		}

		case 2:
			ProjectorNode->SetDefaultValue(
				UE::Mutable::Private::EProjectorType::Wrapping,
				TypedNodeParam->DefaultValue.Position,
				TypedNodeParam->DefaultValue.Direction,
				TypedNodeParam->DefaultValue.Up,
				TypedNodeParam->DefaultValue.Scale,
				TypedNodeParam->DefaultValue.Angle);
			break;

		default:
			// Not implemented.
			check(false);
		}

		GenerationContext.ParameterUIDataMap.Add(TypedNodeParam->GetParameterName(&GenerationContext.MacroNodesStack), FMutableParameterData(
			TypedNodeParam->ParamUIMetadata));
	}

	else if (const UCONodeSwitch* TypedNodeSwitch = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_Projector))
	{
		// Using a lambda so control flow is easier to manage.
		Result = [Node, TypedNodeSwitch, &GenerationContext]() -> UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeProjectorSwitch>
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

			UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeProjectorSwitch> SwitchNode = new UE::Mutable::Private::NodeProjectorSwitch();
			SwitchNode->Parameter = SwitchParam;
			SwitchNode->Options.SetNum(NumSwitchOptions);

			for (int32 SelectorIndex = 0; SelectorIndex < NumSwitchOptions; ++SelectorIndex)
			{
				if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeSwitch->SwitchPins[SelectorIndex].Get()))
				{
					SwitchNode->Options[SelectorIndex] = GenerateMutableSourceProjector(ConnectedPin, GenerationContext);
				}
				else
				{
					const FText Message = LOCTEXT("ProjectorSwitch_MissingProjector", "Unable to generate Projector switch node. Required connection not found.");
					GenerationContext.Log(Message, Node, EMessageSeverity::Error);
					return nullptr;
				}
			}

			return SwitchNode;
		}(); // invoke lambda.
	}

	else if (const UCONodeConditional* ConditionalNode = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_Projector))
	{
		UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeProjectorConditional> ConditionalResult = new UE::Mutable::Private::NodeProjectorConditional();
		Result = ConditionalResult;

		// Condition branch
		{
			UEdGraphPin* ConditionalInputPin = ConditionalNode->ConditionPinReference.Get();
			check(ConditionalInputPin);
			if (const UEdGraphPin* OtherPin = FollowInputPin(*ConditionalInputPin))
			{
				ConditionalResult->Condition = GenerateMutableSourceBool(OtherPin, GenerationContext);
			}
			else
			{
				const FText Message = LOCTEXT("ProjectorConditional_MissingCondition", "Unable to generate Projector conditional node. Required Conditional connection not found.");
				GenerationContext.Log(Message, Node, EMessageSeverity::Error);
			}
		}

		// True option
		{
			UEdGraphPin* TrueOptionPin = ConditionalNode->TrueOptionPinReference.Get();
			check(TrueOptionPin);
			if (const UEdGraphPin* TruePin = FollowInputPin(*TrueOptionPin))
			{
				ConditionalResult->True = GenerateMutableSourceProjector(TruePin, GenerationContext);
			}
			else
			{
				const FText Message = LOCTEXT("ProjectorConditional_MissingProjector", "Unable to generate Projector conditional node. Required connection not found.");
				GenerationContext.Log(Message, Node, EMessageSeverity::Error);
			}
		}

		// False option
		{
			UEdGraphPin* FalseOptionPin = ConditionalNode->FalseOptionPinReference.Get();
			check(FalseOptionPin);
			if (const UEdGraphPin* FalsePin = FollowInputPin(*FalseOptionPin))
			{
				ConditionalResult->False = GenerateMutableSourceProjector(FalsePin, GenerationContext);
			}
			else
			{
				const FText Message = LOCTEXT("ProjectorConditional_MissingProjector", "Unable to generate Projector conditional node. Required connection not found.");
				GenerationContext.Log(Message, Node, EMessageSeverity::Error);
			}
		}
	}

	else
	{
		GenerationContext.Log(LOCTEXT("UnimplementedNode", "Node type not implemented yet."), Node);
	}

	GenerationContext.Generated.Add(Key, FGeneratedData(Node, Result));
	GenerationContext.GeneratedNodes.Add(Node);

	if (Result)
	{
		Result->SetMessageContext(Node);
	}

	return Result;
}

#undef LOCTEXT_NAMESPACE

