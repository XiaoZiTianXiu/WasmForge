// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieEdGraphOutputNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieEdGraphOutputNode)

#define LOCTEXT_NAMESPACE "MoviePipelineGraph"

FText UMoviePipelineEdGraphNodeOutput::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	static const FText NodeTitle = LOCTEXT("OutputsNodeTitle", "Outputs");
	return NodeTitle;
}

void UMoviePipelineEdGraphNodeOutput::AllocateDefaultPins()
{
	if (RuntimeNode)
	{
		CreatePins(RuntimeNode->GetInputPins(), /*InOutputPins=*/{});
	}
}
#undef LOCTEXT_NAMESPACE
