// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFExtrapolateTowardsPoseAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "UAF/ValueRuntime/Transformers/Extrapolate.h"

namespace UE::UAF
{
	FUAFExtrapolateTowardsPoseAnimOp::FUAFExtrapolateTowardsPoseAnimOp()
		: FUAFAnimOp(4, 1)
	{
		InitializeAs<FUAFExtrapolateTowardsPoseAnimOp>();
	}

	void FUAFExtrapolateTowardsPoseAnimOp::SetPoseDeltaTime(float InPoseDeltaTime)
	{
		PoseDeltaTime = InPoseDeltaTime;
	}

	void FUAFExtrapolateTowardsPoseAnimOp::SetExtrapolationTime(float InExtrapolationTime)
	{
		ExtrapolationTime = InExtrapolationTime;
	}

	void FUAFExtrapolateTowardsPoseAnimOp::SetExtrapolationSettings(const FUAFExtrapolateTowardsSettings& InExtrapolationSettings)
	{
		Settings = InExtrapolationSettings;
	}

	void FUAFExtrapolateTowardsPoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ExtrapolationTime", ExtrapolationTime);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "PoseDeltaTime", PoseDeltaTime);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Settings", FStructView::Make(Settings));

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

		// We need at least the Current Source Pose to produce anything
		if (!CurrSource.IsEmpty())
		{
			// If we have the previous source pose we can try to extrapolate
			if (!PrevSource.IsEmpty() && !PrevTarget.IsEmpty() && !CurrTarget.IsEmpty() && PoseDeltaTime > 0.0f && ExtrapolationTime > 0.0f)
			{
				Transformers::FExtrapolateTowardsSettings TransformSettings;
				TransformSettings.ExtrapolationTime = ExtrapolationTime;
				TransformSettings.PoseDeltaTime = PoseDeltaTime;
				TransformSettings.MinSmoothingTime = Settings.MinExtrapolationTime;
				TransformSettings.MaxSmoothingTime = Settings.MaxExtrapolationTime;
				TransformSettings.MaxLinearVelocity = Settings.MaxTranslationVelocity;
				TransformSettings.MaxAngularVelocity = Settings.MaxRotationVelocity;
				TransformSettings.MaxScalarVelocity = Settings.MaxScaleVelocity;
				TransformSettings.LocationThreshold = Settings.TranslationThreshold;
				TransformSettings.RotationThreshold = Settings.RotationThreshold;
				TransformSettings.ScaleThreshold = Settings.ScaleThreshold;

				Transformers::FExtrapolateTowards::Apply(Evaluator.GetTransformerMap(), PrevSource, CurrSource, PrevTarget, CurrTarget, TransformSettings, Output);
			}
			// Otherwise simply return the Current Source Pose
			else
			{
				Output = CurrSource;
			}
		}

		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Output)));
	}
}
