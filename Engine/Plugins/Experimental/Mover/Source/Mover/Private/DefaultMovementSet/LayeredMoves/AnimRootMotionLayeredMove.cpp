// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "DefaultMovementSet/AnimRootMotionSimDrivenUtils.h"
#include "DefaultMovementSet/MovementModifiers/AnimRootMotionModifier.h"
#include "MoverComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverTypes.h"
#include "MoverLog.h"
#include "DefaultMovementSet/MoverMontageSimulationTypes.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MotionWarpingComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimRootMotionLayeredMove)

UE_DEFINE_GAMEPLAY_TAG_COMMENT(Mover_AnimRootMotion_Montage, "Mover.AnimRootMotion.Montage", "Signifies an association with root motion that comes via a montage");

#if !UE_BUILD_SHIPPING
FAutoConsoleVariable CVarLogAnimRootMotionSteps(
	TEXT("mover.debug.LogAnimRootMotionSteps"),
	false,
	TEXT("Whether to log detailed information about anim root motion layered moves. 0: Disable, 1: Enable"),
	ECVF_Cheat);
#endif	// !UE_BUILD_SHIPPING


// ----------------------------------------------------------------------------
// FLayeredMove_AnimRootMotion
// ----------------------------------------------------------------------------

FLayeredMove_AnimRootMotion::FLayeredMove_AnimRootMotion()
{
	DurationMs = 0.f;
	MixMode = EMoveMixMode::OverrideAll;
}

bool FLayeredMove_AnimRootMotion::GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove)
{
	const FMoverTickStartData& SimState = Params.StartState;
	const FMoverTimeStep& TimeStep = Params.TimeStep;
	const UMoverComponent* MoverComp = Cast<UMoverComponent>(Params.SimContext.SimulationOwner);
	if (!MoverComp)
	{
		// Root motion is sampled through the component, so without one this move can never contribute. End it
		// rather than leaving it active for the remainder of its duration.
		DurationMs = 0.f;
		return false;
	}

	float MeshMontagePos = -1.f;
	// Stop this move if the montage is no longer playing on the mesh
	if (!TimeStep.bIsResimulating)
	{
		bool bIsMontageStillPlaying = false;

		if (const USkeletalMeshComponent* MeshComp = Cast<USkeletalMeshComponent>(MoverComp->GetPrimaryVisualComponent()))
		{
			if (const UAnimInstance* MeshAnimInstance = MeshComp->GetAnimInstance())
			{
				bIsMontageStillPlaying = MontageState.Montage && MeshAnimInstance->Montage_IsPlaying(MontageState.Montage);
				if (bIsMontageStillPlaying)
				{
					MeshMontagePos = MeshAnimInstance->Montage_GetPosition(MontageState.Montage);
				}
			}
		}

		if (!bIsMontageStillPlaying)
		{
			DurationMs = 0.f;
			return false;
		}
	}

	const float DeltaSeconds = TimeStep.StepMs / 1000.f;

	const FMoverDefaultSyncState* SyncState = SimState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();

	if (SyncState == nullptr)
	{
		return false;
	}

	// First pass simply samples based on the duration. For long animations, this has the potential to diverge.
	// Future improvements could include:
	//     - speeding up or slowing down slightly to match the associated montage instance
	//     - detecting if the montage instance is interrupted and attempting to interrupt and scheduling this move to end at the same sim time
	const float MontageRateScale = (MontageState.Montage ? MontageState.Montage->RateScale : 1.0f);

	// Note that Montage 'position' equates to seconds when PlayRate is 1
	const double SecondsSinceMontageStarted = (TimeStep.BaseSimTimeMs - StartSimTimeMs) / 1000.0;
	const double ScaledSecondsSinceMontageStarted = SecondsSinceMontageStarted * MontageState.PlayRate * MontageRateScale;

	const float ExtractionStartPosition = MontageState.StartingMontagePosition + ScaledSecondsSinceMontageStarted;
	const float ExtractionEndPosition   = ExtractionStartPosition + (DeltaSeconds * MontageState.PlayRate * MontageRateScale);

	// Read the local transform directly from the montage
	const FTransform LocalRootMotion = MontageState.Montage ? UMotionWarpingUtilities::ExtractRootMotionFromAnimation(MontageState.Montage, ExtractionStartPosition, ExtractionEndPosition) : FTransform::Identity;

	FMotionWarpingUpdateContext WarpingContext;
	WarpingContext.Animation = MontageState.Montage;
	WarpingContext.CurrentPosition = ExtractionEndPosition;
	WarpingContext.PreviousPosition = ExtractionStartPosition;
	WarpingContext.PlayRate = MontageState.PlayRate * MontageRateScale;
	WarpingContext.Weight = 1.f;

	// Note that we're forcing the use of the sync state's actor transform data. This is necessary when the movement simulation
	// is running ahead of the actor's visual representation and may be rotated differently, such as in an async physics sim.
	const FTransform SimActorTransform = FTransform(SyncState->GetOrientation_WorldSpace().Quaternion(), SyncState->GetLocation_WorldSpace());
	const FTransform WorldSpaceRootMotion = MoverComp->ConvertLocalRootMotionToWorld(LocalRootMotion, DeltaSeconds, &SimActorTransform, &WarpingContext);

	OutProposedMove = FProposedMove();
	OutProposedMove.MixMode = MixMode;

	// Convert the transform into linear and angular velocities
	if (DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		OutProposedMove.LinearVelocity    = WorldSpaceRootMotion.GetTranslation() / DeltaSeconds;
		const FQuat ShortestArcRootRotation = WorldSpaceRootMotion.GetRotation().GetShortestArcWith(FQuat::Identity);
		OutProposedMove.AngularVelocityDegrees   = FMath::RadiansToDegrees(ShortestArcRootRotation.ToRotationVector() / DeltaSeconds);
	}

	MontageState.CurrentPosition = ExtractionEndPosition;

#if !UE_BUILD_SHIPPING
	UE_CLOGF(CVarLogAnimRootMotionSteps->GetBool(), LogMover, Log, "AnimRootMotion. SimF %i / SimT %.1f (Resim? %i) (dt %.3f) Range [%.3f, %.3f] => LocalT: %ls (WST: %ls)  Vel: %.3f  MntPos: %.3f",
	        TimeStep.ServerFrame, TimeStep.BaseSimTimeMs, TimeStep.bIsResimulating, DeltaSeconds, ExtractionStartPosition, ExtractionEndPosition,
	        *LocalRootMotion.GetTranslation().ToString(), *WorldSpaceRootMotion.GetTranslation().ToString(), OutProposedMove.LinearVelocity.Length(), MeshMontagePos);
#endif // !UE_BUILD_SHIPPING

	return true;
}

bool FLayeredMove_AnimRootMotion::HasGameplayTag(FGameplayTag TagToFind, bool bExactMatch) const
{
	static const FGameplayTag MontageAttributeTag = Mover_AnimRootMotion_Montage.GetTag();
	const bool bFoundMatch = bExactMatch ? MontageAttributeTag.MatchesTagExact(TagToFind) : MontageAttributeTag.MatchesTag(TagToFind);

	return bFoundMatch || Super::HasGameplayTag(TagToFind, bExactMatch);
}

FLayeredMoveBase* FLayeredMove_AnimRootMotion::Clone() const
{
	FLayeredMove_AnimRootMotion* CopyPtr = new FLayeredMove_AnimRootMotion(*this);
	return CopyPtr;
}

void FLayeredMove_AnimRootMotion::NetSerialize(FArchive& Ar)
{
	Super::NetSerialize(Ar);

	MontageState.NetSerialize(Ar);
}

UScriptStruct* FLayeredMove_AnimRootMotion::GetScriptStruct() const
{
	return FLayeredMove_AnimRootMotion::StaticStruct();
}

FString FLayeredMove_AnimRootMotion::ToSimpleString() const
{
	return FString::Printf(TEXT("AnimRootMotion"));
}

void FLayeredMove_AnimRootMotion::AddReferencedObjects(class FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(Collector);
}

FMoverAnimMontageState FLayeredMove_AnimRootMotion::GetMontageState() const
{
	return MontageState;
}


// ----------------------------------------------------------------------------
// FLayeredMove_AnimRootMotion_SimDriven
// ----------------------------------------------------------------------------

namespace UE::Mover::AnimRootMotionSimDriven::Private
{
	FAnimRootMotionSimDrivenProgress GetSimDrivenProgress(const FLayeredMove_AnimRootMotion_SimDriven& Move)
	{
		FAnimRootMotionSimDrivenProgress Progress;
		Progress.bShouldBlendOut = Move.bShouldBlendOut;
		Progress.bIsFinished = Move.bIsFinished;
		Progress.BlendOutServerFrame = Move.BlendOutServerFrame;
		Progress.FinishServerFrame = Move.FinishServerFrame;
		return Progress;
	}

	void SetSimDrivenProgress(FLayeredMove_AnimRootMotion_SimDriven& Move, const FAnimRootMotionSimDrivenProgress& Progress)
	{
		Move.bShouldBlendOut = Progress.bShouldBlendOut;
		Move.bIsFinished = Progress.bIsFinished;
		Move.BlendOutServerFrame = Progress.BlendOutServerFrame;
		Move.FinishServerFrame = Progress.FinishServerFrame;
	}
}

void FLayeredMove_AnimRootMotion_SimDriven::OnStart_Async(UMoverBlackboard* SimBlackboard, const FMoverTime& SimTime)
{
	StartMoverTime = SimTime;
}

bool FLayeredMove_AnimRootMotion_SimDriven::GenerateMove_Async(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, UMoverBlackboard* SimBlackboard, FProposedMove& OutProposedMove)
{
	// In async we cannot poll the AnimInstance. Instead, bIsFinished tracks when we have
	// detected that the montage position reached the end of a non-looping montage.
	if (!TimeStep.bIsResimulating && bIsFinished)
	{
		DurationMs = 0.f;
		return false;
	}

	const float DeltaSeconds = TimeStep.StepMs * 0.001f;

	const FMoverDefaultSyncState* SyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();

	if (SyncState == nullptr)
	{
		return false;
	}

	if (!MontageState.Montage)
	{
		return false;
	}

	// Compute elapsed simulation time since the montage started using frame-based arithmetic
	// when possible. Note that Montage 'position' equates to seconds when PlayRate is 1.
	const float MontageRateScale = (MontageState.Montage ? MontageState.Montage->RateScale : 1.0f);

	const double SecondsSinceMontageStarted = StartMoverTime.ElapsedSecondsTo(TimeStep.ToStartTime(), TimeStep.StepMs * 0.001);
	const double ScaledSecondsSinceMontageStarted = SecondsSinceMontageStarted * MontageState.PlayRate * MontageRateScale;

	const float ExtractionStartPosition = MontageState.StartingMontagePosition + ScaledSecondsSinceMontageStarted;
	const float ExtractionEndPosition = ExtractionStartPosition + (DeltaSeconds * MontageState.PlayRate * MontageRateScale);

	// Note that we're forcing the use of the sync state's actor transform data. This is necessary when the movement simulation
	// is running ahead of the actor's visual representation and may be rotated differently, such as in an async physics sim.
	const FTransform SimActorTransform = FTransform(SyncState->GetOrientation_WorldSpace().Quaternion(), SyncState->GetLocation_WorldSpace());

	FTransform LocalRootMotion;
	const FTransform WorldSpaceRootMotion = UE::Mover::AnimRootMotionSimDriven::ExtractWorldRootMotion(MontageState, ExtractionStartPosition, ExtractionEndPosition,
		SimActorTransform, SimBlackboard, LocalRootMotion);

	OutProposedMove = FProposedMove();
	OutProposedMove.MixMode = MixMode;

	// Convert the transform into linear and angular velocities
	if (DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		OutProposedMove.LinearVelocity = WorldSpaceRootMotion.GetTranslation() / DeltaSeconds;
		const FQuat ShortestArcRootRotation = WorldSpaceRootMotion.GetRotation().GetShortestArcWith(FQuat::Identity);
		OutProposedMove.AngularVelocityDegrees = FMath::RadiansToDegrees(ShortestArcRootRotation.ToRotationVector() / DeltaSeconds);
	}

	FAnimRootMotionSimDrivenProgress Progress = UE::Mover::AnimRootMotionSimDriven::Private::GetSimDrivenProgress(*this);
	MontageState.CurrentPosition = UE::Mover::AnimRootMotionSimDriven::UpdateProgress(MontageState, ExtractionEndPosition, TimeStep, StartSimTimeMs, DurationMs, Progress);
	UE::Mover::AnimRootMotionSimDriven::Private::SetSimDrivenProgress(*this, Progress);

	if (bShouldBlendOut)
	{
		OutProposedMove.MixMode = EMoveMixMode::OverrideAllExceptVerticalVelocity;
	}

#if !UE_BUILD_SHIPPING
	UE_CLOGF(CVarLogAnimRootMotionSteps->GetBool(), LogMover, Log, "AnimRootMotion_SimDriven. SimF %i (dt %.3f) Range [%.3f, %.3f] => LocalT: %ls (WST: %ls)  Vel: %.3f",
		TimeStep.ServerFrame, DeltaSeconds, ExtractionStartPosition, ExtractionEndPosition,
		*LocalRootMotion.GetTranslation().ToString(), *WorldSpaceRootMotion.GetTranslation().ToString(), OutProposedMove.LinearVelocity.Length());
#endif // !UE_BUILD_SHIPPING

	return true;
}

FLayeredMoveBase* FLayeredMove_AnimRootMotion_SimDriven::Clone() const
{
	FLayeredMove_AnimRootMotion_SimDriven* CopyPtr = new FLayeredMove_AnimRootMotion_SimDriven(*this);
	return CopyPtr;
}

void FLayeredMove_AnimRootMotion_SimDriven::NetSerialize(FArchive& Ar)
{
	Super::NetSerialize(Ar);

	FAnimRootMotionSimDrivenProgress Progress = UE::Mover::AnimRootMotionSimDriven::Private::GetSimDrivenProgress(*this);
	Progress.NetSerialize(Ar);
	UE::Mover::AnimRootMotionSimDriven::Private::SetSimDrivenProgress(*this, Progress);

	// Serialize StartMoverTime so that GenerateMove_Async can compute ElapsedSecondsTo correctly
	// after a server correction. TimeMs is already covered by the base-class StartSimTimeMs field;
	// only FrameCount needs to travel separately (4 bytes). On load, TimeMs is taken from
	// StartSimTimeMs to keep both fields in sync without redundant wire cost.
	// Without this, StartMoverTime stays at its USTRUCT default {FrameCount=INDEX_NONE, TimeMs=-1.0}
	// after deserialization, causing ElapsedSecondsTo to return ~CurrentSessionTimeSeconds and
	// ExtractionStartPosition to overshoot PlayLength on the first resim substep, immediately
	// setting bIsFinished = true and hard-killing the move.
	Ar << StartMoverTime.FrameCount;
	if (Ar.IsLoading())
	{
		StartMoverTime.TimeMs = StartSimTimeMs;
	}
}

UScriptStruct* FLayeredMove_AnimRootMotion_SimDriven::GetScriptStruct() const
{
	return FLayeredMove_AnimRootMotion_SimDriven::StaticStruct();
}

FString FLayeredMove_AnimRootMotion_SimDriven::ToSimpleString() const
{
	return FString::Printf(TEXT("AnimRootMotion_SimDriven"));
}

void FLayeredMove_AnimRootMotion_SimDriven::AppendMontageOutputEntry(TArray<FMoverSimDrivenMontageEntry>& OutEntries, const FMoverTimeStep& TimeStep) const
{
	OutEntries.Add(UE::Mover::AnimRootMotionSimDriven::MakeMontageOutputEntry(MontageState, UE::Mover::AnimRootMotionSimDriven::Private::GetSimDrivenProgress(*this), StartMoverTime.TimeMs, TimeStep));
}
