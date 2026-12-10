// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/AnimRootMotionSimDrivenUtils.h"
#include "AnimNotifyState_MotionWarping.h"
#include "Animation/AnimMontage.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionWarpingTypes.h"
#include "DefaultMovementSet/LayeredMoves/MontageStateProvider.h"
#include "DefaultMovementSet/MovementModifiers/AnimRootMotionModifier.h"
#include "DefaultMovementSet/MoverMontageSimulationTypes.h"
#include "MotionWarpingComponent.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "RootMotionModifier_SkewWarp.h"

FTransform UE::Mover::AnimRootMotionSimDriven::ExtractWorldRootMotion(const FMoverAnimMontageState& MontageState, float ExtractionStartPosition, float ExtractionEndPosition,
	const FTransform& SimActorTransform, const UMoverBlackboard* SimBlackboard, FTransform& OutLocalRootMotion)
{
	// Read the local transform directly from the montage. Warping modifies it in place.
	FTransform LocalRootMotion = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(MontageState.Montage, ExtractionStartPosition, ExtractionEndPosition);

	// Adaptation of UCharacterMovementComponent::ConvertLocalRootMotionToWorld.
	// Root motion extracted from the montage is in mesh-component-local space. To convert it to world
	// space we need the component-to-world transform, which is:
	//   ComponentTransform = PrimaryVisualComponentRelativeTransform * SimActorTransform
	// where PrimaryVisualComponentRelativeTransform is the mesh component's fixed offset relative to
	// the actor root (equivalent to BaseVisualComponentTransform on UMoverComponent), marshalled from
	// the game thread via FChaosMoverSimulationDefaultInputs and written to the blackboard each substep.
	FTransform PrimaryVisualCompRelativeTransform = FTransform::Identity;
	if (SimBlackboard)
	{
		SimBlackboard->TryGet(AnimRootMotionBlackboard::LastPrimaryVisualComponentRelativeTransform, PrimaryVisualCompRelativeTransform);
	}
	const FTransform ComponentTransform = PrimaryVisualCompRelativeTransform * SimActorTransform;

	// Apply motion warping: skew-warp the local root motion translation toward any active warp targets.
	// Warp targets are snapshotted from UMotionWarpingComponent each frame by the backend and written
	// to the blackboard by ChaosMoverStateMachine: no game-thread UObjects are touched here.
	// We read WarpTargetName from the animation notify's modifier (a stable, read-only asset sub-object).
	TArray<FMoverResolvedWarpTarget> ResolvedWarpTargets;
	if (SimBlackboard)
	{
		SimBlackboard->TryGet(AnimRootMotionBlackboard::LastResolvedMotionWarpTargets, ResolvedWarpTargets);
	}
	if (!ResolvedWarpTargets.IsEmpty() && MontageState.Montage && !LocalRootMotion.GetTranslation().IsNearlyZero())
	{
		TArray<FMotionWarpingWindowData> WarpWindows;
		UMotionWarpingUtilities::GetMotionWarpingWindowsFromAnimation(MontageState.Montage, WarpWindows);

		for (const FMotionWarpingWindowData& Window : WarpWindows)
		{
			// Skip if the current frame is entirely outside this warp window
			if (ExtractionStartPosition >= Window.EndTime || ExtractionEndPosition <= Window.StartTime)
			{
				continue;
			}

			// Resolve the warp target name from the notify's root motion modifier.
			// AnimNotifyState and its instanced modifier are stable asset sub-objects: safe to read on a worker thread.
			FName WarpTargetName = NAME_None;
			if (Window.AnimNotify && Window.AnimNotify->RootMotionModifier)
			{
				if (const URootMotionModifier_Warp* WarpModifier = Cast<URootMotionModifier_Warp>(Window.AnimNotify->RootMotionModifier))
				{
					WarpTargetName = WarpModifier->WarpTargetName;
				}
			}
			if (WarpTargetName.IsNone())
			{
				continue;
			}

			// Look up the GT-snapshotted target
			const FMoverResolvedWarpTarget* ResolvedTarget = ResolvedWarpTargets.FindByPredicate(
				[&WarpTargetName](const FMoverResolvedWarpTarget& T) { return T.Name == WarpTargetName; });
			if (!ResolvedTarget)
			{
				continue;
			}

			// Total remaining root motion from the substep start to the window end. Matches RootMotionTotal
			// in URootMotionModifier_SkewWarp::ProcessRootMotion.
			const FTransform TotalRootMotion = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(
				MontageState.Montage, ExtractionStartPosition, Window.EndTime);
			const FVector TotalTranslation = TotalRootMotion.GetTranslation();

			if (!TotalTranslation.IsNearlyZero())
			{
				// Convert the world-space warp target location into mesh-component local space:
				// the same space in which LocalRootMotion is expressed.
				const FVector LocalTargetLocation = ComponentTransform.InverseTransformPositionNoScale(ResolvedTarget->Location);

				// Mirrors URootMotionModifier_SkewWarp::ProcessRootMotion: clamp delta to the window boundary
				// and accumulate post-window remainder as unwarped PostWarpingWindowRootMotion. Without clamping,
				// when the substep straddles the window end InWarpingWindowRootMotion > TotalTranslation, which
				// inflates ProjectedScale in WarpTranslation and produces arbitrarily large output translations.
				// When straddling, InWarpingWindowRootMotion == TotalTranslation so we reuse that result directly.
				const bool bStraddles = ExtractionEndPosition > Window.EndTime;
				const FVector InWarpingWindowRootMotion = bStraddles ? TotalTranslation : LocalRootMotion.GetTranslation();
				const FVector PostWarpingWindowRootMotion = bStraddles
					? UMotionWarpingUtilities::ExtractRootMotionFromAnimation(MontageState.Montage, Window.EndTime, ExtractionEndPosition).GetTranslation()
					: FVector::ZeroVector;

				// WarpTranslation is a public static on URootMotionModifier_SkewWarp: no instance needed.
				const FVector WarpedTranslation = URootMotionModifier_SkewWarp::WarpTranslation(
					FTransform::Identity, InWarpingWindowRootMotion, TotalTranslation, LocalTargetLocation)
					+ PostWarpingWindowRootMotion;

				// Intentional stomp: matches UMotionWarpingComponent's last-modifier-wins behavior. Each modifier in
				// UMotionWarpingComponent independently re-extracts InWarpingWindowRootMotion from the montage and
				// overwrites the result via SetTranslation, so if two windows overlap the last one wins.
				// InWarpingWindowRootMotion above is likewise extracted fresh from the montage each iteration,
				// not from the previous window's warped output.
				LocalRootMotion.SetTranslation(WarpedTranslation);
			}
		}
	}

	const FTransform ActorToWorld = SimActorTransform;
	const FTransform ActorToComponent = ActorToWorld.GetRelativeTransform(ComponentTransform);
	const FTransform NewComponentToWorld = LocalRootMotion * ComponentTransform;
	const FTransform NewActorTransform = ActorToComponent * NewComponentToWorld;
	const FVector DeltaWorldTranslation = NewActorTransform.GetTranslation() - ActorToWorld.GetTranslation();
	const FQuat NewWorldRotation = ComponentTransform.GetRotation() * LocalRootMotion.GetRotation();
	const FQuat DeltaWorldRotation = NewWorldRotation * ComponentTransform.GetRotation().Inverse();

	OutLocalRootMotion = LocalRootMotion;
	return FTransform(DeltaWorldRotation, DeltaWorldTranslation);
}

float UE::Mover::AnimRootMotionSimDriven::UpdateProgress(const FMoverAnimMontageState& MontageState, float ExtractionEndPosition, const FMoverTimeStep& TimeStep, double StartSimTimeMs,
	double DurationMs, FAnimRootMotionSimDrivenProgress& InOutProgress)
{
	// Clamp the end position to the valid montage range so that on the final substep we do not
	// write a position past the end of the asset into MontageState (which the GT would then use
	// as a start position when reconstructing the montage on a sim proxy).
	const float PlayLength = MontageState.Montage ? MontageState.Montage->GetPlayLength() : 0.f;
	const float ClampedEndPosition = (MontageState.PlayRate >= 0.f)
		? FMath::Min(ExtractionEndPosition, PlayLength)
		: FMath::Max(ExtractionEndPosition, 0.f);

	// Blend-out and finish detection: direction-aware. Skipped when auto blend-out is disabled.
	if (MontageState.bEnableAutoBlendOut && MontageState.Montage)
	{
		if (MontageState.PlayRate >= 0.f)
		{
			// Forward playback: position increases toward PlayLength
			if (!InOutProgress.bShouldBlendOut && MontageState.BlendOutTimeSeconds > 0.f)
			{
				const float TriggerPos = PlayLength - MontageState.BlendOutTimeSeconds;
				if (ClampedEndPosition >= TriggerPos)
				{
					InOutProgress.bShouldBlendOut = true;
					InOutProgress.BlendOutServerFrame = TimeStep.ServerFrame;
				}
			}
			if (!InOutProgress.bIsFinished && ClampedEndPosition >= PlayLength)
			{
				InOutProgress.bIsFinished = true;
				InOutProgress.FinishServerFrame = TimeStep.ServerFrame;
			}
		}
		else
		{
			// Reverse playback: position decreases toward 0
			if (!InOutProgress.bShouldBlendOut && MontageState.BlendOutTimeSeconds > 0.f)
			{
				const float TriggerPos = MontageState.BlendOutTimeSeconds;
				if (ClampedEndPosition <= TriggerPos)
				{
					InOutProgress.bShouldBlendOut = true;
					InOutProgress.BlendOutServerFrame = TimeStep.ServerFrame;
				}
			}
			if (!InOutProgress.bIsFinished && ClampedEndPosition <= 0.f)
			{
				InOutProgress.bIsFinished = true;
				InOutProgress.FinishServerFrame = TimeStep.ServerFrame;
			}
		}
	}

	// Duration-based expiry: sets blend-out and finish flags even when bEnableAutoBlendOut is false.
	// Without this, the move or activation is retired before bShouldBlendOut is ever set, causing the
	// game thread to hard-stop the montage instead of blending it out. Sticky-flag guards make this a
	// no-op when the position-based path above already fired.
	if (DurationMs >= 0.0 && MontageState.Montage)
	{
		const double StepEndTimeMs = TimeStep.BaseSimTimeMs + TimeStep.StepMs;
		const double MoveEndTimeMs = StartSimTimeMs + DurationMs;

		if (!InOutProgress.bShouldBlendOut && MontageState.BlendOutTimeSeconds > 0.f
			&& StepEndTimeMs >= MoveEndTimeMs - MontageState.BlendOutTimeSeconds * 1000.0)
		{
			InOutProgress.bShouldBlendOut = true;
			InOutProgress.BlendOutServerFrame = TimeStep.ServerFrame;
		}
		if (!InOutProgress.bIsFinished && StepEndTimeMs >= MoveEndTimeMs)
		{
			InOutProgress.bIsFinished = true;
			InOutProgress.FinishServerFrame = TimeStep.ServerFrame;
		}
	}

	return ClampedEndPosition;
}

FMoverSimDrivenMontageEntry UE::Mover::AnimRootMotionSimDriven::MakeMontageOutputEntry(const FMoverAnimMontageState& MontageState, const FAnimRootMotionSimDrivenProgress& Progress,
	double StartTimeMs, const FMoverTimeStep& TimeStep)
{
	FMoverSimDrivenMontageEntry Entry;
	Entry.Montage             = MontageState.Montage;
	Entry.CurrentPosition     = MontageState.CurrentPosition;
	Entry.PlayRate            = MontageState.PlayRate;
	Entry.bShouldBlendOut     = Progress.bShouldBlendOut;
	Entry.BlendOutTimeSeconds = MontageState.BlendOutTimeSeconds;
	Entry.bIsFinished         = Progress.bIsFinished;
	// Reconstruct ms thresholds for FMoverSimDrivenMontageData::Interpolate from the stored server frames.
	// Not triggered: -1 (never fires). Triggered this substep: substep end time (fires at exact crossing).
	// Triggered a previous substep: 0 (always satisfies the >= condition).
	const float EndOfStepSimTimeMs = TimeStep.BaseSimTimeMs + TimeStep.StepMs;
	Entry.FrameSimTimeMs    = EndOfStepSimTimeMs;
	Entry.StartSimTimeMs    = (float)StartTimeMs;
	Entry.BlendOutSimTimeMs = Progress.bShouldBlendOut ? (Progress.BlendOutServerFrame == TimeStep.ServerFrame ? EndOfStepSimTimeMs : 0.f) : -1.f;
	Entry.FinishSimTimeMs   = Progress.bIsFinished     ? (Progress.FinishServerFrame   == TimeStep.ServerFrame ? EndOfStepSimTimeMs : 0.f) : -1.f;
#if !UE_BUILD_SHIPPING
	Entry.Debug_MontageName = MontageState.Debug_MontageName;
#endif
	return Entry;
}
