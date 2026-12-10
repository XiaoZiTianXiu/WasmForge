// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Sources/ChaosCharacterSwimmingSource.h"

#include "Components/CapsuleComponent.h"
#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverConsoleVariables.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/ChaosCharacterInputs.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverComponent.h"
#include "MoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterSwimmingSource)

// ---------------------------------------------------------------------------
// UChaosMoverSourceBase overrides
// ---------------------------------------------------------------------------

void UChaosCharacterSwimmingSource::OnModeRegistered(const FName ModeName)
{
	if (UMoverComponent* MoverComp = GetTypedOuter<UMoverComponent>())
	{
		TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = MoverComp->FindSharedSettings<USharedChaosCharacterMovementSettings>();
		if (ensureMsgf(SharedSettingsPtr,
			TEXT("UChaosCharacterSwimmingSource failed to find USharedChaosCharacterMovementSettings on %s. Movement may not function properly."),
			*GetPathNameSafe(this)))
		{
			SharedSettingsWeakPtr = SharedSettingsPtr.Get();
		}

		if (const AActor* Owner = MoverComp->GetOwner())
		{
			if (const UCapsuleComponent* Capsule = Owner->FindComponentByClass<UCapsuleComponent>())
			{
				OriginalHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
			}
		}
	}

}

void UChaosCharacterSwimmingSource::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
	MaxSpeedOverride.Reset();
	AccelerationOverride.Reset();
}

void UChaosCharacterSwimmingSource::GenerateMove_Async(
	const FMoverTickStartData& StartState,
	const FMoverTimeStep& TimeStep,
	UMoverBlackboard* SimBlackboard,
	FProposedMove& OutProposedMove)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosCharacterSwimmingSource_GenerateMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "No Simulation set on UChaosCharacterSwimmingSource. Check you have a Chaos Backend.");
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	if (!ensureMsgf(DefaultSimInputs, TEXT("UChaosCharacterSwimmingSource requires FChaosMoverSimulationDefaultInputs %s"), *Simulation->DescribeNetContext(TimeStep)))
	{
		return;
	}

	const FCharacterDefaultInputs* CharacterInputs = StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (!ensureMsgf(CharacterInputs, TEXT("UChaosCharacterSwimmingSource requires FCharacterDefaultInputs")))
	{
		return;
	}

	const FMoverDefaultSyncState* StartingSyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!ensureMsgf(StartingSyncState, TEXT("UChaosCharacterSwimmingSource requires FMoverDefaultSyncState")))
	{
		return;
	}

	TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin();
	if (!SharedSettingsStrongPtr)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCharacterSwimmingSource unable to read from shared settings (USharedChaosCharacterMovementSettings).");
		return;
	}
	const USharedChaosCharacterMovementSettings* SharedSettings = SharedSettingsStrongPtr.Get();
	check(SharedSettings);

	const UChaosCompositeMovementMode* OwningMode = GetTypedOuter<UChaosCompositeMovementMode>();
	const IChaosCharacterFloorInterface* FloorInterface = OwningMode
		? Cast<const IChaosCharacterFloorInterface>(OwningMode->MoveExecutor) : nullptr;
	const IChaosCharacterOrientationInterface* OrientationInterface = OwningMode
		? Cast<const IChaosCharacterOrientationInterface>(OwningMode->MoveExecutor) : nullptr;
	const bool bShouldRemainUpright = OrientationInterface && OrientationInterface->ShouldCharacterRemainUpright();

	const float DeltaSeconds = TimeStep.StepMs * 0.001f;
	const float HalfHeight = DefaultSimInputs->PawnCollisionHalfHeight;
	FVector Velocity = StartingSyncState->GetVelocity_WorldSpace();

	FFloorCheckResult FloorResult;
	FWaterCheckResult WaterResult;

	if (UE::ChaosMover::CVars::bEnablePreSimGroundCheck)
	{
		// Executor's UpdateCurrentFloor (PreSim tick) already wrote these to the blackboard.
		if (SimBlackboard)
		{
			SimBlackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult);
			SimBlackboard->TryGet(CommonBlackboard::LastWaterResult, WaterResult);
		}
	}
	else
	{
		if (SimBlackboard)
		{
			SimBlackboard->Invalidate(CommonBlackboard::LastFloorResult);
			SimBlackboard->Invalidate(CommonBlackboard::LastWaterResult);
		}

		const float QueryDistance = 2.0f * HalfHeight;
		const FVector DeltaPos = Velocity * DeltaSeconds;

		UE::ChaosMover::Utils::FFloorSweepParams SweepParams{
			.ResponseParams     = DefaultSimInputs->CollisionResponseParams,
			.QueryParams        = DefaultSimInputs->CollisionQueryParams,
			.Location           = StartingSyncState->GetLocation_WorldSpace(),
			.DeltaPos           = DeltaPos,
			.UpDir              = DefaultSimInputs->UpDir,
			.World              = DefaultSimInputs->World,
			.QueryDistance      = QueryDistance,
			.QueryRadius        = FMath::Min(FloorInterface ? FloorInterface->GetGroundQueryRadius() : 30.0f, FMath::Max(DefaultSimInputs->PawnCollisionRadius - 5.0f, 0.0f)),
			.MaxWalkSlopeCosine = FloorInterface ? FloorInterface->GetMaxWalkSlopeCosine() : 0.707f,
			.TargetHeight       = FloorInterface ? FloorInterface->GetExpectedFloorDistance() : 95.0f,
			.CollisionChannel   = DefaultSimInputs->CollisionChannel
		};

		UE::ChaosMover::Utils::FloorSweep_Internal(SweepParams, FloorResult, WaterResult);

		if (SimBlackboard)
		{
			SimBlackboard->Set(CommonBlackboard::LastFloorResult, FloorResult);
			SimBlackboard->Set(UE::ChaosMover::Blackboard::GroundDynamicsInfo, UE::ChaosMover::FGroundDynamicsInfo(FloorResult));
		}
	}

	if (WaterResult.IsSwimmableVolume())
	{
		FUpdateWaterSplineDataParams SplineParams;
		SplineParams.TargetImmersionDepth       = SwimmingIdealImmersionDepth;
		SplineParams.WaterVelocityDepthForMax    = SurfaceSwimmingWaterControlSettings.WaterVelocityDepthForMax;
		SplineParams.WaterVelocityMinMultiplier  = SurfaceSwimmingWaterControlSettings.WaterVelocityMinMultiplier;
		SplineParams.PlayerVelocity              = StartingSyncState->GetVelocity_WorldSpace();
		SplineParams.CapsuleHalfHeight           = HalfHeight;
		SplineParams.PlayerLocation              = StartingSyncState->GetLocation_WorldSpace();

		UWaterMovementUtils::UpdateWaterSplineData(SplineParams, WaterResult);
	}

	if (SimBlackboard)
	{
		SimBlackboard->Set(CommonBlackboard::LastWaterResult, WaterResult);
	}

	// Buoyancy bobbing
	{
		const FWaterFlowSplineData& WaterData = WaterResult.WaterSplineData;

		const float ReciprocalHeight         = 0.5f / HalfHeight;
		const float ReciprocalOriginalHeight  = 0.5f / OriginalHalfHeight;
		const FVector Location = StartingSyncState->GetLocation_WorldSpace();

		const float ImmersionDepth   = WaterData.ImmersionDepth + HalfHeight;
		const float ImmersionPercent = FMath::Clamp(ImmersionDepth * ReciprocalHeight, UE_KINDA_SMALL_NUMBER, 1.f);
		const float IdealDepth       = SwimmingIdealImmersionDepth + HalfHeight;
		const float IdealImmersionPercent = FMath::Clamp(IdealDepth * ReciprocalOriginalHeight, UE_KINDA_SMALL_NUMBER, 1.f);

		const float GravityForce = DefaultSimInputs->Gravity.Z;

		// Buoyancy force counteracts gravity at the ideal immersion depth
		const float BuoyancyForce = -GravityForce / IdealImmersionPercent;

		float BobbingForce = (BuoyancyForce * ImmersionPercent) + GravityForce;
		const float MaxForce = SurfaceSwimmingWaterControlSettings.BobbingMaxForce;
		BobbingForce = FMath::Clamp(BobbingForce, -MaxForce, MaxForce);

		Velocity.Z += BobbingForce * DeltaSeconds;

		// Vertical fluid friction
		if (!FMath::IsNearlyZero(Velocity.Z, (FVector::FReal)0.1f))
		{
			const float IdealDepthTolerance = SurfaceSwimmingWaterControlSettings.BobbingIdealDepthTolerance;
			if (FMath::Sign(Velocity.Z) != FMath::Sign(BobbingForce) || FMath::IsNearlyEqual(ImmersionDepth, IdealDepth, IdealDepthTolerance))
			{
				float FluidFriction = 0.f;
				float ExpDrag = 0.f;
				const bool bFullySubmerged = ImmersionPercent > 1.f;
				if (Velocity.Z > 0)
				{
					FluidFriction = SurfaceSwimmingWaterControlSettings.BobbingFrictionUp;
					ExpDrag       = SurfaceSwimmingWaterControlSettings.BobbingExpDragUp;
				}
				else
				{
					FluidFriction = bFullySubmerged ? SurfaceSwimmingWaterControlSettings.BobbingFrictionDownSubmerged : SurfaceSwimmingWaterControlSettings.BobbingFrictionDown;
					ExpDrag       = bFullySubmerged ? SurfaceSwimmingWaterControlSettings.BobbingExpDragDownSubmerged   : SurfaceSwimmingWaterControlSettings.BobbingExpDragDown;
				}

				FluidFriction *= SurfaceSwimmingWaterControlSettings.BobbingFrictionMultiplier;
				ExpDrag       *= SurfaceSwimmingWaterControlSettings.BobbingExpDragMultiplier;

				Velocity.Z = Velocity.Z * (1.f - FMath::Min(FluidFriction * DeltaSeconds, 1.f));
				Velocity.Z = Velocity.Z * (1.f - FMath::Min(FMath::Abs(Velocity.Z) * FMath::Square(ExpDrag) * DeltaSeconds, 1.f));
			}
		}
	}

	// Vertical speed limit in water
	{
		const float MaxVerticalWaterSpeedUp   = SurfaceSwimmingWaterControlSettings.MaxSpeedUp;
		const float MaxVerticalWaterSpeedDown = SurfaceSwimmingWaterControlSettings.MaxSpeedDown;
		Velocity.Z = FMath::Clamp(Velocity.Z, -FMath::Abs(MaxVerticalWaterSpeedDown), FMath::Abs(MaxVerticalWaterSpeedUp));
	}

	// Player-controlled horizontal move
	{
		const float MaxWaterForce      = SurfaceSwimmingWaterControlSettings.MaxWaterForce;
		const float WaterForceMultiplier = SurfaceSwimmingWaterControlSettings.WaterForceMultiplier * SurfaceSwimmingWaterControlSettings.WaterForceSecondMultiplier;
		const FVector WaterVelocity    = WaterResult.WaterSplineData.WaterVelocity;
		const FVector WaterAcceleration = (WaterVelocity * WaterForceMultiplier).GetClampedToMaxSize(MaxWaterForce);
		const float WaterSpeed         = WaterVelocity.Size();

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

		FWaterMoveParams Params;
		Params.MoveInputType = CharacterInputs->GetMoveInputType();
		Params.MoveInput     = CharacterInputs->GetMoveInput_WorldSpace();

		Params.OrientationIntent = IntendedOrientation_WorldSpace;
		Params.PriorVelocity     = StartingSyncState->GetVelocity_WorldSpace();
		Params.PriorOrientation  = StartingSyncState->GetOrientation_WorldSpace();
		Params.TurningRate       = SharedSettings->TurningRate;
		Params.TurningBoost      = SharedSettings->TurningBoost;
		Params.MaxSpeed          = GetMaxSpeed();
		Params.Acceleration      = GetAcceleration();
		Params.Deceleration      = SharedSettings->Deceleration;
		Params.DeltaSeconds      = DeltaSeconds;
		Params.MoveSpeed         = WaterSpeed;
		Params.MoveAcceleration  = WaterAcceleration;
		Params.WorldToGravityQuat = WorldToGravityTransform;

		OutProposedMove = UWaterMovementUtils::ComputeControlledWaterMove(Params);

		// Use Z velocity calculated above (buoyancy, friction, terminal velocity) for the move's Z component.
		OutProposedMove.LinearVelocity.Z = Velocity.Z;
	}
}

// ---------------------------------------------------------------------------
// IChaosMotionParametersInterface
// ---------------------------------------------------------------------------

float UChaosCharacterSwimmingSource::GetMaxSpeed() const
{
	if (MaxSpeedOverride.IsSet())
	{
		return MaxSpeedOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->MaxSpeed;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterSwimmingSource (%ls): Unable to read MaxSpeed from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterSwimmingSource::OverrideMaxSpeed(float Value)
{
	MaxSpeedOverride = Value;
}

void UChaosCharacterSwimmingSource::ClearMaxSpeedOverride()
{
	MaxSpeedOverride.Reset();
}

float UChaosCharacterSwimmingSource::GetAcceleration() const
{
	if (AccelerationOverride.IsSet())
	{
		return AccelerationOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->Acceleration;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterSwimmingSource (%ls): Unable to read Acceleration from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterSwimmingSource::OverrideAcceleration(float Value)
{
	AccelerationOverride = Value;
}

void UChaosCharacterSwimmingSource::ClearAccelerationOverride()
{
	AccelerationOverride.Reset();
}
