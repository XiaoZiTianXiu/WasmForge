// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TurnClockwiseMode.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"
#include "MoverTestTypes.h"
#include "MoverUnitTests.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TurnClockwiseMode)

void UTurnClockwiseMode::GenerateMove_Implementation(const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	const FTestMoveInputs* MoveInput = StartState.InputCmd.InputCollection.FindDataByType<FTestMoveInputs>();
	const float InputScale = MoveInput ? FMath::Clamp(MoveInput->WantsToTurnPct, -1.0f, 1.0f) : 0.0f;

	// Angular velocity is a body-frame rotation vector: the direction is the rotation axis and the
	// magnitude is the rate in degrees per second. A Z component therefore turns about the object's
	// OWN up axis, whatever that is in world space. Positive is clockwise viewed from along that axis.
	OutProposedMove.AngularVelocityDegrees = FVector(0.0f, 0.0f, TurnRate * InputScale);
}

void UTurnClockwiseMode::SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	const FMoverDefaultSyncState* StartingSyncState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!StartingSyncState)
	{
		UE_LOGF(LogMoverUnitTests, Warning, "TurnClockwise::SimulationTick - StartingSyncState is NULL!");
		return;
	}

	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;

	const FVector NewLocation = StartingSyncState->GetLocation_WorldSpace()
		+ Params.ProposedMove.LinearVelocity * DeltaSeconds;

	// Compose the turn as a quaternion about the axis the angular velocity actually describes, matching
	// how the shipping movement modes apply it. Treating the rotation vector as Euler rates and adding
	// them onto an FRotator applies Yaw about world +Z, which only holds while the object is upright and
	// unrolled; this respects the sync state's real up axis at any orientation.
	const FRotator NewRotation = UMovementUtils::ApplyAngularVelocityToRotator(
		StartingSyncState->GetOrientation_WorldSpace(),
		Params.ProposedMove.AngularVelocityDegrees,
		DeltaSeconds);

	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	OutputSyncState.SetTransforms_WorldSpace(
		NewLocation,
		NewRotation,
		Params.ProposedMove.LinearVelocity,
		Params.ProposedMove.AngularVelocityDegrees);
}
