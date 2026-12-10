// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFBlendAccumulateAnimOp.h"

#include "Logging/StructuredLog.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/Transformers/Accumulate.h"

namespace UE::UAF
{
	FUAFBlendAccumulateAnimOp::FUAFBlendAccumulateAnimOp()
		: FUAFAnimOp(2, 1)
	{
		InitializeAs<FUAFBlendAccumulateAnimOp>();
	}

	void FUAFBlendAccumulateAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_BlendAccumulate, FColor::Blue);

		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ScaleFactor", ScaleFactor);

		// Pop our inputs
		FPoseValueBundleCoWRef InputRefB = Evaluator.GetEvaluationStack().Pop();
		FPoseValueBundleCoWRef InputRefA = Evaluator.GetEvaluationStack().Pop();

		const FPoseValueBundle& InputA = InputRefA.Get();
		const FPoseValueBundle& InputB = InputRefB.Get();

		// Overwrite/accumulate cannot be used with empty inputs because we cannot tell
		// which space they are supposed to be in until we hit an accumulate but by then
		// the overwrite weight has been discarded and the remaining weights won't sum to 1.0
		// To avoid doing a partial blend with an unknown pose, we return an empty result
		// and let a parent AnimOp handle it
		if (InputA.IsEmpty())
		{
			Evaluator.GetEvaluationStack().Push(MoveTemp(InputRefA));
		}
		else if (InputB.IsEmpty())
		{
			Evaluator.GetEvaluationStack().Push(MoveTemp(InputRefB));
		}
		else if (InputA.GetValueSpace() != InputB.GetValueSpace())
		{
			// Their spaces differ (e.g. additives in different spaces), return an empty pose.
			FPoseValueBundleStack EmptyBundle(Evaluator.GetActiveNamedSet());
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(EmptyBundle)));
			UE_LOGFMT(LogAnimation, Error,
				"FUAFBlendAccumulateAnimOp::EvaluateValues: Inputs do not share the same space. Input A [{SpaceA}] - Input B [{SpaceB}]. Returning an empty pose instead.",
				InputA.GetValueSpace().ToString(), InputB.GetValueSpace().ToString());
		}
		else
		{
			// Named sets must match as it ensures that our inputs have the same sizes/shapes
			check(&InputA.GetNamedSet() == &InputB.GetNamedSet());

			FPoseValueBundleCoWRef& OutputRef = FindMutableCoWRef(InputRefB, InputRefA);
			FPoseValueBundle& Output = OutputRef.GetMutable();

			Transformers::FAccumulate::Apply(Evaluator.GetTransformerMap(), InputB, InputA, ScaleFactor, Output);

			Evaluator.GetEvaluationStack().Push(MoveTemp(OutputRef));
		}
	}
}
