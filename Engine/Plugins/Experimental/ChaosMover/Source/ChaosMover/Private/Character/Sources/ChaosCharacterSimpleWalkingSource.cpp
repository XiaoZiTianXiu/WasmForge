// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Sources/ChaosCharacterSimpleWalkingSource.h"

#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/ChaosCharacterInputs.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverComponent.h"
#include "MoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterSimpleWalkingSource)

// ---------------------------------------------------------------------------
// UChaosMoverSourceBase overrides
// ---------------------------------------------------------------------------

void UChaosCharacterSimpleWalkingSource::OnModeRegistered(const FName ModeName)
{
	if (UMoverComponent* MoverComp = GetTypedOuter<UMoverComponent>())
	{
		TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = MoverComp->FindSharedSettings<USharedChaosCharacterMovementSettings>();
		if (ensureMsgf(SharedSettingsPtr,
			TEXT("UChaosCharacterSimpleWalkingSource failed to find USharedChaosCharacterMovementSettings on %s. Movement may not function properly."),
			*GetPathNameSafe(this)))
		{
			SharedSettingsWeakPtr = SharedSettingsPtr.Get();
		}
	}

}

void UChaosCharacterSimpleWalkingSource::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
	MaxSpeedOverride.Reset();
	AccelerationOverride.Reset();
}

void UChaosCharacterSimpleWalkingSource::GenerateMove_Async(
	const FMoverTickStartData& StartState,
	const FMoverTimeStep& TimeStep,
	UMoverBlackboard* SimBlackboard,
	FProposedMove& OutProposedMove)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosCharacterSimpleWalkingSource_GenerateMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "No Simulation set on ChaosCharacterSimpleWalkingSource. Check you have a Chaos Backend");
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	const FCharacterDefaultInputs* CharacterInputs = StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (!DefaultSimInputs || !CharacterInputs)
	{
		CHAOSMOVER_STEP_LOGF(Warning, Simulation, TimeStep, "ChaosCharacterSimpleWalkingSource requires FChaosMoverSimulationDefaultInputs (%ls) and FCharacterDefaultInputs (%ls)",
			DefaultSimInputs ? TEXT("present") : TEXT("missing"),
			CharacterInputs ? TEXT("present") : TEXT("missing"));
		return;
	}

	TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin();
	if (!SharedSettingsStrongPtr)
	{
		UE_LOGF(LogChaosMover, Warning, "ChaosCharacterSimpleWalkingSource unable to read from shared settings (USharedChaosCharacterMovementSettings)");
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
	if (DeltaSeconds <= FLT_EPSILON)
	{
		return;
	}

	const FVector UpDirection = DefaultSimInputs->UpDir;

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

	const FQuat WorldToGravityTransform = FQuat::FindBetweenNormals(FVector::UpVector, UpDirection);
	IntendedOrientation_WorldSpace = UMovementUtils::ApplyGravityToOrientationIntent(
		IntendedOrientation_WorldSpace, WorldToGravityTransform, /* bShouldRemainUpright = */ bShouldRemainUpright);

	const FVector CurrentVelocity = StartingSyncState->GetVelocity_WorldSpace() - GroundDynamicsInfo.LinearVelocity;
	const FVector CurrentVelocityInMovementPlane = FVector::VectorPlaneProject(CurrentVelocity, MovementNormal);

	FVector DesiredVelocity = CharacterInputs->GetMoveInput_WorldSpace();
	const EMoveInputType MoveInputType = CharacterInputs->GetMoveInputType();

	// Strip vertical component but preserve input magnitude.
	const float DesiredVelMag = DesiredVelocity.Length();
	DesiredVelocity -= DesiredVelocity.ProjectOnTo(UpDirection);
	const float DesiredVel2DSq = DesiredVelocity.SquaredLength();
	if (DesiredVel2DSq > UE_SMALL_NUMBER)
	{
		DesiredVelocity *= DesiredVelMag / FMath::Sqrt(DesiredVel2DSq);
	}

	// Project onto movement plane while preserving magnitude.
	const float DesiredVelMagAfterUp = DesiredVelocity.Length();
	DesiredVelocity = FVector::VectorPlaneProject(DesiredVelocity, MovementNormal);
	const float DesiredVelPlaneSq = DesiredVelocity.SquaredLength();
	if (DesiredVelPlaneSq > UE_SMALL_NUMBER)
	{
		DesiredVelocity *= DesiredVelMagAfterUp / FMath::Sqrt(DesiredVelPlaneSq);
	}

	const float MaxMoveSpeed = GetMaxSpeed();
	switch (MoveInputType)
	{
	case EMoveInputType::DirectionalIntent:
		OutProposedMove.DirectionIntent = DesiredVelocity;
		DesiredVelocity *= MaxMoveSpeed;
		break;
	case EMoveInputType::Velocity:
		DesiredVelocity = DesiredVelocity.GetClampedToMaxSize(MaxMoveSpeed);
		OutProposedMove.DirectionIntent = MaxMoveSpeed > UE_KINDA_SMALL_NUMBER ? (DesiredVelocity / MaxMoveSpeed) : FVector::ZeroVector;
		break;
	case EMoveInputType::None:
	case EMoveInputType::Invalid:
	default:
		OutProposedMove.DirectionIntent = FVector::ZeroVector;
		DesiredVelocity = FVector::ZeroVector;
		break;
	}

	DesiredVelocity = FVector::VectorPlaneProject(DesiredVelocity, MovementNormal);
	OutProposedMove.bHasDirIntent = !OutProposedMove.DirectionIntent.IsNearlyZero();

	const FQuat CurrentFacing = StartingSyncState->GetOrientation_WorldSpace().Quaternion();
	const FQuat DesiredFacing = IntendedOrientation_WorldSpace.Quaternion();

	OutProposedMove.LinearVelocity        = CurrentVelocityInMovementPlane;
	OutProposedMove.AngularVelocityDegrees = StartingSyncState->GetAngularVelocityDegrees_WorldSpace();

	FMoverTickStartData& MutableStartState = const_cast<FMoverTickStartData&>(StartState);
	ApplyWalkMove(MutableStartState, DeltaSeconds, DesiredVelocity, DesiredFacing, CurrentFacing,
		OutProposedMove.AngularVelocityDegrees, OutProposedMove.LinearVelocity);

	if (bMaintainHorizontalGroundVelocity && bWalkableFloor)
	{
		const double CosAngleBetweenUpAndNormal = UpDirection.Dot(LastFloorResult.HitResult.ImpactNormal);
		if (CosAngleBetweenUpAndNormal > UE_SMALL_NUMBER)
		{
			OutProposedMove.LinearVelocity -= UpDirection * OutProposedMove.LinearVelocity.Dot(LastFloorResult.HitResult.ImpactNormal) / CosAngleBetweenUpAndNormal;
		}
	}

	// Special case: standing on a rotating platform with no input -- snap small errors to zero.
	if ((GroundDynamicsInfo.AngularVelocityDegrees.Dot(UpDirection) > 1.0f) && CharacterInputs->GetMoveInput_WorldSpace().IsNearlyZero())
	{
		const float ErrorLimit = MaxMoveSpeed * 0.1f;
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
		UE::ChaosMover::Utils::GetFloorAndCheckMovement(
			*StartingSyncState,
			OutProposedMove,
			*DefaultSimInputs,
			DeltaSeconds,
			CheckParams,
			FloorResult,
			WaterResult,
			OutDeltaPos);

		OutProposedMove.LinearVelocity = (DeltaSeconds > 0.0f) ? (OutDeltaPos / DeltaSeconds) : FVector::ZeroVector;

		GroundDynamicsInfo = UE::ChaosMover::FGroundDynamicsInfo(FloorResult);
		SimBlackboard->Set(CommonBlackboard::LastFloorResult, FloorResult);
		SimBlackboard->Set(UE::ChaosMover::Blackboard::GroundDynamicsInfo, GroundDynamicsInfo);
		SimBlackboard->Set(CommonBlackboard::LastWaterResult, WaterResult);
	}
}

void UChaosCharacterSimpleWalkingSource::ApplyWalkMove(
	FMoverTickStartData& StartState,
	float DeltaSeconds,
	const FVector& DesiredVelocity,
	const FQuat& DesiredFacing,
	const FQuat& CurrentFacing,
	FVector& InOutAngularVelocityDegrees,
	FVector& InOutVelocity)
{
	InOutVelocity = DesiredVelocity;

	const FQuat ToFacing = CurrentFacing.Inverse() * DesiredFacing;
	InOutAngularVelocityDegrees = DeltaSeconds > 0.0f
		? FMath::RadiansToDegrees(ToFacing.ToRotationVector() / DeltaSeconds)
		: FVector::ZeroVector;
}

// ---------------------------------------------------------------------------
// IChaosMotionParametersInterface
// ---------------------------------------------------------------------------

float UChaosCharacterSimpleWalkingSource::GetMaxSpeed() const
{
	if (MaxSpeedOverride.IsSet())
	{
		return MaxSpeedOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->MaxSpeed;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterSimpleWalkingSource (%ls): Unable to read MaxSpeed from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterSimpleWalkingSource::OverrideMaxSpeed(float Value)
{
	MaxSpeedOverride = Value;
}

void UChaosCharacterSimpleWalkingSource::ClearMaxSpeedOverride()
{
	MaxSpeedOverride.Reset();
}

float UChaosCharacterSimpleWalkingSource::GetAcceleration() const
{
	if (AccelerationOverride.IsSet())
	{
		return AccelerationOverride.GetValue();
	}

	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->Acceleration;
	}

	UE_LOGF(LogChaosMover, Warning, "UChaosCharacterSimpleWalkingSource (%ls): Unable to read Acceleration from shared settings.", *GetName());
	return 0.0f;
}

void UChaosCharacterSimpleWalkingSource::OverrideAcceleration(float Value)
{
	AccelerationOverride = Value;
}

void UChaosCharacterSimpleWalkingSource::ClearAccelerationOverride()
{
	AccelerationOverride.Reset();
}
