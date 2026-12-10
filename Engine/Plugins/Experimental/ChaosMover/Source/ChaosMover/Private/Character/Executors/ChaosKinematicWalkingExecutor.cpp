// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Executors/ChaosKinematicWalkingExecutor.h"

#include "Character/ChaosCharacterSimUtils.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "MoverComponent.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/GroundMovementUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosKinematicWalkingExecutor)


void UChaosKinematicWalkingExecutor::OnModeRegistered(const FName ModeName)
{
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

void UChaosKinematicWalkingExecutor::OnModeUnregistered()
{
	SharedSettingsWeakPtr.Reset();
}

void UChaosKinematicWalkingExecutor::ExecuteMove_Async(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	QUICK_SCOPE_CYCLE_COUNTER(ChaosKinematicWalkingExecutor_ExecuteMove);

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosKinematicWalkingExecutor (%ls): No Simulation set. Check you have a Chaos Backend.", *GetName());
		return;
	}

	const FChaosMoverSimulationDefaultInputs* DefaultSimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	const FCharacterDefaultInputs* CharacterInputs = Params.StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	if (!DefaultSimInputs || !CharacterInputs)
	{
		CHAOSMOVER_STEP_LOGF(Warning, Simulation, Params.TimeStep, "UChaosKinematicWalkingExecutor (%ls): Requires FChaosMoverSimulationDefaultInputs (%ls) and FCharacterDefaultInputs (%ls).",
			*GetName(),
			DefaultSimInputs ? TEXT("present") : TEXT("missing"),
			CharacterInputs ? TEXT("present") : TEXT("missing"));
		return;
	}

	TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin();
	if (!SharedSettingsStrongPtr)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosKinematicWalkingExecutor (%ls): Unable to read from shared settings (USharedChaosCharacterMovementSettings).", *GetName());
		return;
	}

	const FMoverDefaultSyncState* StartingSyncState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!StartingSyncState)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosKinematicWalkingExecutor (%ls): Requires FMoverDefaultSyncState in the sync state collection.", *GetName());
		return;
	}

	const USharedChaosCharacterMovementSettings& SharedSettings = *SharedSettingsStrongPtr;
	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;
	const FVector UpDirection = DefaultSimInputs->UpDir;
	const FProposedMove& ProposedMove = Params.ProposedMove;
	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	OutputSyncState = *StartingSyncState;

	FFloorCheckResult FloorResult;
	if (const UMoverBlackboard* SimBlackboard = Simulation->GetBlackboard())
	{
		SimBlackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult);
	}

	FVector TargetPosition = StartingSyncState->GetLocation_WorldSpace();

	// Tracks horizontal movement that contributes to the output velocity.
	// Floor-snap deltas are excluded (they are not voluntary movement).
	FVector RelevantMoveDelta = FVector::ZeroVector;

	if (FloorResult.IsWalkableFloor())
	{
		const FVector GroundNormal = FloorResult.HitResult.ImpactNormal;
		const FVector MovePlaneVelocity = ProposedMove.LinearVelocity - ProposedMove.LinearVelocity.ProjectOnToNormal(GroundNormal);
		const FVector MoveDelta = MovePlaneVelocity * DeltaSeconds;

		// Base sweep params shared by all kinematic sweeps this tick.
		UE::ChaosMover::Utils::FMovementSweepParams SweepParams{
			.ResponseParams    = DefaultSimInputs->CollisionResponseParams,
			.QueryParams       = DefaultSimInputs->CollisionQueryParams,
			.StartLocation     = TargetPosition,
			.MoveDelta         = MoveDelta,
			.UpDir             = UpDirection,
			.World             = DefaultSimInputs->World,
			.CapsuleHalfHeight = DefaultSimInputs->PawnCollisionHalfHeight,
			.CapsuleRadius     = DefaultSimInputs->PawnCollisionRadius,
			.CollisionChannel  = DefaultSimInputs->CollisionChannel
		};

		if (!MoveDelta.IsNearlyZero())
		{
			FHitResult PrimaryHit;
			FVector PrimaryNewPos;
			if (!UE::ChaosMover::Utils::KinematicMoveSweep_Internal(SweepParams, PrimaryHit, PrimaryNewPos))
			{
				// No collision -- full horizontal move.
				TargetPosition    = PrimaryNewPos;
				RelevantMoveDelta = MoveDelta;
			}
			else if (PrimaryHit.bStartPenetrating)
			{
				// MTD depenetration: pushed out of geometry, no voluntary movement this tick.
				TargetPosition = PrimaryNewPos;
			}
			else
			{
				// Blocked: safe position with pullback applied.
				const FVector SafePos      = PrimaryNewPos;
				const FVector RemainingDelta = MoveDelta * (1.f - PrimaryHit.Time);
				RelevantMoveDelta           += FVector::VectorPlaneProject(MoveDelta * PrimaryHit.Time, UpDirection);

				// Try ramp deflection: project remaining delta onto a walkable slope's surface.
				const FVector RampDelta = UGroundMovementUtils::ComputeDeflectedMoveOntoRamp(
					RemainingDelta, UpDirection, PrimaryHit, GetMaxWalkSlopeCosine(), /* bHitFromLineTrace= */ false);

				bool bHandled = false;
				if (!RampDelta.Equals(RemainingDelta) && !RampDelta.IsNearlyZero())
				{
					// Walkable ramp -- re-sweep along the projected ramp direction.
					UE::ChaosMover::Utils::FMovementSweepParams RampParams = SweepParams;
					RampParams.StartLocation = SafePos;
					RampParams.MoveDelta     = RampDelta;

					FHitResult RampHit;
					FVector RampNewPos;
					UE::ChaosMover::Utils::KinematicMoveSweep_Internal(RampParams, RampHit, RampNewPos);

					TargetPosition = RampNewPos;
					if (!RampHit.bStartPenetrating)
					{
						const float RampFraction = RampHit.bBlockingHit ? RampHit.Time : 1.f;
						RelevantMoveDelta += FVector::VectorPlaneProject(RampDelta * RampFraction, UpDirection);
					}
					bHandled = true;
				}

				if (!bHandled)
				{
					// Not a ramp: try stepping over the obstacle.
					bool bStepped = false;
					const float StepHeight = SharedSettings.MaxStepHeight;

					if (StepHeight > UE_KINDA_SMALL_NUMBER && PrimaryHit.IsValidBlockingHit())
					{
						UE::ChaosMover::Utils::FMovementSweepParams StepParams = SweepParams;
						StepParams.StartLocation = SafePos;
						StepParams.MoveDelta     = StepHeight * UpDirection;

						FHitResult UpHit;
						FVector TopPos;
						const bool bUpBlocked = UE::ChaosMover::Utils::KinematicMoveSweep_Internal(StepParams, UpHit, TopPos);

						// Allow partial lift: only abort if we started inside geometry.
						if (!bUpBlocked || !UpHit.bStartPenetrating)
						{
							const float ActualLift = FVector::DotProduct(TopPos - SafePos, UpDirection);
							if (ActualLift > UE_KINDA_SMALL_NUMBER)
							{
								// Forward sweep from the raised position using the remaining move delta.
								StepParams.StartLocation = TopPos;
								StepParams.MoveDelta     = RemainingDelta;

								FHitResult FwdHit;
								FVector FwdPos;
								const bool bFwdBlocked = UE::ChaosMover::Utils::KinematicMoveSweep_Internal(StepParams, FwdHit, FwdPos);

								if (bFwdBlocked && !FwdHit.bStartPenetrating)
								{
									// Forward blocked at step height: slide along that wall from the elevated position.
									const FVector FwdRemaining   = RemainingDelta * (1.f - FwdHit.Time);
									StepParams.StartLocation     = FwdPos;
									FwdPos = UE::ChaosMover::Utils::KinematicSlideSweep_Internal(StepParams, FwdRemaining, FwdHit);
								}

								const FVector StepFwdProgress = FVector::VectorPlaneProject(FwdPos - SafePos, UpDirection);
								if (!StepFwdProgress.IsNearlyZero())
								{
									// Sweep down to land on the new floor surface.
									StepParams.StartLocation = FwdPos;
									StepParams.MoveDelta     = -(ActualLift + GetExpectedFloorDistance()) * UpDirection;

									FHitResult DownHit;
									FVector DownPos;
									UE::ChaosMover::Utils::KinematicMoveSweep_Internal(StepParams, DownHit, DownPos);

									// Accept the step if we land on a walkable surface within the step budget.
									const float LandDelta = FVector::DotProduct(DownPos - SafePos, UpDirection);
									if (DownHit.bBlockingHit && !DownHit.bStartPenetrating
										&& LandDelta <= StepHeight + UE_KINDA_SMALL_NUMBER
										&& UFloorQueryUtils::IsHitSurfaceWalkable(DownHit, UpDirection, GetMaxWalkSlopeCosine()))
									{
										TargetPosition    = DownPos;
										RelevantMoveDelta += StepFwdProgress;
										bStepped          = true;
									}
								}
							}
						}
					}

					if (!bStepped)
					{
						// Slide along first wall, handling the two-wall corner case.
						UE::ChaosMover::Utils::FMovementSweepParams SlideParams = SweepParams;
						SlideParams.StartLocation = SafePos;

						TargetPosition = UE::ChaosMover::Utils::KinematicSlideSweep_Internal(
							SlideParams, RemainingDelta, PrimaryHit);

						const FVector SlideHoriz = FVector::VectorPlaneProject(TargetPosition - SafePos, UpDirection);
						RelevantMoveDelta += SlideHoriz;
					}
				}
			}

			// Snap vertically to floor after horizontal movement (not counted in RelevantMoveDelta).
			UE::ChaosMover::Utils::FFloorSweepParams SnapParams{
				.ResponseParams     = DefaultSimInputs->CollisionResponseParams,
				.QueryParams        = DefaultSimInputs->CollisionQueryParams,
				.Location           = TargetPosition,
				.DeltaPos           = FVector::ZeroVector,
				.UpDir              = UpDirection,
				.World              = DefaultSimInputs->World,
				.QueryDistance      = GetExpectedFloorDistance() + SharedSettings.MaxStepHeight,
				.QueryRadius        = FMath::Min(GetGroundQueryRadius(), FMath::Max(DefaultSimInputs->PawnCollisionRadius - 5.0f, 0.0f)),
				.MaxWalkSlopeCosine = GetMaxWalkSlopeCosine(),
				.TargetHeight       = GetExpectedFloorDistance(),
				.CollisionChannel   = DefaultSimInputs->CollisionChannel
			};
			FFloorCheckResult PostMoveFloor;
			FWaterCheckResult PostMoveWater;
			UE::ChaosMover::Utils::FloorSweep_Internal(SnapParams, PostMoveFloor, PostMoveWater);
			if (PostMoveFloor.IsWalkableFloor())
			{
				TargetPosition -= (PostMoveFloor.FloorDist - GetExpectedFloorDistance()) * UpDirection;
			}
		}
		else
		{
			// No horizontal movement -- keep position snapped to floor.
			TargetPosition -= (FloorResult.FloorDist - GetExpectedFloorDistance()) * UpDirection;
		}
	}
	else
	{
		// No walkable floor: the character has just stepped off a ledge or is otherwise
		// unsupported. Apply the horizontal component of the proposed velocity so the
		// kinematic particle actually moves this tick. Without this, TargetPosition is
		// unchanged, the particle's physics-derived velocity is zero, and sim proxies
		// (which read velocity back from the particle via ReconcileParticleVelocity) lose
		// all horizontal momentum on the first Falling frame.
		const FVector HorizMoveDelta = FVector::VectorPlaneProject(ProposedMove.LinearVelocity, UpDirection) * DeltaSeconds;
		if (!HorizMoveDelta.IsNearlyZero())
		{
			TargetPosition   += HorizMoveDelta;
			RelevantMoveDelta = HorizMoveDelta;
		}
	}

	const FRotator TargetOrientation = UMovementUtils::ApplyAngularVelocityToRotator(
		StartingSyncState->GetOrientation_WorldSpace(), ProposedMove.AngularVelocityDegrees, DeltaSeconds);
	FVector TargetAngularVelocity = StartingSyncState->GetAngularVelocityDegrees_WorldSpace();
	if (DeltaSeconds > UE_SMALL_NUMBER)
	{
		const FQuat InitialQuat = StartingSyncState->GetOrientation_WorldSpace().Quaternion();
		FQuat TgtQuat = TargetOrientation.Quaternion();
		TgtQuat.EnforceShortestArcWith(InitialQuat);
		const FQuat QuatRotation = TgtQuat * InitialQuat.Inverse();
		const FVector AngularDisplacement = QuatRotation.ToRotationVector();
		TargetAngularVelocity = FMath::RadiansToDegrees(AngularDisplacement / DeltaSeconds);
	}

	// Output velocity derived from actual displacement, not the proposed velocity.
	// This correctly reflects wall deflection, step-ups, and slide deceleration.
	const FVector OutputVelocity = (DeltaSeconds > UE_SMALL_NUMBER)
		? RelevantMoveDelta / DeltaSeconds
		: ProposedMove.LinearVelocity;

	OutputSyncState.MoveDirectionIntent = ProposedMove.bHasDirIntent ? ProposedMove.DirectionIntent : FVector::ZeroVector;
	OutputSyncState.SetTransforms_WorldSpace(
		TargetPosition,
		TargetOrientation,
		OutputVelocity,
		TargetAngularVelocity);

	OutputState.MovementEndState.RemainingMs = 0.0f;
	OutputState.MovementEndState.NextModeName = Params.StartState.SyncState.MovementMode;
}

// ---------------------------------------------------------------------------
// IChaosCharacterFloorInterface
// ---------------------------------------------------------------------------

float UChaosKinematicWalkingExecutor::GetMaxWalkSlopeCosine() const
{
	if (TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin())
	{
		return SharedSettingsStrongPtr->GetMaxWalkableSlopeCosine();
	}

	return 0.707f;
}
