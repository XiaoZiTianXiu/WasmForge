// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Executors/ChaosKinematicAirExecutor.h"

#include "Character/ChaosCharacterSimUtils.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "MoverComponent.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverSimulationTypes.h"
#include "MoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosKinematicAirExecutor)

// ---------------------------------------------------------------------------
// UChaosMoveExecutorBase overrides
// ---------------------------------------------------------------------------

void UChaosKinematicAirExecutor::OnModeRegistered(const FName ModeName)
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

void UChaosKinematicAirExecutor::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
}

// ---------------------------------------------------------------------------
// ExecuteMove_Async
// ---------------------------------------------------------------------------

void UChaosKinematicAirExecutor::ExecuteMove_Async(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosKinematicAirExecutor_ExecuteMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosKinematicAirExecutor (%ls): No Simulation set. Check you have a Chaos Backend.", *GetName());
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	if (!DefaultSimInputs)
	{
		CHAOSMOVER_STEP_LOGF(Warning, Simulation, Params.TimeStep, "UChaosKinematicAirExecutor (%ls): Requires FChaosMoverSimulationDefaultInputs.", *GetName());
		return;
	}

	const FMoverDefaultSyncState* StartingSyncState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!StartingSyncState)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosKinematicAirExecutor (%ls): Requires FMoverDefaultSyncState in the sync state collection.", *GetName());
		return;
	}

	const FProposedMove& ProposedMove = Params.ProposedMove;
	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();

	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;

	const FRotator TargetOrient = UMovementUtils::ApplyAngularVelocityToRotator(
		StartingSyncState->GetOrientation_WorldSpace(), ProposedMove.AngularVelocityDegrees, DeltaSeconds);

	// The solver does not apply forces to kinematic bodies, so GenerateMove's gravity
	// integration is used directly -- no subtraction needed.
	FVector TargetVel = ProposedMove.LinearVelocity;
	FVector FinalPos = StartingSyncState->GetLocation_WorldSpace() + TargetVel * DeltaSeconds;

	const FVector MoveDelta = TargetVel * DeltaSeconds;
	if (!MoveDelta.IsNearlyZero())
	{
		UE::ChaosMover::Utils::FMovementSweepParams SweepParams{
			.ResponseParams    = DefaultSimInputs->CollisionResponseParams,
			.QueryParams       = DefaultSimInputs->CollisionQueryParams,
			.StartLocation     = StartingSyncState->GetLocation_WorldSpace(),
			.MoveDelta         = MoveDelta,
			.UpDir             = DefaultSimInputs->UpDir,
			.World             = DefaultSimInputs->World,
			.CapsuleHalfHeight = DefaultSimInputs->PawnCollisionHalfHeight,
			.CapsuleRadius     = DefaultSimInputs->PawnCollisionRadius,
			.CollisionChannel  = DefaultSimInputs->CollisionChannel
		};

		FHitResult SweepHit;
		FVector SweepNewPos;
		if (UE::ChaosMover::Utils::KinematicMoveSweep_Internal(SweepParams, SweepHit, SweepNewPos)
			&& !SweepHit.bStartPenetrating)
		{
			// Distinguish a genuine floor landing from the capsule bottom sphere
			// catching a ledge top face during step-off.  The slide+corner path
			// used for wall hits produces an upward component when the first hit
			// normal is near-vertical, which fights gravity and causes the
			// character to hover.  Instead, handle walkable hits by advancing to
			// the surface and continuing with the horizontal remainder.
			const float HitUpDot = SweepHit.ImpactNormal.Dot(DefaultSimInputs->UpDir);
			const bool bWalkableHit = HitUpDot > GetMaxWalkSlopeCosine();

			if (bWalkableHit)
			{
				// Clip the remaining movement against the swept-shape contact normal
				// (SweepHit.Normal), which points outward into free space.  One-sided clip:
				// only remove the into-surface component so that movement already leaving
				// the surface is preserved.
				const FVector Remaining = MoveDelta * (1.f - SweepHit.Time);
				const float DotN = FVector::DotProduct(Remaining, SweepHit.Normal);
				const FVector SlideDelta = DotN < 0.f ? (Remaining - DotN * SweepHit.Normal) : Remaining;
				FinalPos = SweepNewPos + SlideDelta;

				// Apply the same clip to velocity so it stays consistent with the actual
				// position movement across frames.
				if (DotN < 0.f)
				{
					const float VelDotN = FVector::DotProduct(TargetVel, SweepHit.Normal);
					if (VelDotN < 0.f) { TargetVel -= VelDotN * SweepHit.Normal; }
				}
			}
			else
			{
				// Non-walkable surface (wall or steep slope): slide along the surface.
				const FVector Remaining = MoveDelta * (1.f - SweepHit.Time);
				SweepParams.StartLocation = SweepNewPos;
				FinalPos = UE::ChaosMover::Utils::KinematicSlideSweep_Internal(SweepParams, Remaining, SweepHit);
			}
		}
		else
		{
			// No collision or MTD depenetration: take the safe position directly.
			FinalPos = SweepNewPos;
		}
	}

	OutputState.MovementEndState.RemainingMs = 0.0f;
	OutputState.MovementEndState.NextModeName = Params.StartState.SyncState.MovementMode;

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
		FinalPos,
		TargetOrient,
		TargetVel,
		TargetAngularVelocity);
}

// ---------------------------------------------------------------------------
// IChaosCharacterFloorInterface
// ---------------------------------------------------------------------------

float UChaosKinematicAirExecutor::GetMaxWalkSlopeCosine() const
{
	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->GetMaxWalkableSlopeCosine();
	}

	return 0.707f;
}
