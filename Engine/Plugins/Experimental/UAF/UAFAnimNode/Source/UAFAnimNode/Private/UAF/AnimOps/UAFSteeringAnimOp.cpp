// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFSteeringAnimOp.h"

#include "Animation/AnimRootMotionProvider.h"
#include "Math/SpringMath.h"
#include "HAL/IConsoleManager.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/IUAFRootMotionProvider.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "VisualLogger/VisualLogger.h"

bool gAnimNodeSteeringEnabled = true;
static FAutoConsoleVariableRef CVarUAFSteeringEnabled(
	TEXT("a.UAF.Steering.Enabled"),
	gAnimNodeSteeringEnabled,
	TEXT("True will enable steering for UAF. Equivalent to setting alpha to non-zero.")
);

namespace UE::UAF
{

FUAFSteeringAnimOp::FUAFSteeringAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFSteeringAnimOp>();
}

float FUAFSteeringAnimOp::ResolveAlpha(const FPoseValueBundle& Pose) const
{
	if (!bUseAlphaAttribute)
	{
		return Alpha;
	}

	if (!AlphaAttributeName.IsNone())
	{
		if (const TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Pose.FindFloatCurves())
		{
			const FAttributeSetIndex Index = FloatCurves->GetTypedSet().FindIndex(AlphaAttributeName);
			if (Index.IsValid())
			{
				return FMath::Clamp(FloatCurves->GetValue(Index).Value, 0.0f, 1.0f);
			}
		}
	}

	// Nobody named the attribute, or it is not on this pose. Fade out rather than steer at full strength
	// off a value nobody authored
	return 0.0f;
}

void FUAFSteeringAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "DeltaTime", DeltaTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Alpha", Alpha);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ProceduralTargetTime", ProceduralTargetTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "AnimatedTargetTime", AnimatedTargetTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "DisableSteeringBelowSpeed", DisableSteeringBelowSpeed);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootMotionAngleThresholdDegrees", RootMotionAngleThresholdDegrees);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "DisableAdditiveBelowSpeed", DisableAdditiveBelowSpeed);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "MinScaleRatio", MinScaleRatio);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "MaxScaleRatio", MaxScaleRatio);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "AngularVelocity", FStructView::Make(AngularVelocity));
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "TargetOrientation", FStructView::Make(TargetOrientation));
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootBoneTransform", FStructView::Make(RootBoneTransform));

	if (DeltaTime <= UE_SMALL_NUMBER)
	{
		return;
	}

	if (gAnimNodeSteeringEnabled == false)
	{
		return;
	}

	// Get the root motion attribute from the evaluator
	FTransform ThisFrameRootMotionTransform = FTransform::Identity;
	

	// Feedback: Would not have been able to discover this API myself, had to read UAFDecompressAnimSequenceAnimOp
	const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

	FPoseValueBundleCoWRef* ValueBundle = Evaluator.GetEvaluationStack().PeekMutable();
	check(ValueBundle != nullptr);

	if (ValueBundle->Get().IsEmpty())
	{
		return;
	}

	const float EffectiveAlpha = ResolveAlpha(ValueBundle->Get());
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "EffectiveAlpha", EffectiveAlpha);

	if (EffectiveAlpha <= UE_SMALL_NUMBER)
	{
		return;
	}

	const FNamedSetSchema& NamedSet = ValueBundle->Get().GetNamedSet();

	const FTypedSetSchema* AttributeTypedSet = NamedSet.FindTypedSet<FTransformAnimationAttribute>();
	if (AttributeTypedSet == nullptr)
	{
		return;
	}

	// AttributeName: RootMotionDelta
	const FAttributeSetIndex SetIndex = AttributeTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
	if(SetIndex.IsValid() == false)
	{
		return;
	}
	
	FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();

	TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle->GetMutable().GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);
	checkf(Map != nullptr, TEXT("This attribute exists within our named set but isn't present in the output value bundle"));

	ThisFrameRootMotionTransform = Map->GetValue(SetIndex).Value;

	float CurrentSpeed = ThisFrameRootMotionTransform.GetTranslation().Length() / DeltaTime;
	if (CurrentSpeed < DisableSteeringBelowSpeed)
	{
		return;
	}

	FQuat RootBoneRotation = RootBoneTransform.GetRotation();
#if ENABLE_ANIM_DEBUG
	UE_VLOG_ARROW(Evaluator.GetHostObject(), "Steering", Display,
		RootBoneTransform.GetLocation(),
		RootBoneTransform.GetLocation() + RootBoneRotation.GetRightVector() * 90,
		FColor::Green, TEXT(""));

	UE_VLOG_ARROW(Evaluator.GetHostObject(), "Steering", Display,
		RootBoneTransform.GetLocation(),
		RootBoneTransform.GetLocation() + TargetOrientation.GetRightVector() * 100,
		FColor::Blue, TEXT(""));
#endif // ENABLE_ANIM_DEBUG

	FQuat DeltaToTargetOrientation = RootBoneRotation.Inverse() * TargetOrientation;

	if (Timeline != nullptr && RootMotionProvider != nullptr && AnimatedTargetTime > 0.0f)
	{
		// Root motion prediction
		FUAFAnimNodeTimelineState TimelineState;
		Timeline->GetTimelineState(TimelineState);

		FTransform PredictedRootMotionTransform = RootMotionProvider->ExtractRootMotion(TimelineState.CurrentTime, AnimatedTargetTime, TimelineState.bIsLooping);
		FQuat PredictedRootMotionQuat = PredictedRootMotionTransform.GetRotation();
		FRotator PredictedRootMotionRot = FRotator(PredictedRootMotionQuat);
		float PredictedRootMotionYaw = PredictedRootMotionRot.Yaw;

		if (fabs(PredictedRootMotionYaw) > RootMotionAngleThresholdDegrees)
		{
#if ENABLE_ANIM_DEBUG
			UE_VLOG_ARROW(Evaluator.GetHostObject(), "Steering", Display,
				RootBoneTransform.GetLocation(),
				RootBoneTransform.GetLocation() + (PredictedRootMotionQuat * RootBoneRotation).GetRightVector() * 100,
				FColor::Orange, TEXT(""));
#endif // ENABLE_ANIM_DEBUG 

			float YawToTargetOrientation = FRotator(DeltaToTargetOrientation).Yaw;

			// pick the rotation direction that is the shortest path from the endpoint of the current animated rotation
			if (PredictedRootMotionYaw - YawToTargetOrientation > 180)
			{
				YawToTargetOrientation += 360;
			}
			else if (YawToTargetOrientation - PredictedRootMotionYaw > 180)
			{
				YawToTargetOrientation -= 360;
			}

			float Ratio = YawToTargetOrientation / PredictedRootMotionYaw;
			Ratio = FMath::Clamp(Ratio, MinScaleRatio, MaxScaleRatio);

			// Account for alpha
			Ratio = FMath::Lerp(1.0f, Ratio, EffectiveAlpha);

			FRotator ThisFrameRootMotionRotator(ThisFrameRootMotionTransform.GetRotation());
			ThisFrameRootMotionRotator.Yaw *= Ratio;
			ThisFrameRootMotionTransform.SetRotation(FQuat(ThisFrameRootMotionRotator));

			// Account for future scaling in linear error correction
			PredictedRootMotionRot.Yaw *= Ratio;
			PredictedRootMotionQuat = PredictedRootMotionRot.Quaternion();

			DeltaToTargetOrientation = PredictedRootMotionQuat.Inverse() * RootBoneRotation.Inverse() * TargetOrientation;
		}
	}

	if (CurrentSpeed > DisableAdditiveBelowSpeed)
	{
		// Apply linear correction
		FQuat LinearCorrection = FQuat::Identity;
		SpringMath::CriticalSpringDamperQuat(LinearCorrection, AngularVelocity, DeltaToTargetOrientation, SpringMath::HalfLifeToSmoothingTime(ProceduralTargetTime), DeltaTime);

#if ENABLE_ANIM_DEBUG
		UE_VLOG_ARROW(Evaluator.GetHostObject(), "Steering", Display,
			RootBoneTransform.GetLocation(),
			RootBoneTransform.GetLocation() + (RootBoneTransform.GetRotation() * LinearCorrection).GetRightVector() * 120,
			FColor::Magenta, TEXT(""));
#endif

		FQuat ThisFrameRotation = ThisFrameRootMotionTransform.GetRotation() * LinearCorrection;

#if ENABLE_ANIM_DEBUG
		UE_VLOG_ARROW(Evaluator.GetHostObject(), "Steering", Display,
			RootBoneTransform.GetLocation(),
			RootBoneTransform.GetLocation() + (RootBoneTransform.GetRotation() * ThisFrameRotation).GetRightVector() * 140,
			FColor::Red, TEXT(""));
#endif

		ThisFrameRootMotionTransform.SetRotation(FQuat::Slerp(ThisFrameRootMotionTransform.GetRotation(), ThisFrameRotation, EffectiveAlpha));
	}

	// Set back the updated root motion transform
	Map->SetValue(SetIndex, FTransformAnimationAttribute{ ThisFrameRootMotionTransform });
}
}
