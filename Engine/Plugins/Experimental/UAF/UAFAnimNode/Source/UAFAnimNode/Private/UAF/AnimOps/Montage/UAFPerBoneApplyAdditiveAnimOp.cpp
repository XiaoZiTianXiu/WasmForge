// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/Montage/UAFPerBoneApplyAdditiveAnimOp.h"

#include "Animation/AnimTypes.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/Montage/UAFPerBoneBlendAnimOp.h"
#include "UAF/AnimOps/UAFApplyAdditiveAnimOp.h"
#include "UAF/ValueRuntime/ValueBundle.h"

namespace UE::UAF
{
	FUAFPerBoneApplyAdditiveAnimOp::FUAFPerBoneApplyAdditiveAnimOp()
		: FUAFAnimOp(2, 1)
	{
		InitializeAs<FUAFPerBoneApplyAdditiveAnimOp>();
	}

	void FUAFPerBoneApplyAdditiveAnimOp::SetSkeleton(const USkeleton* InSkeleton)
	{
		Skeleton = InSkeleton;
	}

	void FUAFPerBoneApplyAdditiveAnimOp::SetUniformWeight(float InWeight)
	{
		UniformWeight = FMath::Clamp(InWeight, 0.0f, 1.0f);
	}

	void FUAFPerBoneApplyAdditiveAnimOp::SetBoneWeights(TConstArrayView<float> InBoneWeights)
	{
		BoneWeights = InBoneWeights;
	}

	void FUAFPerBoneApplyAdditiveAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Skeleton", Skeleton.Get());
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "UniformWeight", UniformWeight);

		// Pop our inputs - the additive being on top and base the next underneath
		FPoseValueBundleCoWRef AdditiveInput = Evaluator.GetEvaluationStack().Pop();
		FPoseValueBundleCoWRef BaseInput = Evaluator.GetEvaluationStack().Pop();

		const FPoseValueBundle& Additive = AdditiveInput.Get();

		// If the additive is not relevant or empty, we simply fall back to the base pose
		if (!FAnimWeight::IsRelevant(UniformWeight) || Additive.IsEmpty())
		{
			Evaluator.GetEvaluationStack().Push(MoveTemp(BaseInput));
			return;
		}

		// If the additive animation is not empty, but it also is not an additive warn the user and fall back to the base pose
		if (!Additive.IsAdditive())
		{
			Evaluator.GetEvaluationStack().Push(MoveTemp(BaseInput));
			UE_LOGF(LogAnimation, Error, "FUAFPerBoneApplyAdditiveAnimOp::EvaluateValues - The provided additive animation is not an additive");
			return;
		}

		// The base is written in-place when the additive is applied
		FPoseValueBundle& Base = BaseInput.GetMutable();

		// If the base is empty init it with default values
		if (Base.IsEmpty())
		{
			Base.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

			UE_LOGF(LogAnimation, Warning, "FUAFPerBoneApplyAdditiveAnimOp::EvaluateValues - The base input is empty. Will use a ref pose instead.");
		}
		else if (Base.IsAdditive())
		{
			FPoseValueBundleStack EmptyBundle(Evaluator.GetActiveNamedSet());
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(EmptyBundle)));
			UE_LOGF(LogAnimation, Error, "FUAFPerBoneApplyAdditiveAnimOp::EvaluateValues - The base input is additive. Cannot apply the additive, pushing an empty pose instead.");
			return;
		}

		// Named sets must match as it ensures that our inputs have the same sizes/shapes
		check(&Base.GetNamedSet() == &Additive.GetNamedSet());

		if (Skeleton != nullptr && !BoneWeights.IsEmpty())
		{
			FValueBundleStack PerValueWeights(Evaluator.GetActiveNamedSet());
			BuildPerBoneValueWeights(Evaluator, Skeleton, BoneWeights, UniformWeight, PerValueWeights);
			FUAFApplyAdditiveAnimOp::ApplyInAdditiveSpace(Evaluator, Base, Additive, &PerValueWeights, UniformWeight);
		}
		else
		{
			FUAFApplyAdditiveAnimOp::ApplyInAdditiveSpace(Evaluator, Base, Additive, nullptr, UniformWeight);
		}

		Evaluator.GetEvaluationStack().Push(MoveTemp(BaseInput));
	}
}
