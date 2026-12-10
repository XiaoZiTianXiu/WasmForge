// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/AnimRootMotionModifier.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "DefaultMovementSet/AnimRootMotionSimDrivenUtils.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionConsumerLayeredMove.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "DefaultMovementSet/MoverMontageSimulationTypes.h"
#include "MotionWarpingComponent.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "MoverLog.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimRootMotionModifier)

FAnimRootMotionModifierData::FAnimRootMotionModifierData()
{
	MoveSettings.MixMode = EMoveMixMode::OverrideAll;
}

bool FAnimRootMotionModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// CurrentPosition isn't compared: it's derived each substep from the start time and these fields, so it adds nothing to them.
	// The base comparison checked the script struct, so Other is of this type.
	const FAnimRootMotionModifierData& OtherData = static_cast<const FAnimRootMotionModifierData&>(Other);
	return MoveSettings == OtherData.MoveSettings
		&& MontageState.Montage == OtherData.MontageState.Montage
		&& MontageState.StartingMontagePosition == OtherData.MontageState.StartingMontagePosition
		&& MontageState.PlayRate == OtherData.MontageState.PlayRate
		&& MontageState.BlendOutTimeSeconds == OtherData.MontageState.BlendOutTimeSeconds
		&& MontageState.bEnableAutoBlendOut == OtherData.MontageState.bEnableAutoBlendOut;
}

void FAnimRootMotionModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);

	MontageState.NetSerialize(Ar);
}

void FAnimRootMotionModifierData::AddReferencedObjects(FReferenceCollector& Collector) const
{
	// The collector may clear the reference, which this const override can't otherwise allow.
	Collector.AddReferencedObject(const_cast<TObjectPtr<UAnimMontage>&>(MontageState.Montage));
}

UAnimRootMotionModifierLogic::UAnimRootMotionModifierLogic()
{
	SetInstancedDataType(FAnimRootMotionModifierData::StaticStruct());
}

void UAnimRootMotionModifierLogic::GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const
{
	InOutTags.AddTag(Mover_AnimRootMotion_Montage);
}

bool UAnimRootMotionModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	FAnimRootMotionModifierData& Data = AccessExecutionData<FAnimRootMotionModifierData>();
	FMoverAnimMontageState& MontageState = Data.MontageState;
	const FMoverTimeStep& TimeStep = Params.TimeStep;

	const UMoverComponent* MoverComp = Cast<UMoverComponent>(Params.SimContext.SimulationOwner);
	if (!MoverComp)
	{
		// Root motion is sampled through the component, so without one this activation can never contribute. End it rather than
		// leaving it active for the remainder of its duration.
		Data.DurationMs = 0.0;
		return false;
	}

	float MeshMontagePos = -1.f;

	// End the activation if the montage is no longer playing on the mesh. A resimulation replays the past, so it doesn't check.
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
			Data.DurationMs = 0.0;
			return false;
		}
	}

	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		return false;
	}

	const float DeltaSeconds = TimeStep.StepMs / 1000.f;

	// Sampled from the time since the activation started, as the layered move does. For long animations this can drift from the
	// montage instance playing on the mesh.
	const float MontageRateScale = (MontageState.Montage ? MontageState.Montage->RateScale : 1.0f);

	// Montage 'position' equates to seconds when PlayRate is 1
	const double SecondsSinceMontageStarted = (TimeStep.BaseSimTimeMs - Data.StartSimTimeMs) / 1000.0;
	const double ScaledSecondsSinceMontageStarted = SecondsSinceMontageStarted * MontageState.PlayRate * MontageRateScale;

	const float ExtractionStartPosition = MontageState.StartingMontagePosition + ScaledSecondsSinceMontageStarted;
	const float ExtractionEndPosition = ExtractionStartPosition + (DeltaSeconds * MontageState.PlayRate * MontageRateScale);

	const FTransform LocalRootMotion = MontageState.Montage
		? UMotionWarpingUtilities::ExtractRootMotionFromAnimation(MontageState.Montage, ExtractionStartPosition, ExtractionEndPosition)
		: FTransform::Identity;

	// DeltaSeconds lets Motion Warping tell this step's playback from a jump in montage position, which it treats as leaving a warp window.
	FMotionWarpingUpdateContext WarpingContext;
	WarpingContext.Animation = MontageState.Montage;
	WarpingContext.CurrentPosition = ExtractionEndPosition;
	WarpingContext.PreviousPosition = ExtractionStartPosition;
	WarpingContext.PlayRate = MontageState.PlayRate * MontageRateScale;
	WarpingContext.Weight = 1.f;
	WarpingContext.DeltaSeconds = DeltaSeconds;

	// Converted with the sync state's transform rather than the actor's, which can lag behind the simulation or be rotated
	// differently from it (for example in an async physics simulation).
	const FTransform SimActorTransform = FTransform(SyncState->GetOrientation_WorldSpace().Quaternion(), SyncState->GetLocation_WorldSpace());
	const FTransform WorldSpaceRootMotion = MoverComp->ConvertLocalRootMotionToWorld(LocalRootMotion, DeltaSeconds, &SimActorTransform, &WarpingContext);

	OutProposedMove.MixMode = Data.MoveSettings.MixMode;

	if (DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		OutProposedMove.LinearVelocity = WorldSpaceRootMotion.GetTranslation() / DeltaSeconds;
		const FQuat ShortestArcRootRotation = WorldSpaceRootMotion.GetRotation().GetShortestArcWith(FQuat::Identity);
		OutProposedMove.AngularVelocityDegrees = FMath::RadiansToDegrees(ShortestArcRootRotation.ToRotationVector() / DeltaSeconds);
	}

	MontageState.CurrentPosition = ExtractionEndPosition;

#if !UE_BUILD_SHIPPING
	UE_CLOGF(CVarLogAnimRootMotionSteps->GetBool(), LogMover, Log, "AnimRootMotionModifier. SimF %i / SimT %.1f (Resim? %i) (dt %.3f) Range [%.3f, %.3f] => LocalT: %ls (WST: %ls)  Vel: %.3f  MntPos: %.3f",
		TimeStep.ServerFrame, TimeStep.BaseSimTimeMs, TimeStep.bIsResimulating, DeltaSeconds, ExtractionStartPosition, ExtractionEndPosition,
		*LocalRootMotion.GetTranslation().ToString(), *WorldSpaceRootMotion.GetTranslation().ToString(), OutProposedMove.LinearVelocity.Length(), MeshMontagePos);
#endif // !UE_BUILD_SHIPPING

	return true;
}

void UAnimRootMotionModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FAnimRootMotionModifierData>().MoveSettings);
}

uint8 UAnimRootMotionModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FAnimRootMotionModifierData>().MoveSettings.Priority;
}

bool UAnimRootMotionModifierLogic::GetMontageState(const FMovementModifierInstancedData& InstanceData, FMoverAnimMontageState& OutMontageState) const
{
	// Only called with data of this logic's data type or a subtype
	OutMontageState = static_cast<const FAnimRootMotionModifierData&>(InstanceData).MontageState;
	return true;
}

// ----------------------------------------------------------------------------
// FAnimRootMotionSimDrivenProgress
// ----------------------------------------------------------------------------

bool FAnimRootMotionSimDrivenProgress::operator==(const FAnimRootMotionSimDrivenProgress& Other) const
{
	return bShouldBlendOut == Other.bShouldBlendOut
		&& bIsFinished == Other.bIsFinished
		&& BlendOutServerFrame == Other.BlendOutServerFrame
		&& FinishServerFrame == Other.FinishServerFrame;
}

void FAnimRootMotionSimDrivenProgress::NetSerialize(FArchive& Ar)
{
	uint8 bFinished = bIsFinished ? 1 : 0;
	uint8 bBlendOut = bShouldBlendOut ? 1 : 0;
	Ar.SerializeBits(&bFinished, 1);
	Ar.SerializeBits(&bBlendOut, 1);
	if (Ar.IsLoading())
	{
		bIsFinished = (bFinished != 0);
		bShouldBlendOut = (bBlendOut != 0);
	}

	// Server frames are only meaningful once the corresponding flag is set
	if (bBlendOut)
	{
		Ar << BlendOutServerFrame;
	}
	else if (Ar.IsLoading())
	{
		BlendOutServerFrame = INDEX_NONE;
	}

	if (bFinished)
	{
		Ar << FinishServerFrame;
	}
	else if (Ar.IsLoading())
	{
		FinishServerFrame = INDEX_NONE;
	}
}

// ----------------------------------------------------------------------------
// FAnimRootMotionSimDrivenModifierData
// ----------------------------------------------------------------------------

bool FAnimRootMotionSimDrivenModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FAnimRootMotionModifierData::operator==(Other))
	{
		return false;
	}

	// StartMoverTime.TimeMs isn't compared: it mirrors StartSimTimeMs, which the base comparison covers.
	// The base comparison checked the script struct, so Other is of this type.
	const FAnimRootMotionSimDrivenModifierData& OtherData = static_cast<const FAnimRootMotionSimDrivenModifierData&>(Other);
	return StartMoverTime.FrameCount == OtherData.StartMoverTime.FrameCount
		&& Progress == OtherData.Progress;
}

void FAnimRootMotionSimDrivenModifierData::NetSerialize(FArchive& Ar)
{
	FAnimRootMotionModifierData::NetSerialize(Ar);

	Progress.NetSerialize(Ar);

	// Without the start frame, a corrected activation would compute its elapsed time from an unset start and overshoot the montage's
	// end on the first resimulated substep, finishing at once. StartMoverTime.TimeMs is already sent as StartSimTimeMs.
	Ar << StartMoverTime.FrameCount;
	if (Ar.IsLoading())
	{
		StartMoverTime.TimeMs = StartSimTimeMs;
	}
}

// ----------------------------------------------------------------------------
// UAnimRootMotionSimDrivenModifierLogic
// ----------------------------------------------------------------------------

UAnimRootMotionSimDrivenModifierLogic::UAnimRootMotionSimDrivenModifierLogic()
{
	SetInstancedDataType(FAnimRootMotionSimDrivenModifierData::StaticStruct());
}

void UAnimRootMotionSimDrivenModifierLogic::OnActivated(const FInstancedMovementModifierActivatedParams& Params)
{
	// Replicated and corrected activations already carry their start, and this activation's time step isn't necessarily its start.
	FAnimRootMotionSimDrivenModifierData& Data = AccessExecutionData<FAnimRootMotionSimDrivenModifierData>();
	if (Data.StartMoverTime.TimeMs < 0.0)
	{
		Data.StartMoverTime = Params.TimeStep.ToStartTime();
	}
}

bool UAnimRootMotionSimDrivenModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	FAnimRootMotionSimDrivenModifierData& Data = AccessExecutionData<FAnimRootMotionSimDrivenModifierData>();
	FMoverAnimMontageState& MontageState = Data.MontageState;
	const FMoverTimeStep& TimeStep = Params.TimeStep;

	// The mesh can't be polled off the game thread. Instead the activation ends once the simulation finds the montage finished.
	if (!TimeStep.bIsResimulating && Data.Progress.bIsFinished)
	{
		Data.DurationMs = 0.0;
		return false;
	}

	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState || !MontageState.Montage)
	{
		return false;
	}

	const float DeltaSeconds = TimeStep.StepMs * 0.001f;
	const float MontageRateScale = MontageState.Montage->RateScale;

	// Montage 'position' equates to seconds when PlayRate is 1
	const double SecondsSinceMontageStarted = Data.StartMoverTime.ElapsedSecondsTo(TimeStep.ToStartTime(), TimeStep.StepMs * 0.001);
	const double ScaledSecondsSinceMontageStarted = SecondsSinceMontageStarted * MontageState.PlayRate * MontageRateScale;

	const float ExtractionStartPosition = MontageState.StartingMontagePosition + ScaledSecondsSinceMontageStarted;
	const float ExtractionEndPosition = ExtractionStartPosition + (DeltaSeconds * MontageState.PlayRate * MontageRateScale);

	// Converted with the sync state's transform rather than the actor's, which can lag behind the simulation or be rotated
	// differently from it (for example in an async physics simulation).
	const FTransform SimActorTransform = FTransform(SyncState->GetOrientation_WorldSpace().Quaternion(), SyncState->GetLocation_WorldSpace());
	const UMoverBlackboard* SimBlackboard = Params.SimContext.Simulation ? Params.SimContext.Simulation->GetBlackboard() : nullptr;

	FTransform LocalRootMotion;
	const FTransform WorldSpaceRootMotion = UE::Mover::AnimRootMotionSimDriven::ExtractWorldRootMotion(MontageState, ExtractionStartPosition, ExtractionEndPosition,
		SimActorTransform, SimBlackboard, LocalRootMotion);

	OutProposedMove.MixMode = Data.MoveSettings.MixMode;

	if (DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		OutProposedMove.LinearVelocity = WorldSpaceRootMotion.GetTranslation() / DeltaSeconds;
		const FQuat ShortestArcRootRotation = WorldSpaceRootMotion.GetRotation().GetShortestArcWith(FQuat::Identity);
		OutProposedMove.AngularVelocityDegrees = FMath::RadiansToDegrees(ShortestArcRootRotation.ToRotationVector() / DeltaSeconds);
	}

	// The progress flags are sticky and stamped with the frame that set them, so a re-run of the same substep leaves them unchanged.
	MontageState.CurrentPosition = UE::Mover::AnimRootMotionSimDriven::UpdateProgress(MontageState, ExtractionEndPosition, TimeStep, Data.StartSimTimeMs,
		Data.DurationMs, Data.Progress);

	// Once blending out, the montage no longer dictates vertical motion
	if (Data.Progress.bShouldBlendOut)
	{
		OutProposedMove.MixMode = EMoveMixMode::OverrideAllExceptVerticalVelocity;
	}

#if !UE_BUILD_SHIPPING
	UE_CLOGF(CVarLogAnimRootMotionSteps->GetBool(), LogMover, Log, "AnimRootMotionSimDrivenModifier. SimF %i (dt %.3f) Range [%.3f, %.3f] => LocalT: %ls (WST: %ls)  Vel: %.3f",
		TimeStep.ServerFrame, DeltaSeconds, ExtractionStartPosition, ExtractionEndPosition,
		*LocalRootMotion.GetTranslation().ToString(), *WorldSpaceRootMotion.GetTranslation().ToString(), OutProposedMove.LinearVelocity.Length());
#endif // !UE_BUILD_SHIPPING

	return true;
}

void UAnimRootMotionSimDrivenModifierLogic::AppendMontageOutputEntry(const FMovementModifierInstancedData& InstanceData, const FMoverTimeStep& TimeStep,
	TArray<FMoverSimDrivenMontageEntry>& OutEntries) const
{
	// Only called with data of this logic's data type or a subtype
	const FAnimRootMotionSimDrivenModifierData& Data = static_cast<const FAnimRootMotionSimDrivenModifierData&>(InstanceData);
	OutEntries.Add(UE::Mover::AnimRootMotionSimDriven::MakeMontageOutputEntry(Data.MontageState, Data.Progress, Data.StartMoverTime.TimeMs, TimeStep));
}

// ----------------------------------------------------------------------------
// UAnimRootMotionConsumerModifierLogic
// ----------------------------------------------------------------------------

UAnimRootMotionConsumerModifierLogic::UAnimRootMotionConsumerModifierLogic()
{
	SetInstancedDataType(FAnimRootMotionConsumerModifierData::StaticStruct());
}

void UAnimRootMotionConsumerModifierLogic::GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const
{
	InOutTags.AddTag(Mover_AnimRootMotion_Montage_Consumer);
}

bool UAnimRootMotionConsumerModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	FAnimRootMotionConsumerModifierData& Data = AccessExecutionData<FAnimRootMotionConsumerModifierData>();
	FMoverAnimMontageState& MontageState = Data.MontageState;
	const FMoverTimeStep& TimeStep = Params.TimeStep;

	const UMoverComponent* MoverComp = Cast<UMoverComponent>(Params.SimContext.SimulationOwner);
	if (!MoverComp)
	{
		// Root motion is consumed through the component's mesh, so without one this activation can never contribute. End it rather than
		// leaving it active until cancelled.
		Data.DurationMs = 0.0;
		return false;
	}

	const float DeltaSeconds = TimeStep.StepMs / 1000.f;

	// The mesh's root motion is gone once consumed, so a resimulation or a re-run of a refunded substep reuses the last consumption
	if (!TimeStep.bIsResimulating && Data.ConsumedAtSimTimeMs != TimeStep.BaseSimTimeMs)
	{
		Data.bHasConsumedRootMotion = false;
		Data.ConsumedLocalRootMotion = FTransform::Identity;
		Data.ConsumedWarpingContext = FMotionWarpingUpdateContext();

		USkeletalMeshComponent* MeshComp = MoverComp->GetPrimaryVisualComponent<USkeletalMeshComponent>();
		if (!MeshComp)
		{
			Data.DurationMs = 0.0;
			return false;
		}

		const UAnimInstance* MeshAnimInstance = MeshComp->GetAnimInstance();
		const FAnimMontageInstance* ActiveMontageInstance = (MeshAnimInstance && MontageState.Montage)
			? MeshAnimInstance->GetActiveInstanceForMontage(MontageState.Montage)
			: nullptr;

		if (!ActiveMontageInstance || !ActiveMontageInstance->IsPlaying())
		{
			// Consume any leftover root motion so it doesn't leak into whatever moves the mesh next
			MeshComp->ConsumeRootMotion();
			Data.DurationMs = 0.0;
			return false;
		}

		const FRootMotionMovementParams ConsumedRootMotion = MeshComp->ConsumeRootMotion();
		if (ConsumedRootMotion.bHasRootMotion)
		{
			Data.bHasConsumedRootMotion = true;
			Data.ConsumedLocalRootMotion = ConsumedRootMotion.GetRootMotionTransform();
			Data.ConsumedLocalRootMotion.SetScale3D(FVector::OneVector);

			FMotionWarpingUpdateContext& WarpingContext = Data.ConsumedWarpingContext;
			WarpingContext.Animation = MontageState.Montage;
			WarpingContext.CurrentPosition = ActiveMontageInstance->GetPosition();
			WarpingContext.PreviousPosition = ActiveMontageInstance->GetPreviousPosition();
			WarpingContext.Weight = ActiveMontageInstance->GetWeight();
			WarpingContext.PlayRate = MontageState.Montage->RateScale * ActiveMontageInstance->GetPlayRate();
			WarpingContext.DeltaSeconds = DeltaSeconds;
		}

		MontageState.CurrentPosition = ActiveMontageInstance->GetPosition();
		Data.ConsumedAtSimTimeMs = TimeStep.BaseSimTimeMs;
	}

	if (!Data.bHasConsumedRootMotion)
	{
		return false;
	}

	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		return false;
	}

	// Converted with the sync state's transform rather than the actor's, which can lag behind the simulation or be rotated
	// differently from it (for example in an async physics simulation).
	const FTransform SimActorTransform = FTransform(SyncState->GetOrientation_WorldSpace().Quaternion(), SyncState->GetLocation_WorldSpace());
	const FMotionWarpingUpdateContext* WarpingContext = Data.ConsumedWarpingContext.Animation.IsValid() ? &Data.ConsumedWarpingContext : nullptr;
	const FTransform WorldSpaceRootMotion = MoverComp->ConvertLocalRootMotionToWorld(Data.ConsumedLocalRootMotion, DeltaSeconds, &SimActorTransform, WarpingContext);

	OutProposedMove.MixMode = Data.MoveSettings.MixMode;

	if (DeltaSeconds > UE_KINDA_SMALL_NUMBER)
	{
		OutProposedMove.LinearVelocity = WorldSpaceRootMotion.GetTranslation() / DeltaSeconds;
		const FQuat ShortestArcRootRotation = WorldSpaceRootMotion.GetRotation().GetShortestArcWith(FQuat::Identity);
		OutProposedMove.AngularVelocityDegrees = FMath::RadiansToDegrees(ShortestArcRootRotation.ToRotationVector() / DeltaSeconds);
	}

#if !UE_BUILD_SHIPPING
	UE_CLOGF(CVarLogAnimRootMotionSteps->GetBool(), LogMover, Log, "AnimRootMotionConsumerModifier. SimF %i / SimT %.1f (Resim? %i) (dt %.3f) => LocalT: %ls (WST: %ls)  Vel: %.3f  MntPos: %.3f",
		TimeStep.ServerFrame, TimeStep.BaseSimTimeMs, TimeStep.bIsResimulating, DeltaSeconds,
		*Data.ConsumedLocalRootMotion.GetTranslation().ToString(), *WorldSpaceRootMotion.GetTranslation().ToString(), OutProposedMove.LinearVelocity.Length(),
		MontageState.CurrentPosition);
#endif // !UE_BUILD_SHIPPING

	return true;
}
