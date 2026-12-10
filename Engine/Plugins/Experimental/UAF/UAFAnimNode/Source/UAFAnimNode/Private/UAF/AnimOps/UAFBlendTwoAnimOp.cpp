// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"

#include "Animation/InputScaleBias.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFBlendTwoUtils.h"
#include "UAF/ValueRuntime/Transformers/Interpolate.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "Logging/StructuredLog.h"

namespace UE::UAF
{
	FUAFBlendTwoAnimOp::FUAFBlendTwoAnimOp()
		: FUAFAnimOp(2, 1)
	{
		InitializeAs<FUAFBlendTwoAnimOp>();
	}

	void FUAFBlendTwoAnimOp::SetInterpolationAlpha(float InInterpolationAlpha)
	{
		DesiredInterpolationAlpha = InInterpolationAlpha;
	}

	void FUAFBlendTwoAnimOp::SetInterpolationCurve(const FName& InAlphaSourceCurveName, const int8 InAlphaCurveInputIndex, TFunction<float(float)> InInputScaleBiasClampFn)
	{
		AlphaSourceCurveName = InAlphaSourceCurveName;
		AlphaCurveInputIndex = InAlphaCurveInputIndex;
		InputScaleBiasClampFn = MoveTemp(InInputScaleBiasClampFn);
	}

	void FUAFBlendTwoAnimOp::SetBlendOption(EAlphaBlendOption InBlendOption)
	{
		BlendOption = InBlendOption;
	}

	void FUAFBlendTwoAnimOp::SetRotationSpace(EUAFBlendRotationSpace InRotationSpace)
	{
		RotationSpace = InRotationSpace;
	}
	
	void FUAFBlendTwoAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_BlendTwo, FColor::Blue);
		
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "DesiredInterpolationAlpha", DesiredInterpolationAlpha);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "BlendOption", BlendOption);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "AlphaSourceCurveName", AlphaSourceCurveName);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "AlphaCurveInputIndex", AlphaCurveInputIndex);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RotationSpace", RotationSpace);

		const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

		// Pop our inputs
		FPoseValueBundleCoWRef InputRefB = Evaluator.GetEvaluationStack().Pop();
		FPoseValueBundleCoWRef InputRefA = Evaluator.GetEvaluationStack().Pop();

		const float WeightOfPoseB = GetInterpolationAlpha(InputRefA.Get(), InputRefB.Get());
		
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ActualInterpolationAlpha", WeightOfPoseB);

		if (!FAnimWeight::IsRelevant(WeightOfPoseB))
		{
			// Input A has full weight, push it back even if it might be empty
			Evaluator.GetEvaluationStack().Push(MoveTemp(InputRefA));
		}
		else if (FAnimWeight::IsFullWeight(WeightOfPoseB))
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

			const FUAFRotationBlendSpaces Spaces = FUAFBlendTwoUtils::ResolveSpaces(RotationSpace, InputRefA.Get(), InputRefB.Get(), TEXT("FUAFBlendTwoAnimOp"));
			if (!Spaces.bSpacesCompatible)
			{
				// The spaces differ in more than rotation, or the poses cannot convert
				FPoseValueBundleStack EmptyBundle(AnimOpEvaluationContext.GetNamedSet());
				Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(EmptyBundle)));
				UE_LOGFMT(LogAnimation, Error,
					"FUAFBlendTwoAnimOp::EvaluateValues: Inputs do not share the same space. Input A [{SpaceA}] - Input B [{SpaceB}]. Returning a ref pose instead.",
					InputRefA.Get().GetValueSpace().ToString(), InputRefB.Get().GetValueSpace().ToString());
				return;
			}

			FPoseValueBundleCoWRef& OutputRef = FUAFBlendTwoUtils::PrepareBlend(Spaces, InputRefA, InputRefB);
			FPoseValueBundle& Output = OutputRef.GetMutable();

			// Getting write access to an immutable input, to initialize it or to write the output into it, performs a
			// Copy-on-Write that repoints its reference, so the inputs are only acquired once all of those have happened
			const FPoseValueBundle& InputA = InputRefA.Get();
			const FPoseValueBundle& InputB = InputRefB.Get();

			// Named sets must match as it ensures that our inputs have the same sizes/shapes
			check(&InputA.GetNamedSet() == &InputB.GetNamedSet());

			Transformers::FInterpolate::Apply(Evaluator.GetTransformerMap(), InputA, InputB, WeightOfPoseB, Output);
			FUAFBlendTwoUtils::ConvertOutputBack(Spaces, Output);

			Evaluator.GetEvaluationStack().Push(MoveTemp(OutputRef));
		}
	}

	float FUAFBlendTwoAnimOp::GetInterpolationAlpha(const FPoseValueBundle& InputA, const FPoseValueBundle& InputB) const
	{
		float Alpha = DesiredInterpolationAlpha;

		if (AlphaSourceCurveName != NAME_None && AlphaCurveInputIndex != INDEX_NONE)
		{
			const FPoseValueBundle& AlphaCurveCollection = AlphaCurveInputIndex == 0 ? InputA : InputB;
			if (const TBoundValueMap<FFloatAnimationAttribute>* FloatMap = AlphaCurveCollection.FindFloatCurves())
			{
				const FTypedSetSchema& TypedSet = FloatMap->GetTypedSet();
				if (FAttributeSetIndex CurveIndex = TypedSet.FindIndex(AlphaSourceCurveName))
				{
					Alpha = FloatMap->GetValue(CurveIndex).Value;
				}
				else
				{
					// Curve name wasn't found
					Alpha = 0.0f;
				}
			}
			else
			{
				// No float curves found
				Alpha = 0.0f;
			}

			if (InputScaleBiasClampFn.IsSet())
			{
				Alpha = InputScaleBiasClampFn(Alpha);
			}
		}

		Alpha = FAlphaBlend::AlphaToBlendOption(Alpha, BlendOption);

		return FMath::Clamp(Alpha, 0.0f, 1.0f);
	}
}
