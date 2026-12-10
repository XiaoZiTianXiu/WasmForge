// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Sources/ChaosCharacterFlyingSource.h"

#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/ChaosCharacterInputs.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "MoveLibrary/AirMovementUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverComponent.h"
#include "MoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterFlyingSource)

// ---------------------------------------------------------------------------
// UChaosMoverSourceBase overrides
// ---------------------------------------------------------------------------

void UChaosCharacterFlyingSource::OnModeRegistered(const FName ModeName)
{
	if (UMoverComponent* MoverComp = GetTypedOuter<UMoverComponent>())
	{
		TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = MoverComp->FindSharedSettings<USharedChaosCharacterMovementSettings>();
		if (ensureMsgf(SharedSettingsPtr,
			TEXT("UChaosCharacterFlyingSource failed to find USharedChaosCharacterMovementSettings on %s. Movement may not function properly."),
			*GetPathNameSafe(this)))
		{
			SharedSettingsWeakPtr = SharedSettingsPtr.Get();
		}
	}

}

void UChaosCharacterFlyingSource::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
	MaxSpeedOverride.Reset();
	AccelerationOverride.Reset();
}

void UChaosCharacterFlyingSource::GenerateMove_Async(
	const FMoverTickStartData& StartState,
	const FMoverTimeStep& TimeStep,
	UMoverBlackboard* SimBlackboard,
	FProposedMove& OutProposedMove)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosCharacterFlyingSource_GenerateMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "No Simulation set on UChaosCharacterFlyingSource. Check you have a Chaos Backend.");
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	const FCharacterDefaultInputs* CharacterInputs = StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (!DefaultSimInputs || !CharacterInputs)
	{
		CHAOSMOVER_STEP_LOGF(Warning, Simulation, TimeStep, "UChaosCharacterFlyingSource requires FChaosMoverSimulationDefaultInputs (%ls) and FCharacterDefaultInputs (%ls).",
			DefaultSimInputs ? TEXT("present") : TEXT("missing"),
			CharacterInputs ? TEXT("present") : TEXT("missing"));
		return;
	}

	TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin();
	if (!SharedSettingsStrongPtr)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCharacterFlyingSource unable to read from shared settings (USharedChaosCharacterMovementSettings).");
		return;
	}
	const USharedChaosCharacterMovementSettings* SharedSettings = SharedSettingsStrongPtr.Get();
	check(SharedSettings);

	const FMoverDefaultSyncState* StartingSyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	check(StartingSyncState);

	const UChaosCompositeMovementMode* OwningMode = GetTypedOuter<UChaosCompositeMovementMode>();
	const IChaosCharacterOrientationInterface* OrientationInterface = OwningMode
		? Cast<const IChaosCharacterOrientationInterface>(OwningMode->MoveExecutor) : nullptr;
	const bool bShouldRemainUpright = OrientationInterface && OrientationInterface->ShouldCharacterRemainUpright();

	const float DeltaSeconds = TimeStep.StepMs * 0.001f;

	FFreeMoveParams Params;
	Params.MoveInputType = CharacterInputs->GetMoveInputType();
	Params.MoveInput     = CharacterInputs->GetMoveInput_WorldSpace();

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

	Params.OrientationIntent               = IntendedOrientation_WorldSpace;
	Params.PriorVelocity                   = StartingSyncState->GetVelocity_WorldSpace();
	Params.PriorOrientation                = StartingSyncState->GetOrientation_WorldSpace();
	Params.TurningRate                     = SharedSettings->TurningRate;
	Params.TurningBoost                    = SharedSettings->TurningBoost;
	Params.MaxSpeed                        = GetMaxSpeed();
	Params.Acceleration                    = GetAcceleration();
	Params.Deceleration                    = SharedSettings->Deceleration;
	Params.DeltaSeconds                    = DeltaSeconds;
	Params.WorldToGravityQuat              = WorldToGravityTransform;
	Params.bUseAccelerationForVelocityMove = SharedSettings->bUseAccelerationForVelocityMove;

	OutProposedMove = UAirMovementUtils::ComputeControlledFreeMove(Params);

	// Flying mode performs no floor checks -- clear any stale results from the blackboard.
	if (SimBlackboard)
	{
		SimBlackboard->Invalidate(CommonBlackboard::LastFloorResult);
		SimBlackboard->Invalidate(CommonBlackboard::LastWaterResult);
		SimBlackboard->Invalidate(UE::ChaosMover::Blackboard::GroundDynamicsInfo);
	}
}

// ---------------------------------------------------------------------------
// IChaosMotionParametersInterface
// ---------------------------------------------------------------------------

float UChaosCharacterFlyingSource::GetMaxSpeed() const
{
	if (MaxSpeedOverride.IsSet())
	{
		return MaxSpeedOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->MaxSpeed;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterFlyingSource (%ls): Unable to read MaxSpeed from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterFlyingSource::OverrideMaxSpeed(float Value)
{
	MaxSpeedOverride = Value;
}

void UChaosCharacterFlyingSource::ClearMaxSpeedOverride()
{
	MaxSpeedOverride.Reset();
}

float UChaosCharacterFlyingSource::GetAcceleration() const
{
	if (AccelerationOverride.IsSet())
	{
		return AccelerationOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->Acceleration;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterFlyingSource (%ls): Unable to read Acceleration from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterFlyingSource::OverrideAcceleration(float Value)
{
	AccelerationOverride = Value;
}

void UChaosCharacterFlyingSource::ClearAccelerationOverride()
{
	AccelerationOverride.Reset();
}
