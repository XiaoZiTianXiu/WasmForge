// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"

#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "EdGraph/EdGraphPin.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimTreeEdGraphOutputNode)

#define LOCTEXT_NAMESPACE "UAFAnimTreeEdGraphOutputNode"

const FName UUAFAnimTreeEdGraphOutputNode::ResultPinName("Result");

UEdGraphPin* UUAFAnimTreeEdGraphOutputNode::GetInputPin() const
{
	return FindPin(ResultPinName, EGPD_Input);
}

void UUAFAnimTreeEdGraphOutputNode::AllocateDefaultPins()
{
	CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), ResultPinName);
}

FText UUAFAnimTreeEdGraphOutputNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("OutputNodeTitle", "Output Pose");
}

FText UUAFAnimTreeEdGraphOutputNode::GetTooltipText() const
{
	return LOCTEXT("OutputNodeTooltip", "The pose this anim tree produces. The node connected here becomes the root of the compiled tree.");
}

FLinearColor UUAFAnimTreeEdGraphOutputNode::GetNodeTitleColor() const
{
	// hard coded output node color (matches animation blueprint output pose color)
	return FLinearColor(1.0f, 0.65f, 0.4f, 1.0f);
}

bool UUAFAnimTreeEdGraphOutputNode::CanUserDeleteNode() const
{
	return false;
}

bool UUAFAnimTreeEdGraphOutputNode::CanDuplicateNode() const
{
	return false;
}

#undef LOCTEXT_NAMESPACE
