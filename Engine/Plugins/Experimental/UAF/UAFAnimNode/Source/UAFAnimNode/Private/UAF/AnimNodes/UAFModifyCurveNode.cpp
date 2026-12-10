// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFModifyCurveNode.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"

namespace UE::UAF
{


//------------------------------------------------------------------------------
// FUAFModifyCurveNode

FUAFModifyCurveNode::FUAFModifyCurveNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifyCurveNodeDesc& InData)
	: FUAFModifierAnimNode(Context)
	, Data(InData)
{
	InitializeAs<FUAFModifyCurveNode>(Context);
	InitializeModifier(Context, InData);

	OverlayWeight.Initialize(Context, InData);

	if (OverlayWeight.IsWeightEvaluationOnly())
	{
		// The AnimOp reads the alpha off the pose during evaluation via curve or otherwise
		AnimOp.bUseAlphaAttribute = true;
		AnimOp.AlphaAttributeName = OverlayWeight.GetAlphaAttributeName();
	}

	// The desc's array is not bindable, so entries are fixed size
	AnimOp.ModifyCurveParameters.Reserve(InData.ModifyCurveParameters.Num());
	for (const FUAFModifyCurveParameters& Parameters : InData.ModifyCurveParameters)
	{
		if (Parameters.CurveName.IsNone())
		{
			continue;
		}

		AnimOp.ModifyCurveParameters.AddDefaulted_GetRef().CurveName = Parameters.CurveName;
	}

	AnimOp.SetDebugOwner(this);
	SetPostAnimOp(&AnimOp);
}

void FUAFModifyCurveNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();

	// Resolve bindables here and hand plain values to the op; ops must not touch instance state during evaluation
	AnimOp.Alpha = OverlayWeight.Update(Context, Data);
	AnimOp.ApplyMode = Data.ApplyMode.GetValue<EUAFModifyCurveApplyMode>(VariablesOwner);

	int32 OpParameterIndex = 0;
	for (const FUAFModifyCurveParameters& Parameters : Data.ModifyCurveParameters)
	{
		if (Parameters.CurveName.IsNone())
		{
			continue;
		}

		AnimOp.ModifyCurveParameters[OpParameterIndex++].CurveValue = Parameters.CurveValue.GetValue(VariablesOwner);
	}

	if (!OverlayWeight.IsWeightEvaluationOnly())
	{
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "OverlayWeight", AnimOp.Alpha);
	}

	FUAFAnimNode::PreUpdate(Context);
}

#if UAF_TRACE_ENABLED
FString FUAFModifyCurveNode::GetDebugName() const
{
	static FString ModifyCurveNodeName("ModifyCurve");
	return ModifyCurveNodeName;
}

UStruct* FUAFModifyCurveNode::GetDebugStruct() const
{
	return FUAFModifyCurveNodeDesc::StaticStruct();
}
#endif // UAF_TRACE_ENABLED


FUAFAnimNodePtr FUAFModifyCurveNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFModifyCurveNode>(Context, *this);
}

FUAFModifyCurveAnimOp::FUAFModifyCurveAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFModifyCurveAnimOp>();
}

float FUAFModifyCurveAnimOp::ResolveAlpha(const FPoseValueBundle& Pose) const
{
	if (!bUseAlphaAttribute)
	{
		return Alpha;
	}

	if (!AlphaAttributeName.IsNone())
	{
		if (const TUnboundValueMap<FFloatAnimationAttribute>* FloatCurves = Pose.GetUnboundValueMaps().Find<FFloatAnimationAttribute>())
		{
			if (const FFloatAnimationAttribute* FloatCurve = FloatCurves->Find(AlphaAttributeName))
			{
				return FloatCurve->Value;
			}
		}
	}

	// Nobody named the attribute, or it is not on this pose. Fade out rather than modify at full
	// strength off a value nobody authored
	return 0.0f;
}


//------------------------------------------------------------------------------
// FUAFModifyCurveAnimOp

void FUAFModifyCurveAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	SCOPED_NAMED_EVENT(AnimOp_ModifyCurve, FColor::Blue);

	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ApplyMode", ApplyMode);

	if (ModifyCurveParameters.IsEmpty())
	{
		return;
	}

	FPoseValueBundleCoWRef* BundleRef = Evaluator.GetEvaluationStack().PeekMutable();
	check(BundleRef != nullptr);

	const float EffectiveAlpha = FMath::Clamp(ResolveAlpha(BundleRef->Get()), 0.0f, 1.0f);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "EffectiveAlpha", EffectiveAlpha);

	if (EffectiveAlpha <= UE_SMALL_NUMBER)
	{
		return;
	}

	// TODO: Skeleton-curve-metadata curves live in the BOUND float map (See: UUAFAttributeSchema::Init) and
	// bound entries override unbound ones on pose output (See: InteropUtils ConvertCurvesImpl), so unbound-only
	// writes to those curves are dropped. UAF ops canonically search unbound only for curves at the moment.
	FPoseValueBundle& Pose = FPoseValueBundle::AsMutable(*BundleRef);
	TUnboundValueMap<FFloatAnimationAttribute>* UnboundFloats = Pose.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>();

	for (const FUAFModifyCurveOpParameters& Parameters : ModifyCurveParameters)
	{
		if (FFloatAnimationAttribute* ExistingValue = UnboundFloats->Find(Parameters.CurveName))
		{
			ExistingValue->Value = FMath::Lerp(ExistingValue->Value, ProcessCurveOperation(ExistingValue->Value, Parameters.CurveValue, ApplyMode), EffectiveAlpha);
		}
		else
		{
			// If the curve doesn't exist. This node still populates it.
			FFloatAnimationAttribute NewValue;
			NewValue.Value = FMath::Lerp(0.0f, ProcessCurveOperation(0.0f, Parameters.CurveValue, ApplyMode), EffectiveAlpha);
			UnboundFloats->Add(Parameters.CurveName, NewValue);
		}
	}
}

float FUAFModifyCurveAnimOp::ProcessCurveOperation(float CurrentValue, float NewValue, EUAFModifyCurveApplyMode InApplyMode)
{
	float TargetValue = CurrentValue;

	switch (InApplyMode)
	{
	case EUAFModifyCurveApplyMode::Add:
		TargetValue = CurrentValue + NewValue;
		break;

	case EUAFModifyCurveApplyMode::Scale:
		TargetValue = CurrentValue * NewValue;
		break;

	case EUAFModifyCurveApplyMode::Overwrite:
		TargetValue = NewValue;
		break;
	}

	return TargetValue;
}

} // namespace UE::UAF 
