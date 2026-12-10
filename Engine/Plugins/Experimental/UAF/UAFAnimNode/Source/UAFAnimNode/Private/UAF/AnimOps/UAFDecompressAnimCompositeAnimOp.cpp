// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFDecompressAnimCompositeAnimOp.h"

#include "Animation/AnimComposite.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimRootMotionProvider.h"
#include "AnimationRuntime.h"
#include "EvaluationVM/Tasks/DecompressionTools.h"
#include "Notify/UAFAnimNotify.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFPoseAttributeSampling.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequest.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFDecompressAnimCompositeAnimOp)

namespace UE::UAF
{
	namespace CompositePrivate
	{
		struct FCompositeSample
		{
			const UAnimComposite* Composite;
			float Time;
		};

		struct FSequenceSample
		{
			const UAnimSequence* Sequence = nullptr;
			float Time = 0.0f;
			bool bLooping = false;
			TArray<FCompositeSample, TInlineAllocator<4>> Composites;
		};

		// Use Engine segment mapping, including trims, signed rates and segment repetitions.
		// Retain the composite hierarchy so its own curves can override inner curves.
		static FSequenceSample ResolveSample(const UAnimComposite* Composite, float Time)
		{
			FSequenceSample Result;
			const UAnimSequenceBase* Asset = Composite;
			while (const UAnimComposite* Current = Cast<UAnimComposite>(Asset))
			{
				if (Result.Composites.ContainsByPredicate([Current](const FCompositeSample& Entry) { return Entry.Composite == Current; }))
				{
					return Result; // A malformed recursive composite must not recurse indefinitely.
				}
				Time = FMath::Clamp(Time, 0.0f, Current->AnimationTrack.GetLength());
				Result.Composites.Add({Current, Time});
				const FAnimSegment* Segment = Current->AnimationTrack.GetSegmentAtTime(Time);
				if (Segment == nullptr || !Segment->IsValid())
				{
					return Result;
				}
				float SequenceTime = 0.0f;
				Asset = Segment->GetAnimationData(Time, SequenceTime);
				Time = SequenceTime;
				Result.bLooping = Segment->LoopingCount > 1;
			}
			Result.Sequence = Cast<UAnimSequence>(Asset);
			Result.Time = Time;
			return Result;
		}

		static void SampleCurves(const FSequenceSample& Sample, FBlendedCurve& Curves)
		{
			if (Sample.Sequence)
			{
				const FAnimExtractContext Context(static_cast<double>(Sample.Time));
				FDecompressionTools::GetAnimationCurves(Sample.Sequence, Context, Curves,
					FDecompressionTools::ShouldUseRawData(Sample.Sequence, Context));
			}
			for (int32 Index = Sample.Composites.Num() - 1; Index >= 0; --Index)
			{
				FBlendedCurve CompositeCurves;
				const FCompositeSample& Entry = Sample.Composites[Index];
				Entry.Composite->EvaluateCurveData(CompositeCurves, FAnimExtractContext(static_cast<double>(Entry.Time)));
				Curves.Combine(CompositeCurves);
			}
		}

		static void WriteCurves(const FBlendedCurve& Curves, FPoseValueBundle& ValueBundle)
		{
			const FAttributeMappingKey Key = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>();
			TBoundValueMap<FFloatAnimationAttribute>* BoundMap = ValueBundle.GetBoundValueMaps().Find<FFloatAnimationAttribute>(Key);
			Curves.ForEachElement([&](const UE::Anim::FCurveElement& Curve)
			{
				if (BoundMap)
				{
					const FTypedSetSchema& Set = BoundMap->GetTypedSet();
					if (const FAttributeBindingIndex BindingIndex = Set.FindBindingIndex(Curve.Name))
					{
						if (const FAttributeSetIndex Index = Set.GetIndex(BindingIndex))
						{
							BoundMap->SetValue(Index, FFloatAnimationAttribute{Curve.Value});
						}
						return; // A bound curve stripped from this named set must stay stripped.
					}
				}
				ValueBundle.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>()->Add(Curve.Name, FFloatAnimationAttribute{Curve.Value});
			});
		}

		static FTransform ExtractRootMotion(const UAnimComposite* Composite, float StartTime, float DeltaTime, bool bLooping)
		{
			FRootMotionMovementParams RootMotion;
			if (!Composite || !FMath::IsFinite(StartTime) || !FMath::IsFinite(DeltaTime))
			{
				return FTransform::Identity;
			}
			const float Duration = Composite->GetPlayLength();
			if (Duration <= UE_SMALL_NUMBER || DeltaTime == 0.0f)
			{
				return FTransform::Identity;
			}
			float Position = FMath::Clamp(StartTime, 0.0f, Duration);
			float Remaining = DeltaTime;
			const bool bBackwards = DeltaTime < 0.0f;
			do
			{
				const float Previous = Position;
				const ETypeAdvanceAnim Advance = FAnimationRuntime::AdvanceTime(false, Remaining, Position, Duration);
				const FAnimExtractContext Context(static_cast<double>(Previous), true, FDeltaTimeRecord(Position - Previous), false);
				// This exported Engine API takes END position, not a delta. It handles all crossed segments.
				Composite->ExtractRootMotionFromTrack(Composite->AnimationTrack, Previous, Position, Context, RootMotion);
				if (!bLooping || Advance != ETAA_Finished)
				{
					break;
				}
				Remaining -= Position - Previous;
				Position = bBackwards ? Duration : 0.0f;
			} while (Remaining != 0.0f);
			return RootMotion.GetRootMotionTransform();
		}

		static void ResolvePoseAttributeRequests(const FUAFPoseAttributeRequestsView& Requests,
			const UAnimComposite* Composite, float CurrentTime, float Duration, bool bLooping,
			const FUAFAnimOpValueEvaluationContext& EvaluationContext, FPoseValueBundle& ValueBundle)
		{
			for (int32 Index = 0; Index < Requests.Num(); ++Index)
			{
				const FInstancedStruct& RequestStruct = Requests.GetRequest(Index);
				const FUAFPoseAttributeRequest* Request = PoseAttributeSampling::GetResolvableRequest(RequestStruct);
				if (Request == nullptr)
				{
					continue;
				}
				const UScriptStruct* Type = RequestStruct.GetScriptStruct();
				if (Type == FUAFRootMotionDeltaRequest::StaticStruct())
				{
					if (Composite->HasRootMotion())
					{
						ValueBundle.GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>()->Add(Request->RequestName,
							FTransformAnimationAttribute{ExtractRootMotion(Composite, CurrentTime, Request->SampleOffsetTime, bLooping)});
					}
					continue;
				}
				float SampleTime = CurrentTime;
				FAnimationRuntime::AdvanceTime(bLooping, Request->SampleOffsetTime, SampleTime, Duration);
				const FSequenceSample Sample = ResolveSample(Composite, SampleTime);
				if (Type == FUAFCurveSampleRequest::StaticStruct())
				{
					const FName CurveName = RequestStruct.Get<FUAFCurveSampleRequest>().CurveName;
					if (!CurveName.IsNone())
					{
						FBlendedCurve Curves;
						SampleCurves(Sample, Curves);
						if (Curves.HasElement(CurveName))
						{
							ValueBundle.GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>()->Add(Request->RequestName, FFloatAnimationAttribute{Curves.Get(CurveName)});
						}
					}
				}
				else if (Type == FUAFBoneAttributeRequest::StaticStruct() && Sample.Sequence && Sample.Sequence->GetSkeleton())
				{
					const FUAFBoneAttributeRequest& BoneRequest = RequestStruct.Get<FUAFBoneAttributeRequest>();
					if (!BoneRequest.BoneLabel.LabelReference.LabelCollection)
					{
						continue;
					}
					const FName BoneName = PoseAttributeSampling::ResolveBoneLabelBoneName(EvaluationContext, BoneRequest.BoneLabel);
					const int32 BoneIndex = Sample.Sequence->GetSkeleton()->GetReferenceSkeleton().FindBoneIndex(BoneName);
					if (BoneIndex == INDEX_NONE)
					{
						continue;
					}
					// The bone pose comes from the segment sequence at its local time. Root motion is composite-local.
					const FAnimExtractContext Context(static_cast<double>(Sample.Time), true, FDeltaTimeRecord(), Sample.bLooping);
					const bool bRaw = FDecompressionTools::ShouldUseRawData(Sample.Sequence, Context);
					const FTransform RelativeToRoot = PoseAttributeSampling::GetBoneTransformRelativeToRoot(*Sample.Sequence, BoneIndex, Context, bRaw);
					const FTransform Motion = ExtractRootMotion(Composite, CurrentTime, Request->SampleOffsetTime, bLooping);
					ValueBundle.GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>()->Add(Request->RequestName, FTransformAnimationAttribute{RelativeToRoot * Motion});
				}
			}
		}
	}

	FUAFDecompressAnimCompositeAnimOp::FUAFDecompressAnimCompositeAnimOp()
		: FUAFAnimOp(0, 1)
	{
		InitializeAs<FUAFDecompressAnimCompositeAnimOp>();
	}

	void FUAFDecompressAnimCompositeAnimOp::Initialize(TObjectPtr<const UAnimComposite> InAnimComposite, float StartTime, bool bInIsLooping, bool bInInterpolate, bool bInExtractTrajectory)
	{
		AnimComposite = InAnimComposite;
		CurrentTime = FMath::Clamp(StartTime, 0.0f, InAnimComposite ? InAnimComposite->GetPlayLength() : 0.0f);
		PreviousTime = CurrentTime;
		DeltaTimeRecord = FDeltaTimeRecord();
		TimeAdvanceResult = ETAA_Default;
		Duration = InAnimComposite ? InAnimComposite->GetPlayLength() : 0.0f;
		bIsLooping = bInIsLooping;
		bInterpolate = bInInterpolate;
		bExtractTrajectory = bInExtractTrajectory;
	}

	void FUAFDecompressAnimCompositeAnimOp::NetSerialize(FArchive& Ar)
	{
		FUAFAnimOp::NetSerialize(Ar);

		// TObjectPtr has no archive form for a const element type
		UObject* MutableAnimComposite = const_cast<UAnimComposite*>(AnimComposite.Get());
		Ar << MutableAnimComposite;
		if (Ar.IsLoading())
		{
			AnimComposite = Cast<UAnimComposite>(MutableAnimComposite);
		}

		Ar << Duration;
		Ar << bIsLooping;
		Ar << bInterpolate;
		Ar << bExtractTrajectory;
		Ar << bExtractNotifies;
		Ar << bSuppressForceRootLock;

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

	ETypeAdvanceAnim FUAFDecompressAnimCompositeAnimOp::AdvanceTime(float DeltaTime)
	{
		if (AnimComposite)
		{
			PreviousTime = CurrentTime;

			// A delta that is not a finite number does not move the time. Record an empty interval, so that the
			// notifies and root motion of the previous update do not apply again.
			const float ValidDeltaTime = FMath::IsFinite(DeltaTime) ? DeltaTime : 0.0f;

			// A composite with no length still advances, so that a non-looping one reports ETAA_Finished as a
			// sequence with no length does. Nodes such as the override asset slot wait for that state.
			TimeAdvanceResult = FAnimationRuntime::AdvanceTime(bIsLooping, ValidDeltaTime, CurrentTime, Duration);
			DeltaTimeRecord.Set(PreviousTime, bIsLooping ? ValidDeltaTime : CurrentTime - PreviousTime);
		}

		return TimeAdvanceResult;
	}

	void FUAFDecompressAnimCompositeAnimOp::SetCurrentTime(float Time)
	{
		CurrentTime = FMath::Clamp(Time, 0.0f, Duration);
		PreviousTime = CurrentTime;
		DeltaTimeRecord = FDeltaTimeRecord();
		TimeAdvanceResult = ETAA_Default;
	}

	void FUAFDecompressAnimCompositeAnimOp::SetSampleState(float InCurrentTime, const FDeltaTimeRecord& InDeltaTimeRecord)
	{
		CurrentTime = InCurrentTime;
		PreviousTime = InDeltaTimeRecord.IsPreviousValid() ? InDeltaTimeRecord.GetPrevious() : CurrentTime;
		DeltaTimeRecord = InDeltaTimeRecord;
	}

	FTransform FUAFDecompressAnimCompositeAnimOp::ExtractRootMotion(float StartTime, float DeltaTime, bool bAllowLooping) const
	{
		return CompositePrivate::ExtractRootMotion(AnimComposite, StartTime, DeltaTime, bAllowLooping && bIsLooping);
	}

	void FUAFDecompressAnimCompositeAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_DecompressAnimComposite, FColor::Red);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "AnimComposite", AnimComposite.Get());
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "CurrentTime", CurrentTime);

		const FUAFAnimOpValueEvaluationContext& EvaluationContext = Evaluator.GetActiveEvaluationContext();
		FPoseValueBundleStack ValueBundle(EvaluationContext.GetNamedSet());
		if (AnimComposite && AnimComposite->GetSkeleton())
		{
			const CompositePrivate::FSequenceSample Sample = CompositePrivate::ResolveSample(AnimComposite, CurrentTime);
			// The value space comes from the composite, which reads the additive type of its first segment only. This
			// matches the engine. The result for a composite that mixes additive and non-additive segments is undefined.
			const bool bAdditive = AnimComposite->IsValidAdditive();
			const FValueSpace Space = bAdditive && AnimComposite->GetAdditiveAnimType() == AAT_RotationOffsetMeshSpace
				? FValueSpace(EMixedSpaceFlags::MeshRotation, true) : FValueSpace(EValueSpaceType::Local, bAdditive);
			ValueBundle.InitPoseWithValueSpace(Space, {.TransformType = EvaluationContext.GetBoneTransformType()});

			if (Sample.Sequence && Sample.Sequence->GetSkeleton())
			{
				// Pose/curves/attributes use sequence-local time. Motion and notify intervals remain composite-local.
				const FAnimExtractContext Context(static_cast<double>(Sample.Time), bExtractTrajectory && Sample.Sequence->HasRootMotion(), FDeltaTimeRecord(), Sample.bLooping);
				const bool bRaw = FDecompressionTools::ShouldUseRawData(Sample.Sequence, Context);
				FDecompressionTools::GetAnimationPose(Sample.Sequence, Context, EvaluationContext.GetSkeleton(), ValueBundle, bRaw, bSuppressForceRootLock);
				FDecompressionTools::GetAnimationAttributes(Sample.Sequence, Context, EvaluationContext.GetNamedSet(), ValueBundle, bRaw);
			}
			FBlendedCurve Curves;
			CompositePrivate::SampleCurves(Sample, Curves);
			CompositePrivate::WriteCurves(Curves, ValueBundle);

			if (bExtractTrajectory && AnimComposite->HasRootMotion())
			{
				if (const FTypedSetSchema* Set = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>())
				{
					if (const FAttributeSetIndex Index = Set->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName))
					{
						const FAttributeMappingKey Key = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
						TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(Key);
						check(Map);
						Map->SetValue(Index, FTransformAnimationAttribute{ExtractRootMotion(PreviousTime, DeltaTimeRecord.Delta, true)});
					}
				}
			}
			if (PoseAttributeRequestsView && !PoseAttributeRequestsView->IsEmpty() && Duration > 0.0f)
			{
				CompositePrivate::ResolvePoseAttributeRequests(*PoseAttributeRequestsView, AnimComposite, CurrentTime, Duration, bIsLooping, EvaluationContext, ValueBundle);
			}
		}
		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(ValueBundle)));
	}

	void FUAFDecompressAnimCompositeAnimOp::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		if (!bExtractNotifies)
		{
			return;
		}

		const UAnimComposite* AnimCompositePtr = AnimComposite.Get();
		if (AnimCompositePtr && AnimCompositePtr->GetSkeleton() && Duration > 0.0f)
		{
			FAnimTickRecord TickRecord;
			TickRecord.TimeAccumulator = &CurrentTime;
			TickRecord.bLooping = bIsLooping;

			FAnimNotifyContext NotifyContext(TickRecord);
			AnimCompositePtr->GetAnimNotifies(PreviousTime, DeltaTimeRecord.Delta, NotifyContext);

			// Stamp each notify with the source's total blend weight + blending-out state
			TArray<FUAFNotifyDispatchEntry>& Notifies = Evaluator.GetNotifies();
			for (const FAnimNotifyEventReference& Ref : NotifyContext.ActiveNotifies)
			{
				FUAFNotifyDispatchEntry& Entry = Notifies.AddDefaulted_GetRef();
				Entry.Ref = Ref;
				Entry.Weight = CapturedNotifyWeight;
				Entry.bIsBlendingOut = bCapturedNotifyIsBlendingOut;
				Entry.SourceAnim = AnimCompositePtr;
				Entry.InjectionSite = Evaluator.GetInjectionSite();
			}

			// Predict future notifies
			// @TODO: Consider using asset user data to make it so that this is skipped for assets
			// that have no notifies that engage in prediction. Can do as pass of solidifying final predict solution.
			FAnimNotifyContext PredictedNotifyContext(TickRecord);
			const float PredictionDelta = bIsLooping ? DeltaTimeRecord.Delta
				: FMath::Clamp(CurrentTime + DeltaTimeRecord.Delta, 0.0f, Duration) - CurrentTime;
			AnimCompositePtr->GetAnimNotifies(CurrentTime, PredictionDelta, PredictedNotifyContext);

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
				Entry.SourceAnim = AnimCompositePtr;
				Entry.InjectionSite = Evaluator.GetInjectionSite();

				// A segment event's authored time is sequence-local, so it cannot be compared
				// with CurrentTime. Also handle prediction across a composite loop boundary.
				const bool bAlreadyActive = NotifyContext.ActiveNotifies.ContainsByPredicate(
					[Event](const FAnimNotifyEventReference& Active) { return Active.GetNotify() == Event; });
				if (UE::UAF::Notify::IsImmediateNotify(*Event) && !bAlreadyActive)
				{
					// An immediate notify found only in the future interval is dispatched early.
					Notifies.Add(Entry);
				}
			}
		}
	}
}
