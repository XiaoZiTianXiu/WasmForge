// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoveForwardMode.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"
#include "MoverTestTypes.h"
#include "MoverTestInstancedModifiers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoveForwardMode)

void UMoveForwardMode::GenerateMove_Implementation(const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	const FMoverDefaultSyncState* StartingSyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!StartingSyncState)
	{
		return;
	}

	// Read input scaling factor
	const FTestMoveInputs* MoveInput = StartState.InputCmd.InputCollection.FindDataByType<FTestMoveInputs>();
	const float InputScale = MoveInput ? FMath::Clamp(MoveInput->WantsToMovePct, -1.0f, 1.0f) : 1.0f;

	// Forward direction from the current orientation
	const FVector Forward = StartingSyncState->GetOrientation_WorldSpace().Vector();

	// Active speed modifiers add to the max speed.
	const float MaxSpeed = Speed + UTestSpeedModifier::SumMaxSpeedBonus(StartState.SyncState.InstancedMovementModifiers);

	OutProposedMove.LinearVelocity = Forward * MaxSpeed * InputScale;

	if (!FMath::IsNearlyZero(InputScale))
	{
		OutProposedMove.bHasDirIntent = true;
		OutProposedMove.DirectionIntent = Forward * FMath::Sign(InputScale);
	}
}

void UMoveForwardMode::SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	const FMoverDefaultSyncState* StartingSyncState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!StartingSyncState)
	{
		return;
	}

	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;

	// Apply the proposed move to the sync state location
	const FVector NewLocation = StartingSyncState->GetLocation_WorldSpace()
		+ Params.ProposedMove.LinearVelocity * DeltaSeconds;

	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	OutputSyncState.SetTransforms_WorldSpace(
		NewLocation,
		StartingSyncState->GetOrientation_WorldSpace(),
		Params.ProposedMove.LinearVelocity,
		FVector::ZeroVector);	// no angular velocity
}

void UCoastMode::GenerateMove_Implementation(const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	if (const FMoverDefaultSyncState* StartingSyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>())
	{
		OutProposedMove.LinearVelocity = StartingSyncState->GetVelocity_WorldSpace();
	}
}
