// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFPerBoneBlendAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

class USkeleton;

namespace UE::UAF
{
	class FValueBundleStack;
	
	// Per-Bone Blend Anim Op - mainly used for non-additive montages with UBlendProfiles
	// Pops the source pose (A, underneath) and the target pose (B, top), interpolates them per bone, and pushes the result back onto the stack.
	// If no skeleton or per-bone weights are supplied it falls back to a uniform interpolation based on the supplied blend weight.
	USTRUCT()
	struct FUAFPerBoneBlendAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFPerBoneBlendAnimOp)

		UE_API FUAFPerBoneBlendAnimOp();

		// Sets the skeleton used to map the per-bone weights onto bone transforms.
		UE_API void SetSkeleton(const USkeleton* InSkeleton);

		// Sets the uniform blend weight for this blend. 
		// Also used as fallback weight for bones that have no entry in the supplied per-bone weights.
		UE_API void SetUniformWeight(float InWeight);
		
		// Sets bone weights for this blend op. 
		// These will be indexed by the skeleton's reference skeleton bone index 
		UE_API void SetBoneWeights(TConstArrayView<float> InBoneWeights);

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	private:
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TObjectPtr<const USkeleton> Skeleton = nullptr;
		
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TArray<float> BoneWeights;

		UPROPERTY(VisibleAnywhere, Category = Properties)
		float UniformWeight = 0.0f;
	};

	// Builds the per-bone float weight bundle shared by the per-bone ops.
	UE_API void BuildPerBoneValueWeights(const FUAFAnimOpValueEvaluator& Evaluator, const USkeleton* InSkeleton, TConstArrayView<float> InBoneWeights, float InUniformWeight, FValueBundleStack& OutPerValueWeights);
}

#undef UE_API
