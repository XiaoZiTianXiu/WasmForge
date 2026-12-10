// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EvaluationVM/Tasks/MakeDynamicAdditive.h"

#include "EvaluationVM/EvaluationVM.h"
#include "UAF/ValueRuntime/Transformers/AdditiveSpace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MakeDynamicAdditive)

FUAFMakeDynamicAdditiveTask FUAFMakeDynamicAdditiveTask::Make(const EAdditiveAnimationType InAdditiveType)
{
	FUAFMakeDynamicAdditiveTask Task;
	Task.AdditiveType = InAdditiveType;
	return Task;
}

void FUAFMakeDynamicAdditiveTask::Execute(UE::UAF::FEvaluationVM& VM) const
{
	using namespace UE::UAF;

	// Pop our top two poses, the top one being the pose to be turned additive and the second one the base
	TUniquePtr<FKeyframeState> AdditiveKeyframe;
	if (!VM.PopValue(KEYFRAME_STACK_NAME, AdditiveKeyframe))
	{
		// We have no inputs, nothing to do
		return;
	}

	TUniquePtr<FKeyframeState> BaseKeyframe;
	if (!VM.PopValue(KEYFRAME_STACK_NAME, BaseKeyframe))
	{
		// If we have no base to generate against, we push an additive ref pose 
		VM.PushValue(KEYFRAME_STACK_NAME, MakeUnique<FKeyframeState>(VM.MakeReferenceKeyframe(true)));
		return;
	}
		
	FKeyframeState OutputKeyframe = VM.MakeUninitializedKeyframe(true);
	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Bones))
	{
		// Build bone data 
		ConvertToAdditive(AdditiveKeyframe->Pose.LocalTransforms.GetConstView(), BaseKeyframe->Pose.LocalTransforms.GetConstView(), OutputKeyframe.Pose.LocalTransforms.GetView());
	}

	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Curves))
	{
		// Build curve data
		// Convert current curves to Additive (Target - BaseCurve) if overlapping entries are found
		OutputKeyframe.Curves.CopyFrom(AdditiveKeyframe->Curves);
		FBlendedCurve& BaseCurve = BaseKeyframe->Curves;
		FBlendedCurve& AdditiveCurve = OutputKeyframe.Curves;
		UE::Anim::FNamedValueArrayUtils::Union(
			AdditiveCurve, 
			BaseCurve,
			[](UE::Anim::FCurveElement& InOutTargetCurveElement, const UE::Anim::FCurveElement& InBaseCurveElement, UE::Anim::ENamedValueUnionFlags InFlags)
		{
			InOutTargetCurveElement.Value -= InBaseCurveElement.Value;
			InOutTargetCurveElement.Flags |= InBaseCurveElement.Flags;
		});
	}

	if (EnumHasAnyFlags(VM.GetFlags(), EEvaluationFlags::Attributes))
	{
		// Build attribute data 
		OutputKeyframe.Attributes.CopyFrom(AdditiveKeyframe->Attributes);
		UE::Anim::Attributes::ConvertToAdditive(BaseKeyframe->Attributes, OutputKeyframe.Attributes);
	}

	VM.PushValue(KEYFRAME_STACK_NAME, MakeUnique<FKeyframeState>(MoveTemp(OutputKeyframe)));
}
