// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFPushPoseFromVariableAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

struct FAnimNextGraphLODPose;

namespace UE::UAF
{
	class FPoseValueBundleSnapshot;

	// Pushes a pose held by a graph variable onto the eval stack. 
	// The pose is resolved during PreUpdate of the node because variable access is unavailable during evaluation.
	// A snapshot is pushed by reference, a legacy LOD pose is converted into an owned bundle, and no cached pose pushes an empty bundle (reference pose).
	// Neither path performs any retargeting, if retargeting may be required use UseExternalPoseAnimOp.
	USTRUCT()
	struct FUAFPushPoseFromVariableAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFPushPoseFromVariableAnimOp)

		UE_API FUAFPushPoseFromVariableAnimOp();

		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
		
		// Sets the pose snapshot we want to push onto the eval stack
		// Non-owning, the owner keeps the snapshot alive for the whole evaluation cycle.
		UE_API void SetCachedPoseSnapshot(const FPoseValueBundleSnapshot* InPoseSnapshot);

		// Sets the LOD Pose we want to push onto the eval stack.
		// The pose is expected to be authored on the skeleton being evaluated, so it is converted without retargeting.
		// Non-owning, the owner keeps it alive for the whole evaluation cycle.
		UE_API void SetCachedLODPose(const FAnimNextGraphLODPose* InLODPose);
		
		// Clears any cached pose pointers.
		UE_API void ClearCachedPose();

	private:
		const FPoseValueBundleSnapshot* CachedPoseSnapshot = nullptr;
		const FAnimNextGraphLODPose* CachedLODPose = nullptr;
	};
}

#undef UE_API
