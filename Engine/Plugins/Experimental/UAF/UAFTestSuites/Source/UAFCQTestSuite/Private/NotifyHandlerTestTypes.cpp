// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NotifyHandlerTestTypes.h"

#include "Animation/AnimRootMotionProvider.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

// Out-of-line EvaluateValues for the reflected test anim ops, kept unguarded (unlike the rest of the
// test code) so the always-emitted USTRUCT reflection can resolve their vtables in NonUnity builds.
namespace UE::UAF
{
	void FUAFTestMotionSourceAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
		FPoseValueBundle& ValueBundle = InputRef->GetMutable();
		if (ValueBundle.IsEmpty())
		{
			return;
		}

		// Overwrite the frame's root-motion delta with the analytic value.
		if (const FTypedSetSchema* TransformSet = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>())
		{
			if (const FAttributeSetIndex SetIndex = TransformSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName))
			{
				const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
				if (TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey))
				{
					Map->SetValue(SetIndex, FTransformAnimationAttribute{ FTransform(RootMotionVelocity * FrameDeltaTime) });
				}
			}
		}

		if (!UnrequestedTransformName.IsNone())
		{
			TUnboundValueMap<FTransformAnimationAttribute>* OutMap = ValueBundle.GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>();
			OutMap->Remove(UnrequestedTransformName);
			OutMap->Add(UnrequestedTransformName, FTransformAnimationAttribute{ UnrequestedTransform });
		}

		if (RequestsView == nullptr)
		{
			return;
		}

		for (int32 RequestIndex = 0; RequestIndex < RequestsView->Num(); ++RequestIndex)
		{
			const FInstancedStruct& RequestStruct = RequestsView->GetRequest(RequestIndex);
			const FUAFPoseAttributeRequest* Request = RequestStruct.GetPtr<FUAFPoseAttributeRequest>();
			if (Request == nullptr)
			{
				continue;
			}

			// Remove-then-add so the analytic value wins over any deeper source's fulfillment.
			// With bFulfillRequests false the remove stands alone (and empty maps are removed
			// outright): this branch produces nothing, a true carry-through scenario.
			const UScriptStruct* RequestType = RequestStruct.GetScriptStruct();
			if (RequestType == FUAFRootMotionDeltaRequest::StaticStruct())
			{
				if (bFulfillRequests)
				{
					TUnboundValueMap<FTransformAnimationAttribute>* OutMap = ValueBundle.GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>();
					OutMap->Remove(Request->RequestName);
					OutMap->Add(Request->RequestName, FTransformAnimationAttribute{ FTransform(RootMotionVelocity * Request->SampleOffsetTime) });
					++FulfilledRequestCount;
				}
				else if (TUnboundValueMap<FTransformAnimationAttribute>* OutMap = ValueBundle.GetUnboundValueMaps().Find<FTransformAnimationAttribute>())
				{
					OutMap->Remove(Request->RequestName);
					if (OutMap->IsEmpty())
					{
						ValueBundle.GetUnboundValueMaps().Remove(OutMap);
					}
				}
			}
			else if (RequestType == FUAFBoneAttributeRequest::StaticStruct())
			{
				// The simulated source ignores the bone identity - one analytic transform.
				if (bFulfillRequests)
				{
					TUnboundValueMap<FTransformAnimationAttribute>* OutMap = ValueBundle.GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>();
					OutMap->Remove(Request->RequestName);
					OutMap->Add(Request->RequestName, FTransformAnimationAttribute{ FTransform(PoseTranslationPerSecond * (CurrentTime + Request->SampleOffsetTime)) });
					++FulfilledRequestCount;
				}
				else if (TUnboundValueMap<FTransformAnimationAttribute>* OutMap = ValueBundle.GetUnboundValueMaps().Find<FTransformAnimationAttribute>())
				{
					OutMap->Remove(Request->RequestName);
					if (OutMap->IsEmpty())
					{
						ValueBundle.GetUnboundValueMaps().Remove(OutMap);
					}
				}
			}
			else if (RequestType == FUAFCurveSampleRequest::StaticStruct())
			{
				if (bFulfillRequests)
				{
					TUnboundValueMap<FFloatAnimationAttribute>* OutMap = ValueBundle.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>();
					OutMap->Remove(Request->RequestName);
					OutMap->Add(Request->RequestName, FFloatAnimationAttribute{ CurveBase + CurveSlope * (CurrentTime + Request->SampleOffsetTime) });
					++FulfilledRequestCount;
				}
				else if (TUnboundValueMap<FFloatAnimationAttribute>* OutMap = ValueBundle.GetUnboundValueMaps().Find<FFloatAnimationAttribute>())
				{
					OutMap->Remove(Request->RequestName);
					if (OutMap->IsEmpty())
					{
						ValueBundle.GetUnboundValueMaps().Remove(OutMap);
					}
				}
			}
		}
	}

	void FUAFTestMotionProbeAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		++EvalCount;

		const FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().Peek();
		const FPoseValueBundle& ValueBundle = InputRef->Get();
		if (ValueBundle.IsEmpty())
		{
			return;
		}

		if (const FTypedSetSchema* TransformSet = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>())
		{
			if (const FAttributeSetIndex SetIndex = TransformSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName))
			{
				const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
				if (const TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey))
				{
					RootMotionPerEval.Add(Map->GetValue(SetIndex).Value);
				}
			}
		}

		if (!ProbeBoneName.IsNone())
		{
			if (const TUnboundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetUnboundValueMaps().Find<FTransformAnimationAttribute>())
			{
				if (const FTransformAnimationAttribute* Value = Map->Find(ProbeBoneName))
				{
					bLastBoneFound = true;
					LastBoneValue = Value->Value;
				}
			}
		}

		if (!ProbeTransformName.IsNone())
		{
			if (const TUnboundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetUnboundValueMaps().Find<FTransformAnimationAttribute>())
			{
				if (const FTransformAnimationAttribute* Value = Map->Find(ProbeTransformName))
				{
					bLastTransformFound = true;
					LastTransformValue = Value->Value;
				}
			}
		}

		if (!ProbeFloatName.IsNone())
		{
			if (const TUnboundValueMap<FFloatAnimationAttribute>* Map = ValueBundle.GetUnboundValueMaps().Find<FFloatAnimationAttribute>())
			{
				if (const FFloatAnimationAttribute* Value = Map->Find(ProbeFloatName))
				{
					bLastFloatFound = true;
					LastFloatValue = Value->Value;
				}
			}
		}
	}
}
