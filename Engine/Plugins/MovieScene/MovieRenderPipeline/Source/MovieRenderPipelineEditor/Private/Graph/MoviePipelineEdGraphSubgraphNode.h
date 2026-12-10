// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/MovieEdGraphNode.h"

#include "MoviePipelineEdGraphSubgraphNode.generated.h"


UCLASS()
class UMoviePipelineEdGraphSubgraphNode : public UMoviePipelineEdGraphNode
{
	GENERATED_BODY()

public:
	// ~Begin UEdGraphNode interface
	virtual UObject* GetJumpTargetForDoubleClick() const override;
	// ~End UEdGraphNode interface
};
