// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ReferencePose.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include "UAFUseExternalPoseAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

struct FAnimNextGraphLODPose;

namespace UE::UAF
{

class FPoseValueBundleSnapshot;

/**
 * FUAFUseExternalPoseAnimOp
 * A leaf AnimOp that pushes a cached pose value bundle onto the evaluation stack.
 * When preserving the source pose for retargeting, pushes borrowed source schema defaults instead.
 * The cached pointers are set by FUAFUseExternalPoseNode during PreUpdate because variable
 * access is only available during the update phase, not during the evaluation phase.
 * If no data is available, an empty bundle (reference pose) is pushed instead.
 */
USTRUCT()
struct FUAFUseExternalPoseAnimOp : public FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFUseExternalPoseAnimOp)

	UE_API FUAFUseExternalPoseAnimOp();

	UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	/**
	 * Cached data set by FUAFUseExternalPoseNode::PreUpdate each frame.
	 * Non-owning pointers, only valid for the current evaluation cycle.
	 */
	const FAnimNextGraphLODPose* CachedLODPose = nullptr;
	const TReferencePose<FDefaultAllocator, FDefaultSetAllocator>* TargetRefPose = nullptr;
	const FNamedSetSchema* SourceNamedSet = nullptr;
	bool bPreserveSourcePose = false;

	/** Borrowed snapshot, validated against the target schema and named set during evaluation. */
	const FPoseValueBundleSnapshot* CachedPoseSnapshot = nullptr;

	UE_API bool CanRemapTo(const USkeletalMesh* TargetMesh) const;

	/** Converts an FAnimNextGraphLODPose into a FPoseValueBundleStack, with optional skeleton remapping. */
	static void ConvertLODPoseToValueBundle(const FAnimNextGraphLODPose& InputPose,
		const TReferencePose<FDefaultAllocator, FDefaultSetAllocator>* TargetRefPose,
		FPoseValueBundleStack& OutValueBundle);
};

// Ensures a failed retarget cannot expose source bone indices to the target.
USTRUCT()
struct FUAFRemapExternalPoseAnimOp : public FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFRemapExternalPoseAnimOp)

	UE_API FUAFRemapExternalPoseAnimOp();
	UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	const FUAFUseExternalPoseAnimOp* InputOp = nullptr;
};

} // namespace UE::UAF

#undef UE_API
