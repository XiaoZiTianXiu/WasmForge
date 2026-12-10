// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFPerBoneApplyAdditiveAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

class USkeleton;

namespace UE::UAF
{
	// Per-Bone Apply Additive Anim Op - mainly used for additive montages with UBlendProfiles
	// Pops the additive (top) and the base (underneath), applies the additive in-place onto the base scaled per-bone, and pushes the base back onto stack. 
	// With no supplied weights or skeleton it applies a uniform additive.
	USTRUCT()
	struct FUAFPerBoneApplyAdditiveAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFPerBoneApplyAdditiveAnimOp)

		UE_API FUAFPerBoneApplyAdditiveAnimOp();

		// Sets the skeleton the per-bone weights are indexed against. 
		UE_API void SetSkeleton(const USkeleton* InSkeleton);

		// Sets the uniform blend weight. Used as fall back for missing bone weights or for a uniform application if skeleton or bone weights are not supplied.
		UE_API void SetUniformWeight(float InWeight);

		// Sets per-bone additive application weights, indexed by the skeleton's reference-skeleton bone index.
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
}

#undef UE_API
