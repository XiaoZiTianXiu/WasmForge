// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFInertializePoseAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "UAF/ValueRuntime/Transformers/Inertialize.h"

namespace UE::UAF
{
	FUAFInertializePoseAnimOp::FUAFInertializePoseAnimOp()
		: FUAFAnimOp(4, 1)
	{
		InitializeAs<FUAFInertializePoseAnimOp>();
	}

	void FUAFInertializePoseAnimOp::SetPoseDeltaTime(float InPoseDeltaTime)
	{
		PoseDeltaTime = InPoseDeltaTime;
	}

	void FUAFInertializePoseAnimOp::SetDuration(float InDuration)
	{
		Duration = InDuration;
	}

	void FUAFInertializePoseAnimOp::SetTimeElapsed(float InTimeElapsed)
	{
		TimeElapsed = InTimeElapsed;
	}

	void FUAFInertializePoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "PoseDeltaTime", PoseDeltaTime);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Duration", Duration);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "TimeElapsed", TimeElapsed);

		// Pop our inputs
		FPoseValueBundleCoWRef CurrTargetRef = Evaluator.GetEvaluationStack().Pop();
		FPoseValueBundleCoWRef PrevTargetRef = Evaluator.GetEvaluationStack().Pop();
		FPoseValueBundleCoWRef CurrSourceRef = Evaluator.GetEvaluationStack().Pop();
		FPoseValueBundleCoWRef PrevSourceRef = Evaluator.GetEvaluationStack().Pop();

		const FPoseValueBundle& CurrTarget = CurrTargetRef.Get();
		const FPoseValueBundle& PrevTarget = PrevTargetRef.Get();
		const FPoseValueBundle& CurrSource = CurrSourceRef.Get();
		const FPoseValueBundle& PrevSource = PrevSourceRef.Get();

		// Make output
		const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();
		FPoseValueBundleStack Output(AnimOpEvaluationContext.GetNamedSet());

		if (!CurrSource.IsEmpty() && !CurrTarget.IsEmpty() && 
			!PrevSource.IsEmpty() && !PrevTarget.IsEmpty() && 
			!CurrSource.IsAdditive() && !CurrTarget.IsAdditive() &&
			!PrevSource.IsAdditive() && !PrevTarget.IsAdditive() &&
			TimeElapsed < Duration)
		{
			Transformers::FInertialize::Apply(Evaluator.GetTransformerMap(), PrevSource, CurrSource, PrevTarget, CurrTarget, TimeElapsed, Duration, PoseDeltaTime, Output);
		}

		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Output)));
	}
}
