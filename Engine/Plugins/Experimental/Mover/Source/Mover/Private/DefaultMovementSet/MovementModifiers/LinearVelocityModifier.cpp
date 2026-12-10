// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/LinearVelocityModifier.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LinearVelocityModifier)

bool FLinearVelocityModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FLinearVelocityModifierData& OtherData = static_cast<const FLinearVelocityModifierData&>(Other);
	return MoveSettings == OtherData.MoveSettings
		&& Velocity == OtherData.Velocity
		&& VelocitySpace == OtherData.VelocitySpace;
}

void FLinearVelocityModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);

	// Full precision: equality is exact, so a quantized copy would always differ from the predicted one and force corrections.
	Ar << Velocity;
	Ar << VelocitySpace;
}

ULinearVelocityModifierLogic::ULinearVelocityModifierLogic()
{
	SetInstancedDataType(FLinearVelocityModifierData::StaticStruct());
}

bool ULinearVelocityModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	FLinearVelocityModifierData& Data = AccessExecutionData<FLinearVelocityModifierData>();

	FVector VelocityThisStep = Data.Velocity;
	if (Data.VelocitySpace != ELinearVelocityModifierSpace::World)
	{
		const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
		if (!SyncState)
		{
			return false;
		}

		VelocityThisStep = SyncState->GetOrientation_WorldSpace().RotateVector(Data.Velocity);

		// Converted once, so the activation carries a world-space velocity from then on; a refunded substep's re-run or a replicated
		// activation finds it converted. Here rather than in OnActivated, which runs before the substep's instant effects (such as a
		// teleport) have set the orientation the move starts from.
		if (Data.VelocitySpace == ELinearVelocityModifierSpace::RelativeAtStart)
		{
			Data.Velocity = VelocityThisStep;
			Data.VelocitySpace = ELinearVelocityModifierSpace::World;
		}
	}

	OutProposedMove.MixMode = Data.MoveSettings.MixMode;
	OutProposedMove.LinearVelocity = VelocityThisStep;
	return true;
}

void ULinearVelocityModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FLinearVelocityModifierData>().MoveSettings);
}

uint8 ULinearVelocityModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FLinearVelocityModifierData>().MoveSettings.Priority;
}
