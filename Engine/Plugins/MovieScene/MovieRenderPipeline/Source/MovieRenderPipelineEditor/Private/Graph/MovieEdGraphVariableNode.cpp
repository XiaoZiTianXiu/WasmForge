// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieEdGraphVariableNode.h"

#include "EdGraph/EdGraphPin.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/Nodes/MovieGraphVariableNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieEdGraphVariableNode)

#define LOCTEXT_NAMESPACE "MoviePipelineGraph"

FText UMoviePipelineEdGraphVariableNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	static const FText VariableNodeTitle = LOCTEXT("GetVariableNodeTitle", "Get Variable");
	static const FText GlobalVariableNodeTitle = LOCTEXT("GetGlobalVariableNodeTitle", "Get Global Variable");

	const UMovieGraphVariableNode* VariableNode = Cast<UMovieGraphVariableNode>(RuntimeNode);

	return (VariableNode && VariableNode->IsGlobalVariable()) ? GlobalVariableNodeTitle : VariableNodeTitle;
}

void UMoviePipelineEdGraphVariableNode::AllocateDefaultPins()
{
	if (const UMovieGraphVariableNode* VariableNode = Cast<UMovieGraphVariableNode>(RuntimeNode))
	{
		const TArray<UMovieGraphPin*>& OutputPins = RuntimeNode->GetOutputPins();
		if (!OutputPins.IsEmpty())
		{
			UEdGraphPin* NewPin = CreatePin(EGPD_Output, GetPinType(OutputPins[0]), FName(VariableNode->GetVariable()->GetMemberName()));
			NewPin->PinToolTip = GetPinTooltip(OutputPins[0]);
		}
	}
}

FText UMoviePipelineEdGraphVariableNode::GetTooltipText() const
{
	const FString VariableDescription = GetVariableDescription();
	if (!VariableDescription.IsEmpty())
	{
		return FText::FromString(VariableDescription);
	}
	
	return Super::GetTooltipText();
}

FString UMoviePipelineEdGraphVariableNode::GetPinTooltip(const UMovieGraphPin* InPin) const
{
	FString Tooltip = Super::GetPinTooltip(InPin);

	// Add the variable description to the tooltip if available. There's only one pin on the variable node, so we don't need to check to see which
	// pin is being hovered over.
	const FString VariableDescription = GetVariableDescription();
	if (!VariableDescription.IsEmpty())
	{
		Tooltip += "\n\n" + VariableDescription;
	}

	return Tooltip;
}

FString UMoviePipelineEdGraphVariableNode::GetVariableDescription() const
{
	if (const UMovieGraphVariableNode* VariableNode = Cast<UMovieGraphVariableNode>(RuntimeNode))
	{
		if (const UMovieGraphVariable* VariableMember = VariableNode->GetVariable())
		{
			if (!VariableMember->Description.IsEmpty())
			{
				return VariableMember->Description;
			}
		}
	}

	return FString();
}

#undef LOCTEXT_NAMESPACE
