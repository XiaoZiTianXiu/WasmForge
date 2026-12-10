// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/JumpImpulseOverDurationModifier.h"
#include "MoveLibrary/BasedMovementUtils.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(JumpImpulseOverDurationModifier)

FJumpImpulseOverDurationModifierData::FJumpImpulseOverDurationModifierData()
{
	DurationMs = 100.0;
	MoveSettings.MixMode = EMoveMixMode::OverrideVelocity;
}

bool FJumpImpulseOverDurationModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	// The base comparison checks the script struct, so Other is of this type when it passes.
	return FMovementModifierInstancedData::operator==(Other)
		&& MoveSettings == static_cast<const FJumpImpulseOverDurationModifierData&>(Other).MoveSettings
		&& UpwardsSpeed == static_cast<const FJumpImpulseOverDurationModifierData&>(Other).UpwardsSpeed;
}

void FJumpImpulseOverDurationModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);
	Ar << UpwardsSpeed;
}

UJumpImpulseOverDurationModifierLogic::UJumpImpulseOverDurationModifierLogic()
{
	SetInstancedDataType(FJumpImpulseOverDurationModifierData::StaticStruct());
}

bool UJumpImpulseOverDurationModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	const FJumpImpulseOverDurationModifierData& Data = AccessExecutionData<FJumpImpulseOverDurationModifierData>();
	if (!ensureMsgf(Data.MoveSettings.MixMode == EMoveMixMode::OverrideVelocity,
		TEXT("UJumpImpulseOverDurationModifierLogic only supports the Override Velocity mix mode and was queued with a different one. It will do nothing.")))
	{
		return false;
	}

	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		return false;
	}

	// Overrides the upward velocity and keeps the rest.
	const FVector UpDir = UE::Mover::MoveProposerUtils::GetUpDirection(Params.SimContext);
	const FVector PriorVelocity = SyncState->GetVelocity_WorldSpace();
	const FVector NonUpwardsVelocity = PriorVelocity - PriorVelocity.ProjectOnToNormal(UpDir);

	// When leaving a movement base, its velocity is carried into the airborne velocity.
	FVector MovementBaseVelocity = FVector::ZeroVector;
	UBasedMovementUtils::GetMovementBaseVelocityAtPoint(SyncState->GetMovementBase(), SyncState->GetLocation_WorldSpace(), MovementBaseVelocity);

	OutProposedMove.MixMode = EMoveMixMode::OverrideVelocity;
	OutProposedMove.LinearVelocity = NonUpwardsVelocity + UpDir * Data.UpwardsSpeed + MovementBaseVelocity;
	return true;
}

void UJumpImpulseOverDurationModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FJumpImpulseOverDurationModifierData>().MoveSettings);
}

uint8 UJumpImpulseOverDurationModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FJumpImpulseOverDurationModifierData>().MoveSettings.Priority;
}
