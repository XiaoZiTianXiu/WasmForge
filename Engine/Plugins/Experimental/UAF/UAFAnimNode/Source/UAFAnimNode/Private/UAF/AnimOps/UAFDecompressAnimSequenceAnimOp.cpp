// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFDecompressAnimSequenceAnimOp.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimRootMotionProvider.h"
#include "EvaluationVM/Tasks/DecompressionTools.h"
#include "Notify/UAFAnimNotify.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFPoseAttributeSampling.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequest.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"

namespace UE::UAF
{
	namespace Private
	{
		// Resolves requested pose attributes into the value bundle
		static void ResolvePoseAttributeRequests(
			const FUAFPoseAttributeRequestsView& PoseAttributeRequestsView,
			const UAnimSequence* AnimSequence, float CurrentTime, float Duration, bool bIsLooping, bool bUseRawData,
			const FUAFAnimOpValueEvaluationContext& EvaluationContext,
			FPoseValueBundle& ValueBundle)
		{
			for (int32 RequestIndex = 0; RequestIndex < PoseAttributeRequestsView.Num(); ++RequestIndex)
			{
				const FInstancedStruct& RequestStruct = PoseAttributeRequestsView.GetRequest(RequestIndex);
				const FUAFPoseAttributeRequest* Request = PoseAttributeSampling::GetResolvableRequest(RequestStruct);
				if (Request == nullptr)
				{
					continue;
				}

				const UScriptStruct* RequestType = RequestStruct.GetScriptStruct();

				if (RequestType == FUAFRootMotionDeltaRequest::StaticStruct())
				{
					if (!AnimSequence->HasRootMotion())
					{
						continue;
					}

					const FAnimExtractContext RangeContext((double)CurrentTime, true, FDeltaTimeRecord(Request->SampleOffsetTime), bIsLooping);
					const FTransform RootMotionDelta = AnimSequence->ExtractRootMotion(RangeContext);

					ValueBundle.GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>()->Add(Request->RequestName, FTransformAnimationAttribute{ RootMotionDelta });
				}
				else if (RequestType == FUAFBoneAttributeRequest::StaticStruct())
				{
					const FUAFBoneAttributeRequest& BoneRequest = RequestStruct.Get<FUAFBoneAttributeRequest>();
					if (BoneRequest.BoneLabel.LabelReference.LabelCollection == nullptr)
					{
						continue;
					}

					const FName BoneName = PoseAttributeSampling::ResolveBoneLabelBoneName(EvaluationContext, BoneRequest.BoneLabel);
					const FReferenceSkeleton& RefSkeleton = AnimSequence->GetSkeleton()->GetReferenceSkeleton();
					const int32 SkeletonBoneIndex = RefSkeleton.FindBoneIndex(BoneName);
					if (SkeletonBoneIndex == INDEX_NONE)
					{
						continue;
					}

					float SampleTime = CurrentTime;
					FAnimationRuntime::AdvanceTime(bIsLooping, Request->SampleOffsetTime, SampleTime, Duration);
					const FAnimExtractContext SampleContext((double)SampleTime, true, FDeltaTimeRecord(), bIsLooping);

					const FTransform BoneRelativeToRoot = PoseAttributeSampling::GetBoneTransformRelativeToRoot(*AnimSequence, SkeletonBoneIndex, SampleContext, bUseRawData);

					// Convert from component to current-root-transform-relative world
					FTransform RootMotionToSample = FTransform::Identity;
					if (AnimSequence->HasRootMotion())
					{
						RootMotionToSample = AnimSequence->ExtractRootMotion(FAnimExtractContext((double)CurrentTime, true, FDeltaTimeRecord(Request->SampleOffsetTime), bIsLooping));
					}

					const FTransform BoneRelativeToNow = BoneRelativeToRoot * RootMotionToSample;
					ValueBundle.GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>()->Add(Request->RequestName, FTransformAnimationAttribute{ BoneRelativeToNow });
				}
				else if (RequestType == FUAFCurveSampleRequest::StaticStruct())
				{
					const FUAFCurveSampleRequest& CurveRequest = RequestStruct.Get<FUAFCurveSampleRequest>();
					if (CurveRequest.CurveName.IsNone() || !AnimSequence->HasCurveData(CurveRequest.CurveName, false))
					{
						continue;
					}

					float SampleTime = CurrentTime;
					FAnimationRuntime::AdvanceTime(bIsLooping, Request->SampleOffsetTime, SampleTime, Duration);
					const FAnimExtractContext SampleContext((double)SampleTime, false, FDeltaTimeRecord(), bIsLooping);
					const float CurveValue = AnimSequence->EvaluateCurveData(CurveRequest.CurveName, SampleContext);

					ValueBundle.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>()->Add(Request->RequestName, FFloatAnimationAttribute{ CurveValue });
				}
			}

		}
	}

	FUAFDecompressAnimSequenceAnimOp::FUAFDecompressAnimSequenceAnimOp()
		: FUAFAnimOp(0, 1)
	{
		InitializeAs<FUAFDecompressAnimSequenceAnimOp>();
	}

	void FUAFDecompressAnimSequenceAnimOp::Initialize(TObjectPtr<const UAnimSequence> InAnimSequence, float StartTime, bool bInIsLooping, bool bInInterpolate, bool bInExtractTrajectory)
	{
		AnimSequence = InAnimSequence;
		CurrentTime = StartTime;
		PreviousTime = StartTime;
		Duration = InAnimSequence ? InAnimSequence->GetPlayLength() : 0.0f;
		bIsLooping = bInIsLooping;
		bInterpolate = bInInterpolate;
		bExtractTrajectory = bInExtractTrajectory;
	}

	void FUAFDecompressAnimSequenceAnimOp::NetSerialize(FArchive& Ar)
	{
		FUAFAnimOp::NetSerialize(Ar);

		// TObjectPtr has no archive form for a const element type
		UObject* MutableAnimSequence = const_cast<UAnimSequence*>(AnimSequence.Get());
		Ar << MutableAnimSequence;
		if (Ar.IsLoading())
		{
			AnimSequence = Cast<UAnimSequence>(MutableAnimSequence);
		}

		Ar << Duration;
		Ar << bIsLooping;
		Ar << bInterpolate;
		Ar << bExtractTrajectory;
		Ar << bExtractNotifies;

		Ar << CurrentTime;
		Ar << PreviousTime;
		Ar << TimeAdvanceResult;

		// FDeltaTimeRecord keeps its previous time private and its setters always mark it valid, so the
		// validity flag has to travel separately to round-trip an op that has never advanced
		float ArchivedDelta = DeltaTimeRecord.Delta;
		float ArchivedPrevious = DeltaTimeRecord.GetPrevious();
		bool bArchivedPreviousIsValid = DeltaTimeRecord.IsPreviousValid();

		Ar << ArchivedDelta;
		Ar << ArchivedPrevious;
		Ar << bArchivedPreviousIsValid;

		if (Ar.IsLoading())
		{
			DeltaTimeRecord = FDeltaTimeRecord(ArchivedDelta);
			if (bArchivedPreviousIsValid)
			{
				DeltaTimeRecord.SetPrevious(ArchivedPrevious);
			}
		}
	}

	ETypeAdvanceAnim FUAFDecompressAnimSequenceAnimOp::AdvanceTime(float DeltaTime)
	{
		if (AnimSequence)
		{
			PreviousTime = CurrentTime;

			DeltaTimeRecord.Set(PreviousTime, DeltaTime);
			TimeAdvanceResult = FAnimationRuntime::AdvanceTime(bIsLooping, DeltaTime, CurrentTime, Duration);
		}

		return TimeAdvanceResult;
	}

	void FUAFDecompressAnimSequenceAnimOp::SetCurrentTime(float Time)
	{
		CurrentTime = Time;
	}
	
	void FUAFDecompressAnimSequenceAnimOp::SetSampleState(float InCurrentTime, const FDeltaTimeRecord& InDeltaTimeRecord)
	{
		CurrentTime = InCurrentTime;
		PreviousTime = InDeltaTimeRecord.IsPreviousValid() ? InDeltaTimeRecord.GetPrevious() : CurrentTime;
		DeltaTimeRecord = InDeltaTimeRecord;
	}
	
	void FUAFDecompressAnimSequenceAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_DecompressAnimSequence, FColor::Red);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "AnimSequence", AnimSequence.Get());
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "CurrentTime", CurrentTime);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "PreviousTime", PreviousTime);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Duration", Duration);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "TimeAdvanceResult", TimeAdvanceResult.GetValue());
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Interpolate", bInterpolate);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ExtractTrajectory", bExtractTrajectory);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "IsLooping", bIsLooping);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "NotifyIsBlendingOut", bCapturedNotifyIsBlendingOut);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "NotifyWeight", CapturedNotifyWeight);

		const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

		FPoseValueBundleStack ValueBundle(AnimOpEvaluationContext.GetNamedSet());

		const UAnimSequence* AnimSequencePtr = AnimSequence.Get();
		if (AnimSequencePtr && AnimSequencePtr->GetSkeleton())
		{
			const bool bExtractRootMotion = bExtractTrajectory;
			const FAnimExtractContext ExtractionContext((double)CurrentTime, bExtractRootMotion, DeltaTimeRecord, bIsLooping);

			const bool bIsAdditive = AnimSequencePtr->IsValidAdditive();
			const EAdditiveAnimationType AdditiveType = AnimSequencePtr->GetAdditiveAnimType();
			const bool bUseRawData = FDecompressionTools::ShouldUseRawData(AnimSequencePtr, ExtractionContext);

			FValueSpace ValueSpace;
			if (bIsAdditive && AdditiveType == AAT_RotationOffsetMeshSpace)
			{
				ValueSpace = FValueSpace(EMixedSpaceFlags::MeshRotation, bIsAdditive);
			}
			else
			{
				ValueSpace = FValueSpace(EValueSpaceType::Local, bIsAdditive);
			}
			
			ValueBundle.InitPoseWithValueSpace(ValueSpace, { .TransformType = AnimOpEvaluationContext.GetBoneTransformType() });

			FDecompressionTools::GetAnimationPose(AnimSequencePtr, ExtractionContext, AnimOpEvaluationContext.GetSkeleton(), ValueBundle, bUseRawData, bSuppressForceRootLock);
			FDecompressionTools::GetAnimationCurves(AnimSequencePtr, ExtractionContext, ValueBundle, bUseRawData);
			FDecompressionTools::GetAnimationAttributes(AnimSequencePtr, ExtractionContext, AnimOpEvaluationContext.GetNamedSet(), ValueBundle, bUseRawData);

			// If the sequence has root motion enabled, extract it into its own attribute
			if (AnimSequence->HasRootMotion())
			{
				const FNamedSetSchema& NamedSet = ValueBundle.GetNamedSet();
				if (const FTypedSetSchema* AttributeTypedSet = NamedSet.FindTypedSet<FTransformAnimationAttribute>())
				{
					// AttributeName: RootMotionDelta
					if (const FAttributeSetIndex SetIndex = AttributeTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName))
					{
						// This attribute is present within the current named set

						FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
						TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);
						checkf(Map != nullptr, TEXT("This attribute exists within our named set but isn't present in the output value bundle"));

						const FTransform RootMotionTransform = AnimSequence->ExtractRootMotion(ExtractionContext);
						Map->SetValue(SetIndex, FTransformAnimationAttribute{ RootMotionTransform });
					}
				}
			}

			// Resolve pose attribute requests if any
			if (PoseAttributeRequestsView != nullptr && !PoseAttributeRequestsView->IsEmpty())
			{
				Private::ResolvePoseAttributeRequests(*PoseAttributeRequestsView, AnimSequencePtr, CurrentTime, Duration, bIsLooping, bUseRawData, AnimOpEvaluationContext, ValueBundle);
			}
		}

		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(ValueBundle)));
	}

	void FUAFDecompressAnimSequenceAnimOp::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		if (!bExtractNotifies)
		{
			return;
		}

		const UAnimSequence* AnimSequencePtr = AnimSequence.Get();
		if (AnimSequencePtr && AnimSequencePtr->GetSkeleton())
		{
			FAnimTickRecord TickRecord;
			TickRecord.TimeAccumulator = &CurrentTime;
			TickRecord.bLooping = bIsLooping;

			FAnimNotifyContext NotifyContext(TickRecord);
			AnimSequencePtr->GetAnimNotifies(PreviousTime, DeltaTimeRecord.Delta, NotifyContext);

			// Stamp each notify with the source's total blend weight + blending-out state
			TArray<FUAFNotifyDispatchEntry>& Notifies = Evaluator.GetNotifies();
			for (const FAnimNotifyEventReference& Ref : NotifyContext.ActiveNotifies)
			{
				FUAFNotifyDispatchEntry& Entry = Notifies.AddDefaulted_GetRef();
				Entry.Ref = Ref;
				Entry.Weight = CapturedNotifyWeight;
				Entry.bIsBlendingOut = bCapturedNotifyIsBlendingOut;
				Entry.SourceAnim = AnimSequencePtr;
				Entry.InjectionSite = Evaluator.GetInjectionSite();
			}

			// Predict future notifies
			// @TODO: Consider using asset user data to make it so that this is skipped for assets
			// that have no notifies that engage in prediction. Can do as pass of solidifying final predict solution.
			FAnimNotifyContext PredictedNotifyContext(TickRecord);
			AnimSequencePtr->GetAnimNotifies(CurrentTime, DeltaTimeRecord.Delta, PredictedNotifyContext);

			TArray<FUAFNotifyDispatchEntry>& PredictedNotifies = Evaluator.GetPredictedNotifies();
			for (const FAnimNotifyEventReference& Ref : PredictedNotifyContext.ActiveNotifies)
			{
				const FAnimNotifyEvent* Event = Ref.GetNotify();
				if (!Event || !UE::UAF::Notify::ShouldPredictNotify(*Event))
				{
					continue;
				}

				FUAFNotifyDispatchEntry& Entry = PredictedNotifies.AddDefaulted_GetRef();
				Entry.Ref = Ref;
				Entry.Weight = CapturedNotifyWeight;
				Entry.bIsBlendingOut = bCapturedNotifyIsBlendingOut;
				Entry.SourceAnim = AnimSequencePtr;
				Entry.InjectionSite = Evaluator.GetInjectionSite();

				if (UE::UAF::Notify::IsImmediateNotify(*Event) && Event->GetTriggerTime() > CurrentTime)
				{
					// Immediate notify found that is genuinely predicted. Push into notify queue.
					// If trigger time is less than current it naturally falls into the notify queue above.
					Notifies.Add(Entry);
				}
			}
		}
	}
}
