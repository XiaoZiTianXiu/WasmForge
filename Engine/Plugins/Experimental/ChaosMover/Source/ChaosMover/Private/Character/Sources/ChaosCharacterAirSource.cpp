// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Sources/ChaosCharacterAirSource.h"

#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverConsoleVariables.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/ChaosCharacterInputs.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "MoveLibrary/AirMovementUtils.h"
#include "MoveLibrary/ConstrainedMoveUtils.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverComponent.h"
#include "MoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterAirSource)

// ---------------------------------------------------------------------------
// UChaosMoverSourceBase overrides
// ---------------------------------------------------------------------------

void UChaosCharacterAirSource::OnModeRegistered(const FName ModeName)
{
	if (UMoverComponent* MoverComp = GetTypedOuter<UMoverComponent>())
	{
		TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = MoverComp->FindSharedSettings<USharedChaosCharacterMovementSettings>();
		if (ensureMsgf(SharedSettingsPtr,
			TEXT("UChaosCharacterAirSource failed to find USharedChaosCharacterMovementSettings on %s. Movement may not function properly."),
			*GetPathNameSafe(this)))
		{
			SharedSettingsWeakPtr = SharedSettingsPtr.Get();
		}
	}

}

void UChaosCharacterAirSource::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
	MaxSpeedOverride.Reset();
	AccelerationOverride.Reset();
}

void UChaosCharacterAirSource::GenerateMove_Async(
	const FMoverTickStartData& StartState,
	const FMoverTimeStep& TimeStep,
	UMoverBlackboard* SimBlackboard,
	FProposedMove& OutProposedMove)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosCharacterAirSource_GenerateMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "No Simulation set on UChaosCharacterAirSource. Check you have a Chaos Backend.");
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	const FCharacterDefaultInputs* CharacterInputs = StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (!DefaultSimInputs)
	{
		CHAOSMOVER_STEP_LOGF(Warning, Simulation, TimeStep, "UChaosCharacterAirSource requires FChaosMoverSimulationDefaultInputs.");
		return;
	}

	TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin();
	if (!SharedSettingsStrongPtr)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCharacterAirSource unable to read from shared settings (USharedChaosCharacterMovementSettings).");
		return;
	}
	const USharedChaosCharacterMovementSettings* SharedSettings = SharedSettingsStrongPtr.Get();
	check(SharedSettings);

	const FMoverDefaultSyncState* StartingSyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	check(StartingSyncState);

	// Executor interface parameters -- safe to access here because the mode is pinned during simulation ticks.
	const UChaosCompositeMovementMode* OwningMode = GetTypedOuter<UChaosCompositeMovementMode>();
	const IChaosCharacterFloorInterface* FloorInterface = OwningMode
		? Cast<const IChaosCharacterFloorInterface>(OwningMode->MoveExecutor) : nullptr;
	const IChaosCharacterOrientationInterface* OrientationInterface = OwningMode
		? Cast<const IChaosCharacterOrientationInterface>(OwningMode->MoveExecutor) : nullptr;
	const bool bShouldRemainUpright = OrientationInterface && OrientationInterface->ShouldCharacterRemainUpright();


	const float DeltaSeconds = TimeStep.StepMs * 0.001f;

	// Velocity limits exclude the vertical component -- it is managed separately by terminal velocity logic.
	const FVector StartVelocity           = StartingSyncState->GetVelocity_WorldSpace();
	const FVector StartHorizontalVelocity = FVector::VectorPlaneProject(StartVelocity, DefaultSimInputs->UpDir);

	FFreeMoveParams Params;

	const FChaosMoverRequestedMoveInputs* RequestedMove = StartState.InputCmd.InputCollection.FindDataByType<FChaosMoverRequestedMoveInputs>();
	if (RequestedMove)
	{
		Params.MoveInputType = EMoveInputType::DirectionalIntent;
		const float MaxSpeed = GetMaxSpeed();
		const FVector DirInput = MaxSpeed > 0.f ? (RequestedMove->RequestedVelocity / MaxSpeed).GetSafeNormal() : FVector::ZeroVector;
		constexpr bool bMaintainInputMagnitude = true;
		Params.MoveInput = UPlanarConstraintUtils::ConstrainDirectionToPlane(FPlanarConstraint(), DirInput, bMaintainInputMagnitude);
	}
	else if (CharacterInputs)
	{
		Params.MoveInputType = CharacterInputs->GetMoveInputType();
		constexpr bool bMaintainInputMagnitude = true;
		Params.MoveInput = UPlanarConstraintUtils::ConstrainDirectionToPlane(FPlanarConstraint(), CharacterInputs->GetMoveInput_WorldSpace(), bMaintainInputMagnitude);
	}

	Params.MoveInput *= AirControlPercentage;
	// Vertical input is ignored while falling; directional intent is horizontal only.
	Params.MoveInput = FVector::VectorPlaneProject(Params.MoveInput, DefaultSimInputs->UpDir);

	FRotator IntendedOrientation_WorldSpace;
	if (!CharacterInputs || CharacterInputs->OrientationIntent.IsNearlyZero() || !bShouldApplyAngularVelocityToTarget)
	{
		IntendedOrientation_WorldSpace = StartingSyncState->GetOrientation_WorldSpace();

		if (bShouldRemainUpright)
		{
			IntendedOrientation_WorldSpace = FRotator(FQuat::FindBetweenVectors(IntendedOrientation_WorldSpace.RotateVector(DefaultSimInputs->UpDir), DefaultSimInputs->UpDir) * IntendedOrientation_WorldSpace.Quaternion());
		}

		const float AngularFrictionFactor = FMath::Clamp(1.0f - FallingAngularFriction * DeltaSeconds, 0.0f, 1.0f);
		FVector AngularVelocityToApply = AngularFrictionFactor * StartingSyncState->GetAngularVelocityDegrees_WorldSpace();
		if (bShouldRemainUpright)
		{
			AngularVelocityToApply = AngularVelocityToApply.ProjectOnToNormal(DefaultSimInputs->UpDir);
		}
		IntendedOrientation_WorldSpace = FRotator(UMovementUtils::ApplyAngularVelocityToQuat(IntendedOrientation_WorldSpace.Quaternion(), AngularVelocityToApply, DeltaSeconds));
	}
	else
	{
		if (bShouldRemainUpright)
		{
			IntendedOrientation_WorldSpace = CharacterInputs->GetOrientationIntentDir_WorldSpace().ToOrientationRotator();
			IntendedOrientation_WorldSpace = FRotator(FQuat::FindBetweenVectors(IntendedOrientation_WorldSpace.RotateVector(DefaultSimInputs->UpDir), DefaultSimInputs->UpDir) * IntendedOrientation_WorldSpace.Quaternion());
		}
		else
		{
			IntendedOrientation_WorldSpace = StartingSyncState->GetOrientation_WorldSpace();
		}
	}

	FQuat WorldToGravityTransform = FQuat::FindBetweenNormals(FVector::UpVector, DefaultSimInputs->UpDir);
	IntendedOrientation_WorldSpace = UMovementUtils::ApplyGravityToOrientationIntent(
		IntendedOrientation_WorldSpace, WorldToGravityTransform, /* bShouldRemainUpright = */ bShouldRemainUpright);

	Params.OrientationIntent               = IntendedOrientation_WorldSpace;
	Params.PriorVelocity                   = StartHorizontalVelocity;
	Params.PriorOrientation                = StartingSyncState->GetOrientation_WorldSpace();
	Params.DeltaSeconds                    = DeltaSeconds;
	Params.TurningRate                     = SharedSettings->TurningRate;
	Params.TurningBoost                    = SharedSettings->TurningBoost;
	Params.MaxSpeed                        = GetMaxSpeed();
	Params.Acceleration                    = GetAcceleration();
	Params.Deceleration                    = FallingDeceleration;
	Params.WorldToGravityQuat              = WorldToGravityTransform;
	Params.bUseAccelerationForVelocityMove = SharedSettings->bUseAccelerationForVelocityMove;
	Params.Friction                        = FallingLateralFriction;

	// Check if any current velocity values are over our terminal velocity -- if so limit the
	// move input in that direction and apply OverTerminalVelocityFallingDeceleration.
	if (Params.MoveInput.Dot(StartVelocity) > 0.f && StartHorizontalVelocity.Size() >= TerminalMovementPlaneSpeed)
	{
		Params.Deceleration = OverTerminalSpeedFallingDeceleration;
	}

	OutProposedMove = UAirMovementUtils::ComputeControlledFreeMove(Params);
	const FVector VelocityWithGravity = bIgnoreGravity
		? StartVelocity
		: StartVelocity + UMovementUtils::ComputeVelocityFromGravity(DefaultSimInputs->Gravity, DeltaSeconds);

	// If we are going faster than TerminalVerticalVelocity apply VerticalFallingDeceleration,
	// otherwise reset Z velocity to before we applied deceleration.
	if (VelocityWithGravity.GetAbs().Dot(DefaultSimInputs->UpDir) > TerminalVerticalSpeed)
	{
		if (bShouldClampTerminalVerticalSpeed)
		{
			const float ClampedVerticalSpeed = FMath::Sign(VelocityWithGravity.Dot(DefaultSimInputs->UpDir)) * TerminalVerticalSpeed;
			UMovementUtils::SetGravityVerticalComponent(OutProposedMove.LinearVelocity, ClampedVerticalSpeed, DefaultSimInputs->UpDir);
		}
		else
		{
			float DesiredDeceleration = FMath::Abs(TerminalVerticalSpeed - VelocityWithGravity.GetAbs().Dot(DefaultSimInputs->UpDir)) / DeltaSeconds;
			float DecelerationToApply = FMath::Min(DesiredDeceleration, VerticalFallingDeceleration);
			DecelerationToApply = FMath::Sign(VelocityWithGravity.Dot(DefaultSimInputs->UpDir)) * DecelerationToApply * DeltaSeconds;
			FVector MaxUpDirVelocity = VelocityWithGravity * DefaultSimInputs->UpDir - (DefaultSimInputs->UpDir * DecelerationToApply);
			UMovementUtils::SetGravityVerticalComponent(OutProposedMove.LinearVelocity, MaxUpDirVelocity.Dot(DefaultSimInputs->UpDir), DefaultSimInputs->UpDir);
		}
	}
	else
	{
		UMovementUtils::SetGravityVerticalComponent(OutProposedMove.LinearVelocity, VelocityWithGravity.Dot(DefaultSimInputs->UpDir), DefaultSimInputs->UpDir);
	}

	if (!UE::ChaosMover::CVars::bEnablePreSimGroundCheck)
	{
		if (SimBlackboard)
		{
			FFloorCheckResult FloorResult;
			FWaterCheckResult WaterResult;

			UE::ChaosMover::Utils::FFloorSweepParams SweepParams{
				.ResponseParams     = DefaultSimInputs->CollisionResponseParams,
				.QueryParams        = DefaultSimInputs->CollisionQueryParams,
				.Location           = StartingSyncState->GetLocation_WorldSpace(),
				.DeltaPos           = OutProposedMove.LinearVelocity * DeltaSeconds,
				.UpDir              = DefaultSimInputs->UpDir,
				.World              = DefaultSimInputs->World,
				.QueryDistance      = 1.5f * (FloorInterface ? FloorInterface->GetExpectedFloorDistance() : 95.0f),
				.QueryRadius        = FloorInterface ? FloorInterface->GetFloorQueryRadius() : 0.0f,
				.MaxWalkSlopeCosine = FloorInterface ? FloorInterface->GetMaxWalkSlopeCosine() : 0.707f,
				.TargetHeight       = FloorInterface ? FloorInterface->GetExpectedFloorDistance() : 95.0f,
				.CollisionChannel   = DefaultSimInputs->CollisionChannel
			};

			UE::ChaosMover::Utils::FloorSweep_Internal(SweepParams, FloorResult, WaterResult);

			SimBlackboard->Set(CommonBlackboard::LastFloorResult, FloorResult);
			SimBlackboard->Set(CommonBlackboard::LastWaterResult, WaterResult);
			SimBlackboard->Set(UE::ChaosMover::Blackboard::GroundDynamicsInfo, UE::ChaosMover::FGroundDynamicsInfo(FloorResult));
		}
	}
}

// ---------------------------------------------------------------------------
// IChaosMotionParametersInterface
// ---------------------------------------------------------------------------

float UChaosCharacterAirSource::GetMaxSpeed() const
{
	if (MaxSpeedOverride.IsSet())
	{
		return MaxSpeedOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->MaxSpeed;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterAirSource (%ls): Unable to read MaxSpeed from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterAirSource::OverrideMaxSpeed(float Value)
{
	MaxSpeedOverride = Value;
}

void UChaosCharacterAirSource::ClearMaxSpeedOverride()
{
	MaxSpeedOverride.Reset();
}

float UChaosCharacterAirSource::GetAcceleration() const
{
	if (AccelerationOverride.IsSet())
	{
		return AccelerationOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->Acceleration;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterAirSource (%ls): Unable to read Acceleration from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterAirSource::OverrideAcceleration(float Value)
{
	AccelerationOverride = Value;
}

void UChaosCharacterAirSource::ClearAccelerationOverride()
{
	AccelerationOverride.Reset();
}
