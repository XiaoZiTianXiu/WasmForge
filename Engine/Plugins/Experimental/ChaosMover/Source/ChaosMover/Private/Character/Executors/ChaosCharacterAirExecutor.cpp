// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Executors/ChaosCharacterAirExecutor.h"

#include "Character/ChaosCharacterSimUtils.h"
#include "Chaos/Character/CharacterGroundConstraint.h"
#include "Chaos/Character/CharacterGroundConstraintSettings.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "Components/PrimitiveComponent.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "Math/UnitConversion.h"
#include "MoverComponent.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverSimulationTypes.h"
#include "MoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterAirExecutor)

// ---------------------------------------------------------------------------
// UChaosMoveExecutorBase overrides
// ---------------------------------------------------------------------------

void UChaosCharacterAirExecutor::OnModeRegistered(const FName ModeName)
{
	float GeometryGroundToOriginHeight = TargetHeight;
	float GeometryRadius = QueryRadius;
	UE::ChaosMover::GetBodyCapsuleDimensions(this, GeometryGroundToOriginHeight, GeometryRadius);

	TargetHeight = TargetHeightOverride.IsSet() ? TargetHeightOverride.GetValue() : GeometryGroundToOriginHeight;
	QueryRadius = QueryRadiusOverride.IsSet() ? QueryRadiusOverride.GetValue() : FMath::Max(GeometryRadius - 5.0f, 0.0f);

	FloorQueryRadius = FMath::Max(FloorQueryRadiusFraction * GeometryRadius + FloorQueryRadiusOffset, 0.0f);

	if (UMoverComponent* MoverComp = GetTypedOuter<UMoverComponent>())
	{
		TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = MoverComp->FindSharedSettings<USharedChaosCharacterMovementSettings>();
		if (ensureMsgf(SharedSettingsPtr, TEXT("%s: Failed to find USharedChaosCharacterMovementSettings. Movement may not function properly."), *GetPathNameSafe(this)))
		{
			SharedSettingsWeakPtr = TWeakObjectPtr<const USharedChaosCharacterMovementSettings>(SharedSettingsPtr);
		}
	}
}

void UChaosCharacterAirExecutor::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
}

void UChaosCharacterAirExecutor::SetTargetHeightOverride(float InTargetHeight)
{
	TargetHeightOverride = InTargetHeight;
	TargetHeight = InTargetHeight;
}

void UChaosCharacterAirExecutor::ClearTargetHeightOverride()
{
	TargetHeightOverride.Reset();
	TargetHeight = GetDefault<UChaosCharacterAirExecutor>(GetClass())->TargetHeight;
	float GeometryRadius = QueryRadius;
	UE::ChaosMover::GetBodyCapsuleDimensions(this, TargetHeight, GeometryRadius);
}

// ---------------------------------------------------------------------------
// ExecuteMove_Async
// ---------------------------------------------------------------------------

void UChaosCharacterAirExecutor::ExecuteMove_Async(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosCharacterAirExecutor_ExecuteMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCharacterAirExecutor (%ls): No Simulation set. Check you have a Chaos Backend.", *GetName());
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	if (!DefaultSimInputs)
	{
		CHAOSMOVER_STEP_LOGF(Warning, Simulation, Params.TimeStep, "UChaosCharacterAirExecutor (%ls): Requires FChaosMoverSimulationDefaultInputs.", *GetName());
		return;
	}

	const FMoverDefaultSyncState* StartingSyncState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!StartingSyncState)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCharacterAirExecutor (%ls): Requires FMoverDefaultSyncState in the sync state collection.", *GetName());
		return;
	}

	const FProposedMove& ProposedMove = Params.ProposedMove;
	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();

	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;

	const FRotator TargetOrient = UMovementUtils::ApplyAngularVelocityToRotator(
		StartingSyncState->GetOrientation_WorldSpace(), ProposedMove.AngularVelocityDegrees, DeltaSeconds);

	// The physics simulation applies Z-only gravity acceleration via physics volumes, so we need to account for it here
	const FVector TargetVel = ProposedMove.LinearVelocity - DefaultSimInputs->PhysicsObjectGravity * FVector::UpVector * DeltaSeconds;
	const FVector TargetPos = StartingSyncState->GetLocation_WorldSpace() + TargetVel * DeltaSeconds;

	OutputState.MovementEndState.RemainingMs = 0.0f;
	OutputState.MovementEndState.NextModeName = Params.StartState.SyncState.MovementMode;

	// Derive angular velocity from the quaternion delta between the start and
	// target orientations. This gives physically correct results regardless of
	// rotation speed, matching the convention used by the standalone falling mode.
	FVector TargetAngularVelocity = StartingSyncState->GetAngularVelocityDegrees_WorldSpace();
	if (DeltaSeconds > UE_SMALL_NUMBER)
	{
		const FQuat InitialQuat = StartingSyncState->GetOrientation_WorldSpace().Quaternion();
		FQuat TgtQuat = TargetOrient.Quaternion();
		TgtQuat.EnforceShortestArcWith(InitialQuat);
		const FQuat QuatRotation = TgtQuat * InitialQuat.Inverse();
		const FVector AngularDisplacement = QuatRotation.ToRotationVector();
		TargetAngularVelocity = FMath::RadiansToDegrees(AngularDisplacement / DeltaSeconds);
	}

	OutputSyncState.MoveDirectionIntent = ProposedMove.bHasDirIntent ? ProposedMove.DirectionIntent : FVector::ZeroVector;
	OutputSyncState.SetTransforms_WorldSpace(
		TargetPos,
		TargetOrient,
		TargetVel,
		TargetAngularVelocity);
}

// ---------------------------------------------------------------------------
// IChaosCharacterFloorInterface
// ---------------------------------------------------------------------------

float UChaosCharacterAirExecutor::GetMaxWalkSlopeCosine() const
{
	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->GetMaxWalkableSlopeCosine();
	}

	return 0.707f;
}


void UChaosCharacterAirExecutor::UpdateConstraintSettings(Chaos::FCharacterGroundConstraintSettings& ConstraintSettings) const
{
	// Air movement is velocity-based -- the constraint provides upright swing torque only.
	// Radial (positional) and twist forces are intentionally zero.
	ConstraintSettings.RadialForceLimit     = 0.0f;
	ConstraintSettings.TwistTorqueLimit     = 0.0f;
	ConstraintSettings.SwingTorqueLimit     = FUnitConversion::Convert(SwingTorqueLimit, EUnit::NewtonMeters, EUnit::KilogramCentimetersSquaredPerSecondSquared);
	ConstraintSettings.TargetHeight         = TargetHeight;
	ConstraintSettings.FrictionForceLimit   = 0.0f;
	ConstraintSettings.DampingFactor        = 0.0f;
	ConstraintSettings.MotionTargetMassBias = 0.0f;
	ConstraintSettings.RadialForceMotionTargetScaling = 0.0f;
}

