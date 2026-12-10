// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Sources/ChaosCharacterWalkingSource.h"

#include "Chaos/ParticleHandle.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/ChaosCharacterInputs.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Utilities/ChaosGroundMovementUtils.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "MoveLibrary/BasedMovementUtils.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/GroundMovementUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverComponent.h"
#include "MoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterWalkingSource)

// ---------------------------------------------------------------------------
// UChaosMoverSourceBase overrides
// ---------------------------------------------------------------------------

void UChaosCharacterWalkingSource::OnModeRegistered(const FName ModeName)
{
	if (UMoverComponent* MoverComp = GetTypedOuter<UMoverComponent>())
	{
		TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = MoverComp->FindSharedSettings<USharedChaosCharacterMovementSettings>();
		if (ensureMsgf(SharedSettingsPtr,
			TEXT("UChaosCharacterWalkingSource failed to find USharedChaosCharacterMovementSettings on %s. Movement may not function properly."),
			*GetPathNameSafe(this)))
		{
			SharedSettingsWeakPtr = SharedSettingsPtr.Get();
		}
	}

}

void UChaosCharacterWalkingSource::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
	MaxSpeedOverride.Reset();
	AccelerationOverride.Reset();
}

void UChaosCharacterWalkingSource::GenerateMove_Async(
	const FMoverTickStartData& StartState,
	const FMoverTimeStep& TimeStep,
	UMoverBlackboard* SimBlackboard,
	FProposedMove& OutProposedMove)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosCharacterWalkingSource_GenerateMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "No Simulation set on ChaosCharacterWalkingSource. Check you have a Chaos Backend");
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	const FCharacterDefaultInputs* CharacterInputs = StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (!DefaultSimInputs || !CharacterInputs)
	{
		CHAOSMOVER_STEP_LOGF(Warning, Simulation, TimeStep, "ChaosCharacterWalkingSource requires FChaosMoverSimulationDefaultInputs (%ls) and FCharacterDefaultInputs (%ls)",
			DefaultSimInputs ? TEXT("present") : TEXT("missing"),
			CharacterInputs ? TEXT("present") : TEXT("missing"));
		return;
	}

	TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin();
	if (!SharedSettingsStrongPtr)
	{
		UE_LOGF(LogChaosMover, Warning, "ChaosCharacterWalkingSource unable to read from shared settings (USharedChaosCharacterMovementSettings)");
		return;
	}
	const USharedChaosCharacterMovementSettings* SharedSettings = SharedSettingsStrongPtr.Get();
	check(SharedSettings);

	const FMoverDefaultSyncState* StartingSyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	check(StartingSyncState);

	const UChaosCompositeMovementMode* OwningMode = GetTypedOuter<UChaosCompositeMovementMode>();
	const IChaosCharacterFloorInterface* FloorInterface = OwningMode
		? Cast<const IChaosCharacterFloorInterface>(OwningMode->MoveExecutor) : nullptr;
	const IChaosCharacterOrientationInterface* OrientationInterface = OwningMode
		? Cast<const IChaosCharacterOrientationInterface>(OwningMode->MoveExecutor) : nullptr;
	const bool bShouldRemainUpright = OrientationInterface && OrientationInterface->ShouldCharacterRemainUpright();

	const float DeltaSeconds = TimeStep.StepMs * 0.001f;
	const FVector UpDirection = DefaultSimInputs->UpDir;

	// Try to use the floor as the basis for the intended move direction (i.e. try to walk
	// along slopes, rather than into them)
	FFloorCheckResult LastFloorResult;
	UE::ChaosMover::FGroundDynamicsInfo GroundDynamicsInfo;
	FVector MovementNormal = UpDirection;
	bool bWalkableFloor = false;

	if (SimBlackboard)
	{
		SimBlackboard->TryGet(CommonBlackboard::LastFloorResult, LastFloorResult);
		SimBlackboard->TryGet(UE::ChaosMover::Blackboard::GroundDynamicsInfo, GroundDynamicsInfo);

		bWalkableFloor = LastFloorResult.IsWalkableFloor();

		if (!bMaintainHorizontalGroundVelocity && bWalkableFloor)
		{
			MovementNormal = LastFloorResult.HitResult.ImpactNormal;
		}
	}

	FRotator IntendedOrientation_WorldSpace;
	if (CharacterInputs->OrientationIntent.IsNearlyZero())
	{
		IntendedOrientation_WorldSpace = StartingSyncState->GetOrientation_WorldSpace();
	}
	else
	{
		IntendedOrientation_WorldSpace = CharacterInputs->GetOrientationIntentDir_WorldSpace().ToOrientationRotator();
	}

	const FQuat WorldToGravityTransform = FQuat::FindBetweenNormals(FVector::UpVector, DefaultSimInputs->UpDir);
	IntendedOrientation_WorldSpace = UMovementUtils::ApplyGravityToOrientationIntent(
		IntendedOrientation_WorldSpace, WorldToGravityTransform, /* bShouldRemainUpright = */ bShouldRemainUpright);
	const FVector CurrentVelocity = StartingSyncState->GetVelocity_WorldSpace() - GroundDynamicsInfo.LinearVelocity;

	const FChaosMoverRequestedMoveInputs* RequestedMove = StartState.InputCmd.InputCollection.FindDataByType<FChaosMoverRequestedMoveInputs>();
	if (RequestedMove)
	{
		FRequestedMoveParams Params;

		Params.PriorVelocity    = FVector::VectorPlaneProject(CurrentVelocity, MovementNormal);
		Params.PriorOrientation = StartingSyncState->GetOrientation_WorldSpace();
		Params.GroundNormal     = MovementNormal;
		Params.TurningRate      = SharedSettings->TurningRate;
		Params.MaxSpeed         = GetMaxSpeed();
		Params.Acceleration     = GetAcceleration();
		Params.Deceleration     = SharedSettings->Deceleration;
		Params.DeltaSeconds     = DeltaSeconds;
		Params.WorldToGravityQuat = WorldToGravityTransform;

		Params.bRequestedMoveWithMaxSpeed  = RequestedMove->bForceMaxSpeed;
		Params.bShouldComputeAcceleration  = RequestedMove->bUseAcceleration;
		Params.RequestedVelocity           = RequestedMove->RequestedVelocity;

		OutProposedMove = UChaosGroundMovementUtils::ComputeRequestedMove(Params);
	}
	else
	{
		FGroundMoveParams Params;

		Params.MoveInputType = CharacterInputs->GetMoveInputType();
		Params.MoveInput     = CharacterInputs->GetMoveInput_WorldSpace();

		Params.OrientationIntent  = IntendedOrientation_WorldSpace;
		Params.PriorVelocity      = FVector::VectorPlaneProject(CurrentVelocity, MovementNormal);
		Params.PriorOrientation   = StartingSyncState->GetOrientation_WorldSpace();
		Params.GroundNormal       = MovementNormal;
		Params.TurningRate        = SharedSettings->TurningRate;
		Params.TurningBoost       = SharedSettings->TurningBoost;
		Params.MaxSpeed           = GetMaxSpeed();
		Params.Acceleration       = GetAcceleration();
		Params.Deceleration       = SharedSettings->Deceleration;
		Params.DeltaSeconds       = DeltaSeconds;
		Params.WorldToGravityQuat = WorldToGravityTransform;
		Params.UpDirection        = UpDirection;
		Params.bUseAccelerationForVelocityMove = SharedSettings->bUseAccelerationForVelocityMove;

		if (Params.MoveInput.SizeSquared() > 0.f && !UMovementUtils::IsExceedingMaxSpeed(Params.PriorVelocity, GetMaxSpeed()))
		{
			Params.Friction = SharedSettings->GroundFriction;
		}
		else
		{
			Params.Friction  = SharedSettings->bUseSeparateBrakingFriction ? SharedSettings->BrakingFriction : SharedSettings->GroundFriction;
			Params.Friction *= SharedSettings->BrakingFrictionFactor;
		}

		OutProposedMove = UGroundMovementUtils::ComputeControlledGroundMove(Params);
	}

	if (bMaintainHorizontalGroundVelocity && bWalkableFloor)
	{
		const double CosAngleBetweenUpAndNormal = UpDirection.Dot(LastFloorResult.HitResult.ImpactNormal);
		if (CosAngleBetweenUpAndNormal > UE_SMALL_NUMBER)
		{
			OutProposedMove.LinearVelocity -= UpDirection * OutProposedMove.LinearVelocity.Dot(LastFloorResult.HitResult.ImpactNormal) / CosAngleBetweenUpAndNormal;
		}
	}

	// Special case for standing on a rotating platform: snap to zero if no input and the
	// proposed move is small enough
	if ((GroundDynamicsInfo.AngularVelocityDegrees.Dot(DefaultSimInputs->UpDir) > 1.0f) && CharacterInputs->GetMoveInput_WorldSpace().IsNearlyZero())
	{
		const float ErrorLimit = GetMaxSpeed() * 0.1f;
		if (OutProposedMove.LinearVelocity.SizeSquared() < ErrorLimit * ErrorLimit)
		{
			OutProposedMove.LinearVelocity = FVector::ZeroVector;
		}
	}

	if (SimBlackboard)
	{
		FVector OutDeltaPos = FVector::ZeroVector;
		FFloorCheckResult FloorResult;
		FWaterCheckResult WaterResult;
		UE::ChaosMover::Utils::FWalkingFloorCheckParams CheckParams{
			.TargetHeight       = FloorInterface ? FloorInterface->GetExpectedFloorDistance() : 95.0f,
			.QueryRadius        = FloorInterface ? FloorInterface->GetGroundQueryRadius() : 30.0f,
			.MaxStepHeight      = SharedSettings->MaxStepHeight,
			.MaxWalkSlopeCosine = SharedSettings->GetMaxWalkableSlopeCosine()
		};
		UE::ChaosMover::Utils::GetFloorAndCheckMovement(*StartingSyncState, OutProposedMove, *DefaultSimInputs, DeltaSeconds, CheckParams, FloorResult, WaterResult, OutDeltaPos);

		OutProposedMove.LinearVelocity = (DeltaSeconds > 0.0f) ? (OutDeltaPos / DeltaSeconds) : FVector::ZeroVector;

		GroundDynamicsInfo = UE::ChaosMover::FGroundDynamicsInfo(FloorResult);
		SimBlackboard->Set(CommonBlackboard::LastFloorResult, FloorResult);
		SimBlackboard->Set(UE::ChaosMover::Blackboard::GroundDynamicsInfo, GroundDynamicsInfo);
		SimBlackboard->Set(CommonBlackboard::LastWaterResult, WaterResult);
	}
}

// ---------------------------------------------------------------------------
// IChaosMotionParametersInterface
// ---------------------------------------------------------------------------

float UChaosCharacterWalkingSource::GetMaxSpeed() const
{
	if (MaxSpeedOverride.IsSet())
	{
		return MaxSpeedOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->MaxSpeed;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterWalkingSource (%ls): Unable to read MaxSpeed from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterWalkingSource::OverrideMaxSpeed(float Value)
{
	MaxSpeedOverride = Value;
}

void UChaosCharacterWalkingSource::ClearMaxSpeedOverride()
{
	MaxSpeedOverride.Reset();
}

float UChaosCharacterWalkingSource::GetAcceleration() const
{
	if (AccelerationOverride.IsSet())
	{
		return AccelerationOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->Acceleration;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterWalkingSource (%ls): Unable to read Acceleration from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterWalkingSource::OverrideAcceleration(float Value)
{
	AccelerationOverride = Value;
}

void UChaosCharacterWalkingSource::ClearAccelerationOverride()
{
	AccelerationOverride.Reset();
}

