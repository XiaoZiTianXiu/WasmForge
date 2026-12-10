// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"

#include "UAFApplyAdditiveAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class FValueBundle;
	class FValueBundleStack;
	class FPoseValueBundle;

	USTRUCT()
	struct FUAFApplyAdditiveAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFApplyAdditiveAnimOp)
		
	public:
		UE_API FUAFApplyAdditiveAnimOp();
		
		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
		
		UE_API void SetAdditiveWeight(float InWeight);
		UE_API float GetAdditiveWeight() const;
		UE_API void SetBlendMask(const TObjectPtr<UUAFBlendMask> InBlendMask);

		// Applies the additive onto the base in place.
		// A base without a rotation space is converted into the rotation space of the additive (mesh rotation or root rotation) and back afterwards.
		// A base in any other space has to be in the rotation space of the additive, otherwise the additive is skipped with an error.
		// Other mixed space flags of the base (e.g. mesh scale) are kept.
		// Root space additives never modify the first bone of the set, which is the skeleton root for sets that contain it.
		// When PerValueWeights is null, the default weight is used for every value.
		static UE_API void ApplyInAdditiveSpace(const FUAFAnimOpValueEvaluator& Evaluator, FPoseValueBundle& Base, const FPoseValueBundle& Additive,
			const FValueBundle* PerValueWeights, float DefaultWeight);

	private:
		void BuildPerValueWeights(const FUAFAnimOpValueEvaluator& Evaluator, const FPoseValueBundle& BaseInput, FValueBundleStack& OutPerValueWeights);
		
	private:
		// Optional blend mask for per-bone application of the additive
		UPROPERTY(VisibleAnywhere, Category = Default)
		TObjectPtr<UUAFBlendMask> OptionalBlendMask = nullptr;
		
		// The uniform weight to apply the additive with 
		UPROPERTY(VisibleAnywhere, Category = Default)
		float AdditiveWeight = 1.0f;
	};
}

#undef UE_API
