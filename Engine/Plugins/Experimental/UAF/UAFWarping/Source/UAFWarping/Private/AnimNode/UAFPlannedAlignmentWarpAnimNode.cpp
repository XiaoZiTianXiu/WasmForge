// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFPlannedAlignmentWarpAnimNode.h"

#include "Animation/AnimRootMotionProvider.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "AnimNextWarpingLog.h"
#include "Module/AnimNextModuleInstance.h"
#include "Notify/UAFNotifyPayload.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFRootTransform.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequest.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "VisualLogger/VisualLogger.h"

namespace UE::UAF
{

namespace PlannedAlignmentPrivate
{
	constexpr float FrameTime = 1.0f / 30.0f;

	// Requests publish under fixed names, so only one planned alignment can be active at a time (the requests' Add
	// mode rejects a second one).
	static const FName TrajectorySampleName(TEXT("UAF::Warping::PlannedAlignmentSample"));
	static const FName AlignBoneName(TEXT("UAF::Warping::PlannedAlignmentAlignBone"));

	FName MakeTrajectorySampleName(int32 SampleIndex)
	{
		return FName(TrajectorySampleName, SampleIndex);
	}

	// Number of whole alignment frames from StartTime to EndTime, rounded up
	int32 GetNumIntervals(float StartTime, float EndTime, int32 MaxIntervals = MAX_int32)
	{
		// The tolerance keeps float noise on an exact multiple of FrameTime from adding a frame
		const int32 NumIntervals = FMath::CeilToInt32((EndTime - StartTime) / FrameTime - UE_KINDA_SMALL_NUMBER);
		return FMath::Clamp(NumIntervals, 0, MaxIntervals);
	}

	float SampleCurve(float SampleTime, float StartTime, float EndTime, const TArray<float>& CurveData)
	{
		if (SampleTime <= StartTime)
		{
			return 0.0f;
		}
		if (SampleTime >= EndTime)
		{
			return 1.0f;
		}

		// Nearest neighbor sampling for simplicity and performance
		const int32 StartFrame = FMath::Clamp(FMath::RoundToInt32(StartTime / FrameTime), 0, CurveData.Num() - 1);
		const int32 EndFrame = FMath::Clamp(FMath::RoundToInt32(EndTime / FrameTime), 0, CurveData.Num() - 1);
		const int32 SampleFrame = FMath::Clamp(FMath::RoundToInt32(SampleTime / FrameTime), 0, CurveData.Num() - 1);

		// Avoid dividing by zero when the curve is flat between the start and end samples (e.g. [0 0 0 0.25 0.5 0.75 1 1 1 1])
		if (FMath::IsNearlyEqual(CurveData[EndFrame], CurveData[StartFrame]))
		{
			return CurveData[StartFrame];
		}

		return (CurveData[SampleFrame] - CurveData[StartFrame]) / (CurveData[EndFrame] - CurveData[StartFrame]);
	}

	void GetTransformForFrame(float Frame, const TArray<FTransform>& Trajectory, FTransform& OutTransform)
	{
		const int32 LowerFrame = FMath::Clamp(FMath::FloorToInt32(Frame), 0, Trajectory.Num() - 1);
		const int32 UpperFrame = FMath::Min(Trajectory.Num() - 1, LowerFrame + 1);
		const float Alpha = Frame - LowerFrame;

		OutTransform = Trajectory[LowerFrame];
		OutTransform.BlendWith(Trajectory[UpperFrame], Alpha);
	}

	void RemoveRollAndPitch(FTransform& InOutTransform)
	{
		FRotator Rotation = InOutTransform.GetRotation().Rotator();
		Rotation.Roll = 0.0f;
		Rotation.Pitch = 0.0f;
		InOutTransform.SetRotation(Rotation.Quaternion());
	}
}

FUAFPlannedAlignmentWarpPostAnimOp::FUAFPlannedAlignmentWarpPostAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFPlannedAlignmentWarpPostAnimOp>();
}

float FUAFPlannedAlignmentWarpPostAnimOp::GetWeight(float Time, const FUAFPlannedAlignmentWarpCurve& WarpCurve) const
{
	using namespace PlannedAlignmentPrivate;
	
	if (WarpCurve.CurveType == EUAFPlannedAlignmentCurveType::DoNotWarp)
	{
		// DoNotWarp early out
		return 0.0f;
	}

	const float Duration = RoundedEndTime - SpanStartTime;

	const TArray<float>* RootMotionCurve = nullptr;
	if (WarpCurve.CurveType == EUAFPlannedAlignmentCurveType::FromRootMotionTranslation && !TranslationCurve.IsEmpty())
	{
		RootMotionCurve = &TranslationCurve;
	}
	else if (WarpCurve.CurveType == EUAFPlannedAlignmentCurveType::FromRootMotionRotation && !RotationCurve.IsEmpty())
	{
		RootMotionCurve = &RotationCurve;
	}

	if (RootMotionCurve != nullptr)
	{
		// The curves start at ActualStartTime, while the ratios are relative to the notify start
		const float StartCurveSampleTime = FMath::Max(SpanStartTime + WarpCurve.StartRatio * Duration, ActualStartTime) - ActualStartTime;
		const float EndCurveSampleTime = SpanStartTime + WarpCurve.EndRatio * Duration - ActualStartTime;
		return SampleCurve(Time - ActualStartTime, StartCurveSampleTime, EndCurveSampleTime, *RootMotionCurve);
	}

	const float StartTimeWithRatio = FMath::Max(FMath::Lerp(SpanStartTime, RoundedEndTime, WarpCurve.StartRatio), ActualStartTime);
	const float EndTimeWithRatio = FMath::Lerp(SpanStartTime, RoundedEndTime, WarpCurve.EndRatio);

	if (EndTimeWithRatio <= StartTimeWithRatio)
	{
		// The animation likely started late and the blend ratio is already finished, so snap
		return 1.0f;
	}

	const float CurrentRelativeTime = FMath::Clamp((Time - StartTimeWithRatio) / (EndTimeWithRatio - StartTimeWithRatio), 0.0f, 1.0f);

	switch (WarpCurve.CurveType)
	{
	case EUAFPlannedAlignmentCurveType::EaseIn:
		return FMath::InterpEaseIn(0.0f, 1.0f, CurrentRelativeTime, 3.0f);
	case EUAFPlannedAlignmentCurveType::EaseOut:
		return FMath::InterpEaseOut(0.0f, 1.0f, CurrentRelativeTime, 3.0f);
	case EUAFPlannedAlignmentCurveType::EaseInOut:
		return FMath::InterpEaseInOut(0.0f, 1.0f, CurrentRelativeTime, 3.0f);
	case EUAFPlannedAlignmentCurveType::Instant:
		return 1.0f;
	default:
		return CurrentRelativeTime;
	}
}

bool FUAFPlannedAlignmentWarpPostAnimOp::TryPlan(const FPoseValueBundle& ValueBundle, const FTransform& SourceRootMotion, const UObject* VLogObject)
{
	using namespace PlannedAlignmentPrivate;

	const int32 NumIntervals = GetNumIntervals(CurrentTime, SpanEndTime, NumRequestedSamples - 1);
	if (NumIntervals <= 0)
	{
		return false;
	}

	const TUnboundValueMap<FTransformAnimationAttribute>* ResultMap = ValueBundle.GetUnboundValueMaps().Find<FTransformAnimationAttribute>();
	if (ResultMap == nullptr)
	{
		return false;
	}

	// Every sample must be fulfilled this frame. Results are only published by a source on the frame it fulfills
	// them, so a partial set means the source has not caught up with our requests yet - try again next frame.
	const int32 NumFrames = NumIntervals + 1;
	AnimTrajectory.SetNum(NumFrames + 1);
	AnimTrajectory[0] = FTransform::Identity;
	for (int32 SampleIndex = 1; SampleIndex <= NumFrames; ++SampleIndex)
	{
		const FTransformAnimationAttribute* Sample = ResultMap->Find(MakeTrajectorySampleName(SampleIndex));
		if (Sample == nullptr)
		{
			AnimTrajectory.Reset();
			return false;
		}
		AnimTrajectory[SampleIndex] = Sample->Value;
	}

	const FTransformAnimationAttribute* AlignBone = nullptr;
	if (Settings->AlignBoneLabel.LabelReference.LabelCollection != nullptr)
	{
		AlignBone = ResultMap->Find(AlignBoneName);
		if (AlignBone == nullptr)
		{
			AnimTrajectory.Reset();
			return false;
		}
	}

	ActualStartTime = CurrentTime;
	RoundedEndTime = ActualStartTime + NumIntervals * FrameTime;
	PreviousFrame = 0.0f;

#if ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
	if (FVisualLogger::IsRecording() && VLogObject != nullptr)
	{
		UE_VLOG_OBOX(VLogObject, "PlannedAlignment", Display, FBox(FVector(-10.0), FVector(10.0)), TargetTransform.ToMatrixWithScale(), FColor::Blue, TEXT(""));
	}
#endif // ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG

	PlannedTargetTransform = Settings->AlignOffset * TargetTransform;

	if (AlignBone != nullptr)
	{
		// The bone result is relative to the current root; take the root motion back out to get its component-space
		// pose at the window end, then place the end root so that bone lands on the target.
		const FTransform& PredictedRootMotion = AnimTrajectory[NumFrames - 1];
		const FTransform AlignBoneAtWindowEnd = AlignBone->Value.GetRelativeTransform(PredictedRootMotion);
		PlannedTargetTransform = AlignBoneAtWindowEnd.Inverse() * PlannedTargetTransform;
	}

	if (Settings->bForceTargetTransformUpright)
	{
		RemoveRollAndPitch(PlannedTargetTransform);
	}

	// The samples start at the source's current time, which is after this frame's root motion
	StartingRootTransform = SourceRootMotion * RootBoneTransform;

	TranslationCurve.SetNumZeroed(NumFrames);
	RotationCurve.SetNumZeroed(NumFrames);
	for (int32 FrameIndex = 1; FrameIndex < NumFrames; ++FrameIndex)
	{
		const FTransform RootMotionThisFrame = AnimTrajectory[FrameIndex].GetRelativeTransform(AnimTrajectory[FrameIndex - 1]);
		TranslationCurve[FrameIndex] = RootMotionThisFrame.GetTranslation().Length() + TranslationCurve[FrameIndex - 1];
		RotationCurve[FrameIndex] = FMath::Abs(RootMotionThisFrame.GetRotation().GetAngle()) + RotationCurve[FrameIndex - 1];
	}

	// Normalize the curves, clearing ones without any root motion so GetWeight falls back to the time based weight
	for (TArray<float>* Curve : { &TranslationCurve, &RotationCurve })
	{
		const float CurveTotal = Curve->Last();
		if (CurveTotal < UE_SMALL_NUMBER)
		{
			Curve->Reset();
		}
		else
		{
			for (float& Value : *Curve)
			{
				Value /= CurveTotal;
			}
		}
	}

	const FUAFPlannedAlignmentSteeringSettings& SteeringSettings = Settings->SteeringSettings;
	const float SteeringAngleThreshold = FMath::DegreesToRadians(SteeringSettings.AngleThreshold);

	if (Settings->bEnableSteering && SteeringSettings.bEnableSmoothing)
	{
		FilteredSteeringTarget = FQuat::Identity;
		TargetSmoothingState.Reset();
		FilteredSteeringTarget = UKismetMathLibrary::QuaternionSpringInterp(FilteredSteeringTarget, FQuat::Identity, TargetSmoothingState,
			SteeringSettings.SmoothStiffness, SteeringSettings.SmoothDamping, DeltaTime, 1.0f, 0.0f, true);
	}

	WarpedTrajectory.SetNum(NumFrames);

	// @todo: derive this from the translation over the first few frames, or from a setting
	const FVector MovementDirection = RootBoneTransform.GetRotation().GetRightVector();

	const FTransform InverseLastFrame = AnimTrajectory[NumFrames - 1].Inverse();
	FVector UnWarpedPreviousPosition = FVector::ZeroVector;
	FVector WarpedPreviousPosition = FVector::ZeroVector;

	// Translation warping + steering
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		const float SampleTime = ActualStartTime + FrameTime * FrameIndex;
		const FTransform TransformFromRoot = AnimTrajectory[FrameIndex] * StartingRootTransform;
		const FTransform TransformFromTarget = AnimTrajectory[FrameIndex] * InverseLastFrame * PlannedTargetTransform;

		const FVector OldPosition = TransformFromRoot.GetTranslation();
		const FVector UnWarpedDelta = OldPosition - UnWarpedPreviousPosition;
		UnWarpedPreviousPosition = OldPosition;

		FVector NewPosition;
		if (Settings->bSeparateTranslationCurves)
		{
			const float InMovementDirectionWeight = GetWeight(SampleTime, Settings->TranslationWarpingCurve_InMovementDirection);
			const float OutOfMovementDirectionWeight = GetWeight(SampleTime, Settings->TranslationWarpingCurve_OutOfMovementDirection);

			const FVector Delta = TransformFromTarget.GetTranslation() - OldPosition;
			const FVector InMovementDirectionDelta = MovementDirection * Delta.Dot(MovementDirection);
			const FVector OutOfMovementDirectionDelta = Delta - InMovementDirectionDelta;

			NewPosition = OldPosition + InMovementDirectionDelta * InMovementDirectionWeight + OutOfMovementDirectionDelta * OutOfMovementDirectionWeight;
		}
		else
		{
			const float Weight = GetWeight(SampleTime, Settings->TranslationWarpingCurve);
			NewPosition = FMath::Lerp(OldPosition, TransformFromTarget.GetTranslation(), Weight);
		}

		const FVector WarpedDelta = NewPosition - WarpedPreviousPosition;
		WarpedPreviousPosition = NewPosition;

		WarpedTrajectory[FrameIndex].SetTranslation(NewPosition);
		WarpedTrajectory[FrameIndex].SetRotation(TransformFromRoot.GetRotation());

		if (FrameIndex > 0 && Settings->bEnableSteering)
		{
			const FQuat OldRotation = TransformFromRoot.GetRotation();
			FQuat DirectionChange = FQuat::FindBetweenVectors(FVector(UnWarpedDelta.X, UnWarpedDelta.Y, 0.0), FVector(WarpedDelta.X, WarpedDelta.Y, 0.0));

			if (SteeringSettings.bEnableSmoothing)
			{
				if (DirectionChange.GetAngle() < SteeringAngleThreshold)
				{
					FilteredSteeringTarget = UKismetMathLibrary::QuaternionSpringInterp(FilteredSteeringTarget, DirectionChange, TargetSmoothingState,
						SteeringSettings.SmoothStiffness, SteeringSettings.SmoothDamping, DeltaTime, 1.0f, 0.0f, true);
				}

				WarpedTrajectory[FrameIndex].SetRotation(OldRotation * FilteredSteeringTarget);
			}
			else if (DirectionChange.GetAngle() < SteeringAngleThreshold)
			{
				WarpedTrajectory[FrameIndex].SetRotation(OldRotation * DirectionChange);
			}
		}
	}

	// Rotation warping
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		const float Weight = GetWeight(ActualStartTime + FrameTime * FrameIndex, Settings->RotationWarpingCurve);
		const FTransform TransformFromTarget = AnimTrajectory[FrameIndex] * InverseLastFrame * PlannedTargetTransform;
		WarpedTrajectory[FrameIndex].SetRotation(FQuat::Slerp(WarpedTrajectory[FrameIndex].GetRotation(), TransformFromTarget.GetRotation(), Weight));
	}

	return true;
}

void FUAFPlannedAlignmentWarpPostAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace PlannedAlignmentPrivate;

	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "CurrentTime", CurrentTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "SpanStartTime", SpanStartTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "SpanEndTime", SpanEndTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ActualStartTime", ActualStartTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RoundedEndTime", RoundedEndTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Planned", bPlanned);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Disabled", bDisabled);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootBoneTransform", FStructView::Make(RootBoneTransform));
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "PlannedTargetTransform", FStructView::Make(PlannedTargetTransform));

	if (Settings == nullptr || bDisabled)
	{
		return;
	}

	// Once the path has been played back to its end the source's root motion passes through untouched
	if (bPlanned && PreviousFrame >= WarpedTrajectory.Num() - 1)
	{
		return;
	}

	FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
	FPoseValueBundle& ValueBundle = InputRef->GetMutable();

	if (ValueBundle.IsEmpty())
	{
		return;
	}

	const FTypedSetSchema* AttributeTypedSet = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>();
	if (AttributeTypedSet == nullptr)
	{
		UE_LOGF(LogAnimNextWarping, Verbose, "FUAFPlannedAlignmentWarpPostAnimOp::EvaluateValues, AttributeTypedSet not found");
		return;
	}

	const FAttributeSetIndex SetIndex = AttributeTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
	if (!SetIndex)
	{
		UE_LOGF(LogAnimNextWarping, Verbose, "FUAFPlannedAlignmentWarpPostAnimOp::EvaluateValues, SetIndex for IAnimRootMotionProvider not found");
		return;
	}

	const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
	TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);
	if (Map == nullptr)
	{
		UE_LOGF(LogAnimNextWarping, Verbose, "FUAFPlannedAlignmentWarpPostAnimOp::EvaluateValues, Root motion attribute exists within our named set but isn't present in the output value bundle");
		return;
	}

	const UObject* VLogObject = Evaluator.GetHostObject();

	float Frame = 0.0f;
	if (!bPlanned)
	{
		if (!TryPlan(ValueBundle, Map->GetValue(SetIndex).Value, VLogObject))
		{
			return;
		}
		bPlanned = true;
	}
	else
	{
		Frame = (CurrentTime - ActualStartTime) / FrameTime;
	}

	const int32 LastFrame = WarpedTrajectory.Num() - 1;
	FTransform WorldTransform;
	if (Frame > LastFrame)
	{
		// Past the end of the path, continue with the source's unwarped motion from the sample past the window end
		const FTransform PostEndRootMotion = AnimTrajectory[LastFrame + 1].GetRelativeTransform(AnimTrajectory[LastFrame]);
		FTransform PostAlignmentRootMotion;
		PostAlignmentRootMotion.Blend(FTransform::Identity, PostEndRootMotion, FMath::Min(Frame - LastFrame, 1.0f));
		WorldTransform = PostAlignmentRootMotion * WarpedTrajectory.Last();
	}
	else
	{
		GetTransformForFrame(Frame, WarpedTrajectory, WorldTransform);
	}

	// On the planning frame the path starts where this frame's motion ends, so both modes measure from the current root
	FTransform RootMotionTransform;
	if (Settings->UpdateMode == EUAFPlannedAlignmentUpdateMode::World || Frame == 0.0f)
	{
		RootMotionTransform = WorldTransform.GetRelativeTransform(RootBoneTransform);
	}
	else
	{
		FTransform PreviousTransform;
		GetTransformForFrame(PreviousFrame, WarpedTrajectory, PreviousTransform);
		RootMotionTransform = WorldTransform.GetRelativeTransform(PreviousTransform);
	}

	Map->SetValue(SetIndex, FTransformAnimationAttribute{ RootMotionTransform });
	PreviousFrame = Frame;

#if ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
	if (FVisualLogger::IsRecording() && VLogObject != nullptr)
	{
		VLogTrajectories(VLogObject, WorldTransform);
	}
#endif // ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
}

void FUAFPlannedAlignmentWarpPostAnimOp::VLogTrajectories(const UObject* VLogObject, const FTransform& CurrentTargetTransform) const
{
#if ENABLE_VISUAL_LOG
	const int32 NumFrames = WarpedTrajectory.Num();

	// Unwarped trajectory relative to the starting transform
	FTransform PreviousTransform = AnimTrajectory[0] * StartingRootTransform;
	for (int32 FrameIndex = 1; FrameIndex < NumFrames; ++FrameIndex)
	{
		const FTransform TransformFromRoot = AnimTrajectory[FrameIndex] * StartingRootTransform;
		UE_VLOG_SEGMENT(VLogObject, "PlannedAlignment", Display, PreviousTransform.GetLocation(), TransformFromRoot.GetLocation(), FrameIndex % 2 == 0 ? FColor::Yellow : FColor::Red, TEXT(""));
		PreviousTransform = TransformFromRoot;
	}

	// Unwarped trajectory relative to the target transform
	const FTransform InverseLastFrame = AnimTrajectory[NumFrames - 1].Inverse();
	PreviousTransform = AnimTrajectory[0] * InverseLastFrame * PlannedTargetTransform;
	for (int32 FrameIndex = 1; FrameIndex < NumFrames; ++FrameIndex)
	{
		const FTransform TransformFromTarget = AnimTrajectory[FrameIndex] * InverseLastFrame * PlannedTargetTransform;
		UE_VLOG_SEGMENT(VLogObject, "PlannedAlignment", Display, PreviousTransform.GetLocation(), TransformFromTarget.GetLocation(), FrameIndex % 2 == 0 ? FColor::Yellow : FColor::Red, TEXT(""));
		PreviousTransform = TransformFromTarget;
	}

	// The warped trajectory
	for (int32 FrameIndex = 1; FrameIndex < NumFrames; ++FrameIndex)
	{
		UE_VLOG_SEGMENT(VLogObject, "PlannedAlignment", Display, WarpedTrajectory[FrameIndex - 1].GetLocation(), WarpedTrajectory[FrameIndex].GetLocation(), FrameIndex % 2 == 0 ? FColor::Green : FColor::Blue, TEXT(""));
	}

	UE_VLOG_SPHERE(VLogObject, "PlannedAlignment", Display, RootBoneTransform.GetLocation(), 1.0f, FColor::Green, TEXT(""));
	UE_VLOG_SPHERE(VLogObject, "PlannedAlignment", Display, CurrentTargetTransform.GetLocation(), 1.0f, FColor::Red, TEXT(""));
#endif // ENABLE_VISUAL_LOG
}

///////////////////////////////////////////////////////////
// FUAFPlannedAlignmentWarpAnimNode
FUAFPlannedAlignmentWarpAnimNode::FUAFPlannedAlignmentWarpAnimNode(FUAFAnimGraphUpdateContext& Context, const FUAFPlannedAlignmentWarpAnimNodeDesc& InData, const FUAFAnimNodePtr& Child)
	: FUAFModifierAnimNode(Context)
	, Data(InData)
{
	using namespace PlannedAlignmentPrivate;

	InitializeAs<FUAFPlannedAlignmentWarpAnimNode>(Context);
	InitializeModifier(Context, InData, Child);

	PostAnimOp.SetDebugOwner(this);
	SetPostAnimOp(&PostAnimOp);

	PostAnimOp.Settings = &Data.Settings;
	PostAnimOp.SpanStartTime = Data.SpanStartTime;
	PostAnimOp.SpanEndTime = Data.SpanEndTime;

	FUAFPoseAttributeRequestComponent* RequestComponent = GetCachedComponent<FUAFPoseAttributeRequestComponent>();
	if (RequestComponent == nullptr)
	{
		PostAnimOp.bDisabled = true;
		return;
	}

	// One root-motion delta per alignment frame across the whole span, plus one past the end for the motion that
	// continues after the path. Sample offsets are refreshed to the actual start time in PostUpdate.
	const int32 NumSamples = GetNumIntervals(Data.SpanStartTime, Data.SpanEndTime) + 1;
	bool bAllRequestsAdded = true;

	TrajectoryRequestHandles.Reserve(NumSamples);
	for (int32 SampleIndex = 1; SampleIndex <= NumSamples && bAllRequestsAdded; ++SampleIndex)
	{
		FInstancedStruct Request;
		Request.InitializeAs<FUAFRootMotionDeltaRequest>(MakeTrajectorySampleName(SampleIndex));
		FUAFRootMotionDeltaRequest& RootMotionRequest = Request.GetMutable<FUAFRootMotionDeltaRequest>();
		RootMotionRequest.SampleOffsetTime = SampleIndex * FrameTime;
		RootMotionRequest.Mode = EUAFPoseAttributeRequestMode::Add;

		const int64 Handle = RequestOwner.AddRequest(*RequestComponent, this, MoveTemp(Request));
		bAllRequestsAdded = Handle != INDEX_NONE;
		TrajectoryRequestHandles.Add(Handle);
	}

	if (bAllRequestsAdded && Data.Settings.AlignBoneLabel.LabelReference.LabelCollection != nullptr)
	{
		FInstancedStruct Request;
		Request.InitializeAs<FUAFBoneAttributeRequest>(AlignBoneName);
		FUAFBoneAttributeRequest& BoneRequest = Request.GetMutable<FUAFBoneAttributeRequest>();
		BoneRequest.SampleOffsetTime = FMath::Max(NumSamples - 1, 1) * FrameTime;
		BoneRequest.Mode = EUAFPoseAttributeRequestMode::Add;
		BoneRequest.BoneLabel = Data.Settings.AlignBoneLabel;
		AlignBoneRequestHandle = RequestOwner.AddRequest(*RequestComponent, this, MoveTemp(Request));
		bAllRequestsAdded = AlignBoneRequestHandle != INDEX_NONE;
	}

	if (!bAllRequestsAdded)
	{
		// Another planned alignment holds the request names; its results would be read as ours
		UE_LOGF(LogAnimNextWarping, Warning, "Planned Alignment Warp could not register its pose-attribute requests, most likely because another one is already active. Skipping this alignment.");
		RequestOwner.RemoveAll();
		TrajectoryRequestHandles.Reset();
		PostAnimOp.bDisabled = true;
		return;
	}

	PostAnimOp.NumRequestedSamples = TrajectoryRequestHandles.Num();
}

void FUAFPlannedAlignmentWarpAnimNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
{
	using namespace PlannedAlignmentPrivate;

	// Time comes from our child subtree's timeline (the injection chain nests us above the site's Base)
	const IUAFAnimNodeTimeline* Timeline = nullptr;
	if (const FUAFAnimNodePtr& Child = GetChild())
	{
		Timeline = Child->FindInterface<IUAFAnimNodeTimeline>();
	}
	if (!ensureMsgf(Timeline != nullptr, TEXT("Planned Alignment Warp injected above a subtree that exposes no timeline; warping requires one.")))
	{
		PostAnimOp.bDisabled = true;
		RequestOwner.RemoveAll();
		return;
	}

	FUAFAnimNodeTimelineState TimelineState;
	Timeline->GetTimelineState(TimelineState);

	FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
	const FUAFPlannedAlignmentWarpSettings& Settings = Data.Settings;

	PostAnimOp.CurrentTime = TimelineState.CurrentTime;
	PostAnimOp.DeltaTime = Context.GetUpdateDeltaTime();
	PostAnimOp.RootBoneTransform = GetRootTransformWorld(Context, GetCachedComponent<FUAFMeshTransformComponent>());

	if (bFirstUpdate)
	{
		bFirstUpdate = false;
		PostAnimOp.bDisabled |= Settings.Disable.GetValue(VariablesOwner);
	}

	// The requests are only needed until the path is planned
	const int32 NumIntervals = GetNumIntervals(TimelineState.CurrentTime, Data.SpanEndTime, PostAnimOp.NumRequestedSamples - 1);
	if (PostAnimOp.bDisabled || PostAnimOp.bPlanned || NumIntervals <= 0)
	{
		if (RequestOwner.HasRequests())
		{
			RequestOwner.RemoveAll();
		}
		return;
	}

	PostAnimOp.TargetTransform = Settings.TargetTransform.GetValue(VariablesOwner);

	FUAFPoseAttributeRequestComponent* RequestComponent = GetCachedComponent<FUAFPoseAttributeRequestComponent>();
	if (RequestComponent == nullptr)
	{
		return;
	}

	// Write-through: the shared payload updates in place, so the bound fulfiller reads the fresh offsets at eval this
	// frame. Samples beyond the rounded window end (a late start) are pinned to the last one the op reads.
	for (int32 HandleIndex = 0; HandleIndex < TrajectoryRequestHandles.Num(); ++HandleIndex)
	{
		const int32 SampleIndex = FMath::Min(HandleIndex + 1, NumIntervals + 1);
		RequestComponent->UpdateRequestSampleOffset(TrajectoryRequestHandles[HandleIndex], SampleIndex * FrameTime);
	}

	// Sampled at the rounded window end, matching the last in-window trajectory sample
	RequestComponent->UpdateRequestSampleOffset(AlignBoneRequestHandle, NumIntervals * FrameTime);
}

#if UAF_TRACE_ENABLED
FString FUAFPlannedAlignmentWarpAnimNode::GetDebugName() const
{
	static FString Name("Planned Alignment Warp");
	return Name;
}

UStruct* FUAFPlannedAlignmentWarpAnimNode::GetDebugStruct() const
{
	return FUAFPlannedAlignmentWarpAnimNodeDesc::StaticStruct();
}
#endif

FUAFAnimNodePtr FUAFPlannedAlignmentWarpAnimNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFPlannedAlignmentWarpAnimNode>(Context, *this);
}

FUAFAnimNodePtr FUAFPlannedAlignmentWarpInjectedModifierDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child) const
{
	return MakeAnimNode<FUAFPlannedAlignmentWarpAnimNode>(Context, Desc, Child);
}

UUAFPlannedAlignmentWarpNotifyState::UUAFPlannedAlignmentWarpNotifyState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

TInstancedStruct<FUAFNotifyInjectedModifierDesc> UUAFPlannedAlignmentWarpNotifyState::MakeModifierNodeDesc(const FUAFNotifyPayload& InPayload) const
{
	TInstancedStruct<FUAFNotifyInjectedModifierDesc> Desc;
	Desc.InitializeAs<FUAFPlannedAlignmentWarpInjectedModifierDesc>();
	FUAFPlannedAlignmentWarpAnimNodeDesc& AlignmentDesc = Desc.GetMutable<FUAFPlannedAlignmentWarpInjectedModifierDesc>().Desc;
	AlignmentDesc.SpanStartTime = InPayload.GetNotifyStartTime();
	AlignmentDesc.SpanEndTime = InPayload.GetNotifyStartTime() + InPayload.GetNotifyTotalDuration();
	AlignmentDesc.Settings = Settings;
	return Desc;
}

} // namespace UE::UAF
