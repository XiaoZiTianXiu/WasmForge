// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AlphaBlend.h"
#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include "UAFBlendTwoPerValueAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

class UUAFBlendProfile;
class UUAFBlendMask;

namespace UE::UAF
{
	/**
	 * FUAFBlendTwoPerValueAnimOp
	 *
	 * An AnimOp that blends two inputs according to per-value interpolation weights defined by a blend profile or blend mask.
	 * 
	 * This pops the top two inputs from the evaluation stack, it interpolates them, and pushes
	 * back the result onto the evaluation stack.
	 * 
	 * Let B be the input keyframe at the top of the stack and A be the second from the top.
	 * For blend profiles, A can be considered the source input and B can be considered the target input.
	 * For blend masks, A can be considered the base input and B can be considered the layer input.
	 * 
	 * Let Alpha be the combination of the global weight of B and a per-value weights.
	 * 
	 * Then we have:
	 *     Result = Interpolate(A, B, Alpha)
	 * An Alpha of 0.0 returns A while 1.0 returns B (top)
	 * The result is in A's space, except at a global weight of 1.0 without a blend mask, where B passes through.
	 *
	 * If no blend profile/mask is provided, this becomes a FUAFBlendTwoAnimOp.
	 */
	USTRUCT()
	struct FUAFBlendTwoPerValueAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFBlendTwoPerValueAnimOp)

		UE_API FUAFBlendTwoPerValueAnimOp();
		UE_API FUAFBlendTwoPerValueAnimOp(TNonNullPtr<UUAFBlendProfile> BlendProfile, EAlphaBlendOption BlendOption);
		UE_API FUAFBlendTwoPerValueAnimOp(TNonNullPtr<UUAFBlendMask> BlendMask, EAlphaBlendOption BlendOption);

		UE_API void SetLinearWeightB(float InterpolationAlpha);

		UE_API float GetLinearWeightB() const;

		UE_API void SetBlendOption(EAlphaBlendOption InBlendOption);

		// Sets the blend profile to use and clears the blend mask if one is set.
		// Setting to nullptr is valid.
		UE_API void SetBlendProfile(TObjectPtr<UUAFBlendProfile> InBlendProfile);

		// Sets the blend mask to use and clears the blend profile is one is set
		// Setting to nullptr is valid.
		UE_API void SetBlendMask(TObjectPtr<UUAFBlendMask> InBlendMask);

		// Sets the space to blend rotations in.
		UE_API void SetRotationSpace(EUAFBlendRotationSpace InRotationSpace);

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;


	protected:
		void UpdatePerValueWeights(FUAFAnimOpValueEvaluator& Evaluator);

		[[nodiscard]] bool ShouldUpdatePerValueWeights(FUAFAnimOpValueEvaluator& Evaluator) const;

		// The interpolation alpha between the two input keyframes
		UPROPERTY(VisibleAnywhere, Category = Properties)
		float GlobalLinearWeightB = 0.0f;

		UPROPERTY(VisibleAnywhere, Category = Properties)
		EAlphaBlendOption BlendOption = UE::Anim::DefaultBlendOption;

		UPROPERTY(VisibleAnywhere, Category = Properties)
		bool bPerValueWeightsSourceChanged = false;

		// Note: Mutually exclusive to BlendMask
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TObjectPtr<UUAFBlendProfile> BlendProfile = nullptr;

		// Note: Mutually exclusive to BlendProfile
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TObjectPtr<UUAFBlendMask> BlendMask = nullptr;

		TOptional<FValueBundleHeap> PerValueWeights;

		UPROPERTY(VisibleAnywhere, Category = Properties)
		EUAFBlendRotationSpace RotationSpace = EUAFBlendRotationSpace::Auto;
	};
}

#undef UE_API