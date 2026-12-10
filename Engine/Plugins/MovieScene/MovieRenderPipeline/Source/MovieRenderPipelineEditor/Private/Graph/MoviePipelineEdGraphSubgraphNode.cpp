// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelineEdGraphSubgraphNode.h"

#include "Graph/Nodes/MovieGraphSubgraphNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoviePipelineEdGraphSubgraphNode)

UObject* UMoviePipelineEdGraphSubgraphNode::GetJumpTargetForDoubleClick() const
{
	if (const UMovieGraphSubgraphNode* SubgraphNode = Cast<UMovieGraphSubgraphNode>(RuntimeNode))
	{
		if (UMovieGraphConfig* SubgraphAsset =  SubgraphNode->GetSubgraphAsset())
		{
			return SubgraphAsset;
		}
	}
	
	return Super::GetJumpTargetForDoubleClick();
}
