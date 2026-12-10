// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/MultiJumpModifier.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "MoveLibrary/BasedMovementUtils.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MultiJumpModifier)

FMultiJumpModifierData::FMultiJumpModifierData()
{
	DurationMs = -1.0;
	MoveSettings.MixMode = EMoveMixMode::OverrideVelocity;
}

bool FMultiJumpModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FMultiJumpModifierData& OtherData = static_cast<const FMultiJumpModifierData&>(Other);
	return MoveSettings == OtherData.MoveSettings
		&& MaximumInAirJumps == OtherData.MaximumInAirJumps
		&& UpwardsSpeed == OtherData.UpwardsSpeed
		&& JumpsInAirRemaining == OtherData.JumpsInAirRemaining
		&& TimeOfLastJumpMs == OtherData.TimeOfLastJumpMs
		&& FrameOfLastJump == OtherData.FrameOfLastJump;
}

void FMultiJumpModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	MoveSettings.NetSerialize(Ar);

	Ar << MaximumInAirJumps;
	Ar << UpwardsSpeed;
	Ar << JumpsInAirRemaining;
	Ar << TimeOfLastJumpMs;
	Ar << FrameOfLastJump;
}

UMultiJumpModifierLogic::UMultiJumpModifierLogic()
{
	SetInstancedDataType(FMultiJumpModifierData::StaticStruct());
}

bool UMultiJumpModifierLogic::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	FMultiJumpModifierData& Data = AccessExecutionData<FMultiJumpModifierData>();
	const FMoverTimeStep& TimeStep = Params.TimeStep;

	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!SyncState)
	{
		return false;
	}

	FFloorCheckResult FloorResult;
	const UMoverBlackboard* SimBlackboard = Params.SimContext.Simulation ? Params.SimContext.Simulation->GetBlackboard() : nullptr;
	const bool bOnWalkableFloor = SimBlackboard && SimBlackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult) && FloorResult.IsWalkableFloor();
	const bool bIsFirstSubstep = Data.StartSimTimeMs == TimeStep.BaseSimTimeMs;

	// Not on the re-run of a first substep that jumped, which would hand back the jump it spent.
	if (bIsFirstSubstep && Data.TimeOfLastJumpMs != TimeStep.BaseSimTimeMs)
	{
		Data.JumpsInAirRemaining = Data.MaximumInAirJumps;
	}

	bool bPerformedJump = false;
	const FCharacterDefaultInputs* CharacterInputs = Params.StartingState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (CharacterInputs && CharacterInputs->bIsJumpJustPressed)
	{
		// The first jump, from a walkable floor, isn't an in-air jump.
		if (bIsFirstSubstep && bOnWalkableFloor)
		{
			return PerformJump(Data, *SyncState, Params, OutProposedMove);
		}

		// Writes made in a fully refunded substep survive its re-run, so the re-run proposes the jump it already paid for. Later
		// substeps of the frame see the same press and spend nothing.
		const bool bIsRerunOfJump = TimeStep.BaseSimTimeMs == Data.TimeOfLastJumpMs;
		const bool bJumpedThisFrame = Data.FrameOfLastJump != INDEX_NONE && Data.FrameOfLastJump == TimeStep.ServerFrame;
		if (bIsRerunOfJump)
		{
			bPerformedJump = PerformJump(Data, *SyncState, Params, OutProposedMove);
		}
		else if (!bJumpedThisFrame && Data.JumpsInAirRemaining > 0)
		{
			--Data.JumpsInAirRemaining;
			bPerformedJump = PerformJump(Data, *SyncState, Params, OutProposedMove);
		}
	}

	// Ends on landing (it may start on the ground), or once there are no in-air jumps left.
	if ((bOnWalkableFloor && !bIsFirstSubstep) || Data.JumpsInAirRemaining <= 0)
	{
		Data.DurationMs = 0.0;
	}

	return bPerformedJump;
}

bool UMultiJumpModifierLogic::PerformJump(FMultiJumpModifierData& Data, const FMoverDefaultSyncState& SyncState, const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	Data.TimeOfLastJumpMs = Params.TimeStep.BaseSimTimeMs;
	Data.FrameOfLastJump = Params.TimeStep.ServerFrame;

	if (const UMoverComponent* MoverComp = Cast<UMoverComponent>(Params.SimContext.SimulationOwner))
	{
		if (const UCommonLegacyMovementSettings* CommonLegacySettings = MoverComp->FindSharedSettings<UCommonLegacyMovementSettings>())
		{
			OutProposedMove.PreferredMode = CommonLegacySettings->AirMovementModeName;
		}
	}

	const FVector UpDir = UE::Mover::MoveProposerUtils::GetUpDirection(Params.SimContext);
	const FVector ImpulseVelocity = UpDir * Data.UpwardsSpeed;
	OutProposedMove.MixMode = Data.MoveSettings.MixMode;

	switch (Data.MoveSettings.MixMode)
	{
	case EMoveMixMode::AdditiveVelocity:
		OutProposedMove.LinearVelocity = ImpulseVelocity;
		return true;

	case EMoveMixMode::OverrideAll:
	case EMoveMixMode::OverrideVelocity:
	{
		// Overrides the upward velocity and keeps the rest. When leaving a movement base, its velocity is carried into the airborne velocity.
		const FVector PriorVelocity = SyncState.GetVelocity_WorldSpace();
		const FVector NonUpwardsVelocity = PriorVelocity - PriorVelocity.ProjectOnToNormal(UpDir);

		FVector MovementBaseVelocity = FVector::ZeroVector;
		UBasedMovementUtils::GetMovementBaseVelocityAtPoint(SyncState.GetMovementBase(), SyncState.GetLocation_WorldSpace(), MovementBaseVelocity);

		OutProposedMove.LinearVelocity = NonUpwardsVelocity + ImpulseVelocity + MovementBaseVelocity;
		return true;
	}

	default:
		ensureMsgf(false, TEXT("UMultiJumpModifierLogic has an unsupported mix mode and will do nothing."));
		return false;
	}
}

void UMultiJumpModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	UE::Mover::MoveProposerUtils::QueueFinishVelocityEffect(Params, AccessExecutionData<FMultiJumpModifierData>().MoveSettings);
}

uint8 UMultiJumpModifierLogic::GetMovePriority() const
{
	return AccessExecutionData<FMultiJumpModifierData>().MoveSettings.Priority;
}
