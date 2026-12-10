// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieEdGraphInputNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieEdGraphInputNode)

#define LOCTEXT_NAMESPACE "MoviePipelineGraph"

FText UMoviePipelineEdGraphNodeInput::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	static const FText NodeTitle = LOCTEXT("InputsNodeTitle", "Inputs");
	return NodeTitle;
}

void UMoviePipelineEdGraphNodeInput::AllocateDefaultPins()
{
	if (RuntimeNode)
	{
		CreatePins(/*InInputPins=*/{}, RuntimeNode->GetOutputPins());
	}
}

#undef LOCTEXT_NAMESPACE
