// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFBlendTwoUtils.h"
#include "UAF/BlendMask/PerValueWeightUtils.h"
#include "UAF/BlendMask/UAFBlendMask.h"
#include "UAF/BlendProfile/UAFBlendProfile.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAF/ValueRuntime/Transformers/Interpolate.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "Logging/StructuredLog.h"

namespace UE::UAF
{
	FUAFBlendTwoPerValueAnimOp::FUAFBlendTwoPerValueAnimOp()
		: FUAFAnimOp(2, 1)
		, BlendProfile(nullptr)
		, BlendMask(nullptr)
	{
		InitializeAs<FUAFBlendTwoPerValueAnimOp>();
	}
	
	FUAFBlendTwoPerValueAnimOp::FUAFBlendTwoPerValueAnimOp(TNonNullPtr<UUAFBlendProfile> InBlendProfile, EAlphaBlendOption InBlendOption)
		: FUAFAnimOp(2, 1)
		, BlendOption(InBlendOption)
		, BlendProfile(InBlendProfile)
		, BlendMask(nullptr)
	{
		InitializeAs<FUAFBlendTwoPerValueAnimOp>();
	}
	
	FUAFBlendTwoPerValueAnimOp::FUAFBlendTwoPerValueAnimOp(TNonNullPtr<UUAFBlendMask> InBlendMask, EAlphaBlendOption InBlendOption)
		: FUAFAnimOp(2, 1)
    	, BlendOption(InBlendOption)
		, BlendProfile(nullptr)
    	, BlendMask(InBlendMask)
	{
		InitializeAs<FUAFBlendTwoPerValueAnimOp>();
	}

	void FUAFBlendTwoPerValueAnimOp::SetLinearWeightB(float InInterpolationAlpha)
	{
		GlobalLinearWeightB = FMath::Clamp(InInterpolationAlpha, 0.0f, 1.0f);
	}

	float FUAFBlendTwoPerValueAnimOp::GetLinearWeightB() const
	{
		return GlobalLinearWeightB;
	}

	void FUAFBlendTwoPerValueAnimOp::SetBlendOption(EAlphaBlendOption InBlendOption)
	{
		// Blend profiles use the blend option when calculating per-value weights, blend masks do not.
		// So we should only invalidate in that case.
		bPerValueWeightsSourceChanged = BlendProfile && (InBlendOption != BlendOption);
		BlendOption = InBlendOption;
	}

	void FUAFBlendTwoPerValueAnimOp::SetBlendProfile(TObjectPtr<UUAFBlendProfile> InBlendProfile)
	{
		bPerValueWeightsSourceChanged = InBlendProfile != BlendProfile;
		BlendProfile = InBlendProfile;
		BlendMask = nullptr;
	}

	void FUAFBlendTwoPerValueAnimOp::SetBlendMask(TObjectPtr<UUAFBlendMask> InBlendMask)
	{
		bPerValueWeightsSourceChanged = BlendMask != InBlendMask;
		BlendMask = InBlendMask;
		BlendProfile = nullptr;
	}

	void FUAFBlendTwoPerValueAnimOp::SetRotationSpace(EUAFBlendRotationSpace InRotationSpace)
	{
		RotationSpace = InRotationSpace;
	}

	void FUAFBlendTwoPerValueAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_BlendTwoPerValue, FColor::Blue);

		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "GlobalLinearWeightB", GlobalLinearWeightB);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "BlendOption", BlendOption);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "PerValueWeightsSourceChanged", bPerValueWeightsSourceChanged);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "BlendProfile", BlendProfile.Get());
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "BlendMask", BlendMask.Get());
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RotationSpace", RotationSpace);

		const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

		// Pop our inputs
		FPoseValueBundleCoWRef InputRefB = Evaluator.GetEvaluationStack().Pop();
		FPoseValueBundleCoWRef InputRefA = Evaluator.GetEvaluationStack().Pop();

		const float GlobalEasedWeightB = FAlphaBlend::AlphaToBlendOption(GlobalLinearWeightB, BlendOption);
		const float GlobalEasedWeightA = 1.0f - GlobalEasedWeightB;

		if (!FAnimWeight::IsRelevant(GlobalEasedWeightB))
		{
			// Input A has full weight, push it back even if it might be empty
			Evaluator.GetEvaluationStack().Push(MoveTemp(InputRefA));
		}
		else if (FAnimWeight::IsFullWeight(GlobalEasedWeightB) && !BlendMask) // Can only safely output just the Blend pose if we're not masking
		{
			// Input B has full weight, push it back even if it might be empty
			Evaluator.GetEvaluationStack().Push(MoveTemp(InputRefB));
		}
		else
		{
			// TODO: It would be nice if we could use an immutable reference to the bind pose to avoid copying it

			const bool bIsInputAEmpty = InputRefA.Get().IsEmpty();
			const bool bIsInputBEmpty = InputRefB.Get().IsEmpty();

			if (bIsInputAEmpty && bIsInputBEmpty)
			{
				// Both inputs are empty, return an empty output
				Evaluator.GetEvaluationStack().Push(MoveTemp(InputRefB));
				return;
			}

			if (bIsInputAEmpty)
			{
				FUAFBlendTwoUtils::InitEmptyInput(InputRefA.GetMutable(), InputRefB.Get().GetValueSpace());
			}
			else if (bIsInputBEmpty)
			{
				FUAFBlendTwoUtils::InitEmptyInput(InputRefB.GetMutable(), InputRefA.Get().GetValueSpace());
			}

			const FUAFRotationBlendSpaces Spaces = FUAFBlendTwoUtils::ResolveSpaces(RotationSpace, InputRefA.Get(), InputRefB.Get(), TEXT("FUAFBlendTwoPerValueAnimOp"));
			if (!Spaces.bSpacesCompatible)
			{
				// The spaces differ in more than rotation, or the poses cannot convert
				FPoseValueBundleStack EmptyBundle(AnimOpEvaluationContext.GetNamedSet());
				Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(EmptyBundle)));
				UE_LOGFMT(LogAnimation, Error,
					"FUAFBlendTwoPerValueAnimOp::EvaluateValues: Inputs do not share the same space. Input A [{SpaceA}] - Input B [{SpaceB}]. Returning a ref pose instead.",
					InputRefA.Get().GetValueSpace().ToString(), InputRefB.Get().GetValueSpace().ToString());
				return;
			}

			UpdatePerValueWeights(Evaluator);

			FPoseValueBundleCoWRef& OutputRef = FUAFBlendTwoUtils::PrepareBlend(Spaces, InputRefA, InputRefB);
			FPoseValueBundle& Output = OutputRef.GetMutable();

			// Getting write access to an immutable input, to initialize it or to write the output into it, performs a
			// Copy-on-Write that repoints its reference, so the inputs are only acquired once all of those have happened
			const FPoseValueBundle& InputA = InputRefA.Get();
			const FPoseValueBundle& InputB = InputRefB.Get();

			// Named sets must match as it ensures that our inputs have the same sizes/shapes
			check(&InputA.GetNamedSet() == &InputB.GetNamedSet());

			if (PerValueWeights.IsSet() && !PerValueWeights->IsEmpty())
			{
				if (BlendProfile)
				{
					Transformers::FInterpolate::Apply(Evaluator.GetTransformerMap(), InputA, InputB, *PerValueWeights, GlobalEasedWeightB, 1.0f, Output);
				}
				else
				{
					check(BlendMask);

					// Values without a per-value weight, such as unbound values, blend at the layer weight
					Transformers::FInterpolate::Apply(Evaluator.GetTransformerMap(), InputA, InputB, *PerValueWeights, GlobalEasedWeightB, GlobalEasedWeightB, Output);
				}
			}
			else
			{
				Transformers::FInterpolate::Apply(Evaluator.GetTransformerMap(), InputA, InputB, GlobalEasedWeightB, Output);
			}

			FUAFBlendTwoUtils::ConvertOutputBack(Spaces, Output);

			Evaluator.GetEvaluationStack().Push(MoveTemp(OutputRef));
		}
	}

	bool FUAFBlendTwoPerValueAnimOp::ShouldUpdatePerValueWeights(FUAFAnimOpValueEvaluator& Evaluator) const
	{
		if (!PerValueWeights.IsSet() || PerValueWeights->IsEmpty() || bPerValueWeightsSourceChanged)
		{
			// First evaluation we need to init the weights
			return true;
		}
	
		if (BlendProfile)
		{
			// Blend profile per-value weights depends on linear global weight so we must always update the weights if the global weight changes.
			// For now we don't track changes to the global weight and just always refill weights for blend profiles.

			// Blend mask per-value weights do not depend upon the layer weight so they don't need reupdating.
			return true;
		}

		if (&PerValueWeights->GetNamedSet() != &Evaluator.GetActiveNamedSet())
		{
			// Shape of the set has changed
			return true;
		}

		return false;
	}

	void FUAFBlendTwoPerValueAnimOp::UpdatePerValueWeights(FUAFAnimOpValueEvaluator& Evaluator)
	{
		if (!ShouldUpdatePerValueWeights(Evaluator))
		{
			return;
		}
		
		if (!PerValueWeights || &PerValueWeights->GetNamedSet() != &Evaluator.GetActiveNamedSet())
		{
			PerValueWeights = FValueBundleHeap(Evaluator.GetActiveNamedSet());
			PerValueWeights->SetValueSpace(FValueSpace(EValueSpaceType::Local));
		}
		else if (bPerValueWeightsSourceChanged)
		{
			PerValueWeights->Reset(Evaluator.GetActiveNamedSet());
		}

		const float GlobalEasedWeightB = FAlphaBlend::AlphaToBlendOption(GlobalLinearWeightB, BlendOption);
		const float GlobalEasedWeightA = 1.0f - GlobalEasedWeightB;

		if (BlendProfile)
		{
			const bool bIsTimeProfile = BlendProfile->GetType() == EUAFBlendProfileType::TimeFactor;
			auto CalculateProfileWeightB = [this, bIsTimeProfile, GlobalEasedWeightA, GlobalEasedWeightB](float InProfileValue) -> float
			{
				if (bIsTimeProfile)
				{
					// For time profiles we scale the global weight by the profile value
					// and then sample the blend curve.
					const float ProfileValue = FMath::Clamp(InProfileValue, 0.0f, 1.0f);

					const float LinearWeightB = ProfileValue != 0.0f
						? FMath::Clamp(GlobalLinearWeightB / ProfileValue, 0.0f, 1.0f)
						: 1.0f;

					return FAlphaBlend::AlphaToBlendOption(LinearWeightB, BlendOption); // Convert linear weight to curve weight
				}
				else
				{
					// For weight profiles we sample the blend curve using the global weight and then
					// scale it by the profile value in both directions and normalize the result.
					const float ProfileValue = FMath::Max(InProfileValue, ZERO_ANIMWEIGHT_THRESH);

					const float WeightA = GlobalEasedWeightA / ProfileValue;
					const float WeightB = GlobalEasedWeightB * ProfileValue;
					return WeightB / (WeightA + WeightB);
				}
			};

			FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FFloatAnimationAttribute>();
			TBoundValueMap<FFloatAnimationAttribute>* BoneWeightsMap = PerValueWeights->GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(MappingKey);

			// TODO: In the future we don't want to be using USkeleton backed blend profiles and instead should use blend profiles authored
			// for the abstract skeleton but in the meantime we can do this shim even though its a bit slow
			const UUAFBlendProfile::FSkeletonBoneWeightArray& ProfileBoneWeights = BlendProfile->GetSkeletonBoneWeights();
			BoneWeightsMap->FillWithValue(FFloatAnimationAttribute{ GlobalEasedWeightB });

			const FTypedSetSchema* BoneTransforms = Evaluator.GetActiveNamedSet().FindTypedSet<FBoneTransformAnimationAttribute>();
			const FReferenceSkeleton& RefSkeleton = BlendProfile->GetSkeleton()->GetReferenceSkeleton();

			for (int32 BoneIndex = 0; BoneIndex < ProfileBoneWeights.Num(); ++BoneIndex)
			{
				const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);

				const FAttributeSetIndex Index = BoneTransforms->FindIndex(BoneName); // O(log n)
				if (Index.IsValid())
				{
					BoneWeightsMap->SetValue(Index, FFloatAnimationAttribute{ CalculateProfileWeightB(ProfileBoneWeights[BoneIndex]) });
				}
			}

			// Curves and attributes blend at the global rate unless the profile has an entry for them.
			PopulateCurveAndAttributeWeights(*PerValueWeights, BlendProfile->GetSkeletonCurveWeights(), BlendProfile->GetSkeletonAttributeWeights(), GlobalEasedWeightB, CalculateProfileWeightB);
		}
		else if (BlendMask)
		{
			BlendMask->PopulateWeightsBundle(*PerValueWeights);
		}
		else
		{
			PerValueWeights->Empty();
		}

		bPerValueWeightsSourceChanged = false;
	}
}