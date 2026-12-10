// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenerateMutableSourcePrimitive.h"

#include "GenerateMutableSource.h"
#include "MuCO/MutablePrimitiveTypeUtils.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceBool.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceFloat.h"
#include "MuCOE/GenerateMutableSource/GenerateMutableSourceTransform.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/Nodes/CONodeConditional.h"
#include "MuCOE/Nodes/CONodePrimitiveConstant.h"
#include "MuCOE/Nodes/CONodePrimitiveOp.h"
#include "MuCOE/Nodes/CONodePrimitiveParameter.h"
#include "MuCOE/Nodes/CONodePrimitiveUnaryOp.h"
#include "MuCOE/Nodes/CONodePrimitiveTransform.h"
#include "MuCOE/Nodes/CONodeSwitch.h"
#include "MuT/NodePrimitiveBuildExpr.h"
#include "MuT/NodePrimitiveConditional.h"
#include "MuT/NodePrimitiveConstant.h"
#include "MuT/NodePrimitiveParameter.h"
#include "MuT/NodePrimitiveSwitch.h"
#include "MuT/NodePrimitiveTransform.h"
#include "MuT/NodeScalarEnumParameter.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


static UE::Mutable::Private::FPrimitiveExpr::EOpType ConvertPrimitiveOperation(EMutablePrimitiveOperation Operation)
{
	using namespace UE::Mutable::Private;

	switch (Operation)
	{
	case EMutablePrimitiveOperation::Union:        return FPrimitiveExpr::EOpType::Union;
	case EMutablePrimitiveOperation::Intersection: return FPrimitiveExpr::EOpType::Intersection;
	case EMutablePrimitiveOperation::Subtraction:  return FPrimitiveExpr::EOpType::Subtraction;
	case EMutablePrimitiveOperation::ExclusiveOr:  return FPrimitiveExpr::EOpType::ExclusiveOr;
	}

	checkNoEntry();
	return FPrimitiveExpr::EOpType::Union;
}


static UE::Mutable::Private::FPrimitiveExpr::EOpType ConvertPrimitiveUnaryOperation(EMutablePrimitiveUnaryOperation Operation)
{
	using namespace UE::Mutable::Private;

	switch (Operation)
	{
	case EMutablePrimitiveUnaryOperation::Negate: return FPrimitiveExpr::EOpType::Negate;
	}

	checkNoEntry();
	return FPrimitiveExpr::EOpType::Negate;
}



UE::Mutable::Private::Ptr<UE::Mutable::Private::NodePrimitive> GenerateMutableSourcePrimitive(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext)
{
	using namespace UE::Mutable::Private;

	check(Pin);

	RETURN_ON_CYCLE(*Pin, GenerationContext)

	CheckNode(*Pin, GenerationContext);

	UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());
	const FGeneratedKey Key(reinterpret_cast<void*>(&GenerateMutableSourcePrimitive), *Pin, *Node, GenerationContext);
	if (const FGeneratedData* Generated = GenerationContext.Generated.Find(Key))
	{
		return static_cast<NodePrimitive*>(Generated->Node.get());
	}

	if (Node->IsNodeOutDatedAndNeedsRefresh())
	{
		Node->SetRefreshNodeWarning();
	}

	Ptr<NodePrimitive> Result;

	if (const UCONodePrimitiveConstant* TypedNodeConstant = Cast<UCONodePrimitiveConstant>(Node))
	{
		Ptr<NodePrimitiveConstant> ConstantNode = new NodePrimitiveConstant();
		Result = ConstantNode;

		ConstantNode->Value = PrimitiveUtils::MakePrimitiveExpr(TypedNodeConstant->Value);
	}
	else if (const UCONodePrimitiveOp* TypedNodeOp = Cast<UCONodePrimitiveOp>(Node))
	{
		TArray<Ptr<NodePrimitive>> Operands;
		Operands.Reserve(TypedNodeOp->InputPinReferences.Num());

		for (const FEdGraphPinReference& InputPinReference : TypedNodeOp->InputPinReferences)
		{
			const UEdGraphPin* InputPin = InputPinReference.Get();
			check(InputPin);

			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*InputPin))
			{
				Operands.Add(GenerateMutableSourcePrimitive(ConnectedPin, GenerationContext));
			}
		}

		if (Operands.Num() < 2)
		{
			GenerationContext.Log(LOCTEXT("PrimitiveOp_InsufficientConnections", "This node needs at least two connected primitives."), Node, EMessageSeverity::Error);
		}
		else
		{
			// Fold left so that pin order is evaluation order: ((0 op 1) op 2) op 3. Subtraction is not
			// associative, so folding the other way would give a different primitive. The runtime build op
			// takes at most two operands, which is why this expands into a chain instead of one node.
			Ptr<NodePrimitive> Folded = Operands[0];
			for (int32 OperandIndex = 1; OperandIndex < Operands.Num(); ++OperandIndex)
			{
				Ptr<NodePrimitiveBuildExpr> BuildExprNode = new NodePrimitiveBuildExpr();
				BuildExprNode->Operation = ConvertPrimitiveOperation(TypedNodeOp->Operation);
				BuildExprNode->Operants.Add(Folded);
				BuildExprNode->Operants.Add(Operands[OperandIndex]);

				Folded = BuildExprNode;
			}

			Result = Folded;
		}
	}
	else if (const UCONodePrimitiveUnaryOp* TypedNodeUnaryOp = Cast<UCONodePrimitiveUnaryOp>(Node))
	{
		Ptr<NodePrimitiveBuildExpr> BuildExprNode = new NodePrimitiveBuildExpr();
		Result = BuildExprNode;

		BuildExprNode->Operation = ConvertPrimitiveUnaryOperation(TypedNodeUnaryOp->Operation);

		const UEdGraphPin* InputPin = TypedNodeUnaryOp->InputPin.Get();
		check(InputPin);

		Ptr<NodePrimitive> Operand;
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*InputPin))
		{
			Operand = GenerateMutableSourcePrimitive(ConnectedPin, GenerationContext);
		}
		else
		{
			GenerationContext.Log(LOCTEXT("PrimitiveUnaryOp_InputMissing", "This node requires an input primitive."), Node, EMessageSeverity::Warning);
		}

		// Added even when unset: the operand becomes an empty primitive downstream, and the runtime build op
		// requires exactly one operand for a unary operation.
		BuildExprNode->Operants.Add(Operand);
	}
	else if (const UCONodePrimitiveTransform* TypedNodeTransform = Cast<UCONodePrimitiveTransform>(Node))
	{
		Ptr<NodePrimitiveTransform> TransformNode = new NodePrimitiveTransform();
		Result = TransformNode;

		const UEdGraphPin* InputPin = TypedNodeTransform->InputPin.Get();
		check(InputPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*InputPin))
		{
			TransformNode->Source = GenerateMutableSourcePrimitive(ConnectedPin, GenerationContext);
		}
		else
		{
			GenerationContext.Log(LOCTEXT("PrimitiveTransform_InputMissing", "This node requires an input primitive."), Node, EMessageSeverity::Warning);
		}

		const UEdGraphPin* TransformPin = TypedNodeTransform->TransformPin.Get();
		check(TransformPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TransformPin))
		{
			TransformNode->Matrix = GenerateMutableSourceTransform(ConnectedPin, GenerationContext);
		}
		else
		{
			GenerationContext.Log(LOCTEXT("PrimitiveTransform_TransformMissing", "This node requires a transform."), Node, EMessageSeverity::Error);
		}
	}
	else if (const UCONodePrimitiveParameter* TypedNodeParameter = Cast<UCONodePrimitiveParameter>(Node))
	{
		const FString ParameterName = TypedNodeParameter->GetParameterName(&GenerationContext.MacroNodesStack);

		Ptr<NodePrimitiveParameter> ParameterNode = new NodePrimitiveParameter();
		Result = ParameterNode;

		ParameterNode->Name = ParameterName;
		ParameterNode->Uid = GenerationContext.GetNodeIdUnique(Node).ToString();
		ParameterNode->DefaultValue = PrimitiveUtils::MakePrimitiveExpr(TypedNodeParameter->DefaultValue);

		// The instance descriptor stores the authored struct, which the runtime primitive cannot be converted back into.
		GenerationContext.PrimitiveParameterDefaultValues.Add(ParameterName, TypedNodeParameter->DefaultValue);

		GenerationContext.ParameterUIDataMap.Add(ParameterName, FMutableParameterData(TypedNodeParameter->ParamUIMetadata));
	}
	else if (const UCONodeSwitch* TypedNodeSwitch = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_Primitive))
	{
		// Using a lambda so control flow is easier to manage.
		Result = [Node, TypedNodeSwitch, &GenerationContext]() -> Ptr<NodePrimitiveSwitch>
		{
			if (const int32 NumParameters = FollowInputPinArray(*TypedNodeSwitch->SwitchParameterPinReference.Get()).Num();
				NumParameters != 1)
			{
				const FText Message = NumParameters
					? LOCTEXT("NoEnumParamInSwitch", "Switch nodes must have an enum switch parameter. Please connect an enum and refresh the switch node.")
					: LOCTEXT("InvalidEnumInSwitch", "Switch nodes must have a single enum with all the options inside. Please remove all the enums but one and refresh the switch node.");

				GenerationContext.Log(Message, Node);
				return nullptr;
			}

			const UEdGraphPin* EnumPin = FollowInputPin(*TypedNodeSwitch->SwitchParameterPinReference.Get());
			Ptr<NodeScalar> SwitchParam = EnumPin ? GenerateMutableSourceFloat(EnumPin, GenerationContext) : nullptr;

			if (!SwitchParam)
			{
				if (EnumPin)
				{
					GenerationContext.Log(LOCTEXT("FailedToGenerateSwitchParam", "Could not generate switch enum parameter. Please refresh the switch node and connect an enum."), Node);
				}

				return nullptr;
			}

			if (SwitchParam->GetType() != NodeScalarEnumParameter::GetStaticType())
			{
				GenerationContext.Log(LOCTEXT("WrongSwitchParamType", "Switch parameter of incorrect type."), Node);
				return nullptr;
			}

			{
				const NodeScalarEnumParameter* EnumParameter = static_cast<NodeScalarEnumParameter*>(SwitchParam.get());

				if (!DoOptionsMatchEnum(*TypedNodeSwitch, *EnumParameter))
				{
					GenerationContext.Log(LOCTEXT("MismatchedSwitch", "Switch enum and switch node have different options. Please refresh the switch node to make sure the outcomes are labeled properly."), Node);
					Node->SetRefreshNodeWarning();
				}
			}

			const int32 NumSwitchOptions = TypedNodeSwitch->SwitchPins.Num();

			Ptr<NodePrimitiveSwitch> SwitchNode = new NodePrimitiveSwitch;
			SwitchNode->Parameter = SwitchParam;
			SwitchNode->Options.SetNum(NumSwitchOptions);

			for (int32 SelectorIndex = 0; SelectorIndex < NumSwitchOptions; ++SelectorIndex)
			{
				if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TypedNodeSwitch->SwitchPins[SelectorIndex].Get()))
				{
					SwitchNode->Options[SelectorIndex] = GenerateMutableSourcePrimitive(ConnectedPin, GenerationContext);
				}
			}

			return SwitchNode;
		}(); // invoke lambda.
	}
	else if (const UCONodeConditional* TypedNodeConditional = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_Primitive))
	{
		Ptr<NodePrimitiveConditional> ConditionalNode = new NodePrimitiveConditional();
		Result = ConditionalNode;

		// Condition
		{
			const UEdGraphPin* ConditionPin = TypedNodeConditional->ConditionPinReference.Get();
			check(ConditionPin);

			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*ConditionPin))
			{
				ConditionalNode->Condition = GenerateMutableSourceBool(ConnectedPin, GenerationContext);
			}
			else
			{
				GenerationContext.Log(LOCTEXT("PrimitiveConditional_MissingCondition", "Unable to generate primitive conditional node. Required Conditional connection not found."), Node, EMessageSeverity::Error);
			}
		}

		// An unconnected option is kept as a null branch, which means no primitive for that outcome.
		{
			const UEdGraphPin* TrueOptionPin = TypedNodeConditional->TrueOptionPinReference.Get();
			check(TrueOptionPin);

			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TrueOptionPin))
			{
				ConditionalNode->True = GenerateMutableSourcePrimitive(ConnectedPin, GenerationContext);
			}
		}

		{
			const UEdGraphPin* FalseOptionPin = TypedNodeConditional->FalseOptionPinReference.Get();
			check(FalseOptionPin);

			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*FalseOptionPin))
			{
				ConditionalNode->False = GenerateMutableSourcePrimitive(ConnectedPin, GenerationContext);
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
