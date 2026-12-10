// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UAnimSequence;
struct FAnimExtractContext;
struct FInstancedStruct;
struct FUAFLabelBinding;
struct FUAFPoseAttributeRequest;

namespace UE::UAF
{
	class FUAFAnimOpValueEvaluationContext;
}

// Pose attribute request code that the sequence and composite decompression ops share. Each op keeps its own
// request loop because it samples time differently, but the request checks and bone math must not drift apart.
namespace UE::UAF::PoseAttributeSampling
{
	// Returns the request when it can be resolved, or nullptr
	const FUAFPoseAttributeRequest* GetResolvableRequest(const FInstancedStruct& RequestStruct);

	// Returns the bone name that a bone label binds to in the evaluation context, or NAME_None
	FName ResolveBoneLabelBoneName(const FUAFAnimOpValueEvaluationContext& EvaluationContext, const FUAFLabelBinding& LabelBinding);

	// Returns the transform of a skeleton bone relative to the root at the sample time. The root keeps its ref pose
	// to match root motion extraction.
	FTransform GetBoneTransformRelativeToRoot(const UAnimSequence& AnimSequence, int32 SkeletonBoneIndex, const FAnimExtractContext& SampleContext, bool bUseRawData);
}
