// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Executors/ChaosCharacterWalkingExecutor.h"

#include "Character/ChaosCharacterSimUtils.h"
#include "Chaos/Character/CharacterGroundConstraintSettings.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "Math/UnitConversion.h"
#include "MoverComponent.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/GroundMovementUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterWalkingExecutor)


void UChaosCharacterWalkingExecutor::OnModeRegistered(const FName ModeName)
{
	// We currently only support capsules. Changes will be needed to support other geometry.
	float GeometryGroundToOriginHeight = TargetHeight;
	float GeometryRadius = QueryRadius;
	UE::ChaosMover::GetBodyCapsuleDimensions(this, GeometryGroundToOriginHeight, GeometryRadius);

	TargetHeight = TargetHeightOverride.IsSet() ? TargetHeightOverride.GetValue() : GeometryGroundToOriginHeight;
	QueryRadius = QueryRadiusOverride.IsSet() ? QueryRadiusOverride.GetValue() : FMath::Max(GeometryRadius - 5.0f, 0.0f);

	if (UMoverComponent* MoverComp = GetTypedOuter<UMoverComponent>())
	{
		TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = MoverComp->FindSharedSettings<USharedChaosCharacterMovementSettings>();
		if (ensureMsgf(SharedSettingsPtr, TEXT("%s: Failed to find USharedChaosCharacterMovementSettings. Movement may not function properly."), *GetPathNameSafe(this)))
		{
			SharedSettingsWeakPtr = TWeakObjectPtr<const USharedChaosCharacterMovementSettings>(SharedSettingsPtr);
		}
	}
}

void UChaosCharacterWalkingExecutor::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
}

void UChaosCharacterWalkingExecutor::SetTargetHeightOverride(float InTargetHeight)
{
	TargetHeightOverride = InTargetHeight;
	TargetHeight = InTargetHeight;
}

void UChaosCharacterWalkingExecutor::ClearTargetHeightOverride()
{
	TargetHeightOverride.Reset();
	TargetHeight = GetDefault<UChaosCharacterWalkingExecutor>(GetClass())->TargetHeight;
	float GeometryRadius = QueryRadius;
	UE::ChaosMover::GetBodyCapsuleDimensions(this, TargetHeight, GeometryRadius);
}

void UChaosCharacterWalkingExecutor::ExecuteMove_Async(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosCharacterWalkingExecutor_ExecuteMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCharacterWalkingExecutor (%ls): No Simulation set. Check you have a Chaos Backend.", *GetName());
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	const FCharacterDefaultInputs* CharacterInputs = Params.StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (!DefaultSimInputs || !CharacterInputs)
	{
		CHAOSMOVER_STEP_LOGF(Warning, Simulation, Params.TimeStep, "UChaosCharacterWalkingExecutor (%ls): Requires FChaosMoverSimulationDefaultInputs (%ls) and FCharacterDefaultInputs (%ls).",
			*GetName(),
			DefaultSimInputs ? TEXT("present") : TEXT("missing"),
			CharacterInputs ? TEXT("present") : TEXT("missing"));
		return;
	}

	TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin();
	if (!SharedSettingsStrongPtr)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCharacterWalkingExecutor (%ls): Unable to read from shared settings (USharedChaosCharacterMovementSettings).", *GetName());
		return;
	}
	const USharedChaosCharacterMovementSettings* SharedSettings = SharedSettingsStrongPtr.Get();
	check(SharedSettings);

	FProposedMove ProposedMove = Params.ProposedMove;
	const FMoverDefaultSyncState* StartingSyncState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!StartingSyncState)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCharacterWalkingExecutor (%ls): Requires FMoverDefaultSyncState in the sync state collection.", *GetName());
		return;
	}

	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	OutputSyncState = *StartingSyncState;

	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;
	const FVector UpDirection = DefaultSimInputs->UpDir;
	FVector GroundNormal = UpDirection;

	FFloorCheckResult FloorResult;
	UE::ChaosMover::FGroundDynamicsInfo GroundDynamicsInfo;
	if (const UMoverBlackboard* SimBlackboard = Simulation->GetBlackboard())
	{
		SimBlackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult);
		SimBlackboard->TryGet(UE::ChaosMover::Blackboard::GroundDynamicsInfo, GroundDynamicsInfo);
	}

	if (FloorResult.IsWalkableFloor())
	{
		GroundNormal = FloorResult.HitResult.ImpactNormal;

		FVector TargetPosition = StartingSyncState->GetLocation_WorldSpace();

		// Physics volumes always apply gravity along world Z (FVector::UpVector), not along UpDir.
		const FVector PhysicsObjectGravityVelocity = DefaultSimInputs->PhysicsObjectGravity * FVector::UpVector * DeltaSeconds;

		const FVector ProjectedVelocity = StartingSyncState->GetVelocity_WorldSpace() + DefaultSimInputs->Gravity * DeltaSeconds;
		FVector TargetVelocity = ProjectedVelocity - PhysicsObjectGravityVelocity;

		constexpr float ParallelCosThreshold = 0.999f;
		const bool bNonVerticalVelocity = !FVector::Parallel(TargetVelocity.GetSafeNormal(), UpDirection, ParallelCosThreshold);
		const bool bUseProposedMove = bNonVerticalVelocity || ProposedMove.bHasDirIntent;
		bool bNormalVelocityIntent = false;

		if (bUseProposedMove)
		{
			const FVector ProposedMovePlaneVelocity = ProposedMove.LinearVelocity - ProposedMove.LinearVelocity.ProjectOnToNormal(GroundNormal);

			FVector ProposedNormalVelocity = ProposedMove.LinearVelocity - ProposedMovePlaneVelocity;
			if (ProposedNormalVelocity.SizeSquared() > UE_KINDA_SMALL_NUMBER)
			{
				TargetVelocity += ProposedNormalVelocity - TargetVelocity.ProjectOnToNormal(GroundNormal);
				bNormalVelocityIntent = true;
			}

			TargetPosition += ProposedMovePlaneVelocity * DeltaSeconds;
		}

		FVector ProjectedGroundVelocity = GroundDynamicsInfo.LinearVelocity;
		if (GroundDynamicsInfo.bIsGravityEnabled)
		{
			ProjectedGroundVelocity += PhysicsObjectGravityVelocity;
		}

		const FVector ProjectedRelativeVelocity = TargetVelocity - ProjectedGroundVelocity;
		const float ProjectedRelativeNormalVelocity = FloorResult.HitResult.ImpactNormal.Dot(TargetVelocity - ProjectedGroundVelocity);
		const float ProjectedRelativeVerticalVelocity = GroundNormal.Dot(TargetVelocity - ProjectedGroundVelocity);
		const float VerticalVelocityLimit = bNormalVelocityIntent ? 2.0f / DeltaSeconds : FMath::Abs(GroundNormal.Dot(DefaultSimInputs->Gravity) * DeltaSeconds);

		bool bIsLiftingOffSurface = false;
		if ((ProjectedRelativeNormalVelocity > VerticalVelocityLimit) && GroundDynamicsInfo.bIsMoving && (ProjectedRelativeVerticalVelocity > VerticalVelocityLimit))
		{
			bIsLiftingOffSurface = true;
		}

		const float InitialHeightAboveFloor = FloorResult.FloorDist - GetExpectedFloorDistance();
		const float EndHeightAboveFloor = InitialHeightAboveFloor + ProjectedRelativeVerticalVelocity * DeltaSeconds;
		const bool bIsSteppingDown = InitialHeightAboveFloor > UE_KINDA_SMALL_NUMBER;
		const bool bIsWithinReach = EndHeightAboveFloor <= SharedSettings->MaxStepHeight;
		const bool bIsSupported = bIsWithinReach && !bIsLiftingOffSurface;
		const bool bNeedsVerticalVelocityToTarget = bIsSupported && bIsSteppingDown && (EndHeightAboveFloor > 0.0f) && !bIsLiftingOffSurface;
		if (bNeedsVerticalVelocityToTarget)
		{
			TargetVelocity -= FractionalDownwardVelocityToTarget * (EndHeightAboveFloor / DeltaSeconds) * UpDirection;
		}

		if (!GroundDynamicsInfo.bIsMoving)
		{
			TargetPosition -= UpDirection * InitialHeightAboveFloor;
		}

		const FRotator TargetOrientation = UMovementUtils::ApplyAngularVelocityToRotator(StartingSyncState->GetOrientation_WorldSpace(), ProposedMove.AngularVelocityDegrees, DeltaSeconds);
		FVector TargetAngularVelocity = StartingSyncState->GetAngularVelocityDegrees_WorldSpace();

		if (ShouldCharacterRemainUpright() && bShouldApplyAngularVelocityToTarget)
		{
			if (DeltaSeconds > UE_SMALL_NUMBER)
			{
				const FQuat InitialQuat = StartingSyncState->GetOrientation_WorldSpace().Quaternion();
				FQuat TgtQuat = TargetOrientation.Quaternion();
				TgtQuat.EnforceShortestArcWith(InitialQuat);
				const FQuat QuatRotation = TgtQuat * InitialQuat.Inverse();
				const FVector AngularDisplacement = QuatRotation.ToRotationVector();
				TargetAngularVelocity = FMath::RadiansToDegrees(AngularDisplacement / DeltaSeconds);
			}
		}

		OutputSyncState.MoveDirectionIntent = ProposedMove.bHasDirIntent ? ProposedMove.DirectionIntent : FVector::ZeroVector;
		OutputSyncState.SetTransforms_WorldSpace(
			TargetPosition,
			TargetOrientation,
			TargetVelocity,
			TargetAngularVelocity);
	}

	OutputState.MovementEndState.RemainingMs = 0.0f;
	OutputState.MovementEndState.NextModeName = Params.StartState.SyncState.MovementMode;
}

// ---------------------------------------------------------------------------
// IChaosCharacterFloorInterface
// ---------------------------------------------------------------------------

float UChaosCharacterWalkingExecutor::GetMaxWalkSlopeCosine() const
{
	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->GetMaxWalkableSlopeCosine();
	}

	return 0.707f;
}


void UChaosCharacterWalkingExecutor::UpdateConstraintSettings(Chaos::FCharacterGroundConstraintSettings& ConstraintSettings) const
{
	ConstraintSettings.RadialForceLimit = FUnitConversion::Convert(RadialForceLimit, EUnit::Newtons, EUnit::KilogramCentimetersPerSecondSquared);
	ConstraintSettings.TwistTorqueLimit = FUnitConversion::Convert(TwistTorqueLimit, EUnit::NewtonMeters, EUnit::KilogramCentimetersSquaredPerSecondSquared);
	ConstraintSettings.SwingTorqueLimit = FUnitConversion::Convert(SwingTorqueLimit, EUnit::NewtonMeters, EUnit::KilogramCentimetersSquaredPerSecondSquared);
	ConstraintSettings.TargetHeight = TargetHeight;
	ConstraintSettings.FrictionForceLimit = FUnitConversion::Convert(FrictionForceLimit, EUnit::Newtons, EUnit::KilogramCentimetersPerSecondSquared);
	ConstraintSettings.DampingFactor = GroundDamping;
	ConstraintSettings.MotionTargetMassBias = FractionalGroundReaction;
	ConstraintSettings.RadialForceMotionTargetScaling = FractionalRadialForceLimitScaling;
}

