// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Pipeline/Node.h"
#include "Pipeline/PipelineData.h"

#define UE_API METAHUMANPIPELINE_API

namespace UE::MetaHuman::Pipeline
{

// Merge two sets of AnimationData together. The node takes two FFrameAnimationData's as input.
// The output is a copy of the first FFrameAnimationData but with its AnimationData updated 
// using the controls present in the second FFrameAnimationData's AnimationData. If the second
// set of AnimationData contains a key not present in the first, then an error occurs. However,
// the second set of AnimationData can be a sub-set of the first.
 
class FAnimationMergeNode : public FNode
{
public:

	UE_API FAnimationMergeNode(const FString& InName);

	UE_API virtual bool Process(const TSharedPtr<FPipelineData>& InPipelineData) override;

	FString Animation0Name = "animation0"; // User friendly name of animation inputs used for logging
	FString Animation1Name = "animation1";

	enum ErrorCode
	{
		UnknownControlValue = 0
	};
};

}

#undef UE_API
