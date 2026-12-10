// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CollisionQueryParams.h"

struct FFloorCheckResult;
struct FHitResult;
struct FWaterCheckResult;
struct FMoverDefaultSyncState;
struct FProposedMove;
struct FChaosMoverSimulationDefaultInputs;
class UWorld;

namespace UE::ChaosMover::Utils
{
	struct FFloorSweepParams
	{
		FCollisionResponseParams ResponseParams;
		FCollisionQueryParams QueryParams;
		FVector Location;
		FVector DeltaPos;
		FVector UpDir;
		const UWorld* World;
		float QueryDistance;
		float QueryRadius;
		float MaxWalkSlopeCosine;
		float TargetHeight;
		ECollisionChannel CollisionChannel;
	};

	extern CHAOSMOVER_API void FloorSweep_Internal(const FFloorSweepParams& Params, FFloorCheckResult& OutFloorResult, FWaterCheckResult& OutWaterResult);

	struct FCapsuleOverlapTestParams
	{
		FCollisionResponseParams ResponseParams;
		FCollisionQueryParams QueryParams;
		FVector Location;
		FVector UpDir;
		const UWorld* World;
		float CapsuleHalfHeight;
		float CapsuleRadius;
		ECollisionChannel CollisionChannel;
		bool bBlockOnDynamic = false;
	};

	extern CHAOSMOVER_API bool CapsuleOverlapTest_Internal(const FCapsuleOverlapTestParams& Params);

	struct FMovementSweepParams
	{
		FCollisionResponseParams ResponseParams;
		FCollisionQueryParams    QueryParams;
		FVector                  StartLocation;
		FVector                  MoveDelta;
		FVector                  UpDir;
		const UWorld*            World             = nullptr;
		float                    CapsuleHalfHeight = 0.f;
		float                    CapsuleRadius     = 0.f;
		ECollisionChannel        CollisionChannel  = ECC_Pawn;
	};

	// Sweeps a capsule from StartLocation to StartLocation+MoveDelta.
	// Returns true if blocked by a surface the character is moving into, or if
	// start-penetrating (bStartPenetrating=true on OutHit).
	// OutHit.Time in [0,1] is the safe travel fraction along MoveDelta.
	extern CHAOSMOVER_API bool MovementSweep_Internal(const FMovementSweepParams& Params, FHitResult& OutHit);

	// Single kinematic move step with depenetration and pullback.
	// - If start-penetrating: applies MTD to push out of geometry; OutHit.bStartPenetrating=true.
	// - If blocked normally: applies a small pullback so the capsule stops just short of the surface.
	// - OutNewLocation is always set to the safe position after the step.
	// Returns true if blocked or penetrating (OutHit is valid); false if fully clear.
	extern CHAOSMOVER_API bool KinematicMoveSweep_Internal(const FMovementSweepParams& Params, FHitResult& OutHit, FVector& OutNewLocation);

	// Resolves remaining movement after an initial blocking hit by sliding along walls.
	// Handles a second wall via two-wall corner logic (crease for tight corners, re-project for obtuse).
	// Params.StartLocation must be the position at the first hit.
	// RemainingDelta is the unspent movement (OrigMoveDelta * (1 - FirstHit.Time)).
	// Returns the final position after slide resolution.
	extern CHAOSMOVER_API FVector KinematicSlideSweep_Internal(const FMovementSweepParams& Params, const FVector& RemainingDelta, const FHitResult& FirstHit);

	// Parameters for floor queries during walking move generation.
	struct FWalkingFloorCheckParams
	{
		float TargetHeight;       // desired distance from capsule center to floor
		float QueryRadius;        // sphere cast radius (0 = raycast)
		float MaxStepHeight;      // maximum height the character can step over
		float MaxWalkSlopeCosine; // cosine of the maximum walkable slope angle
	};

	// Returns true if the character can step up onto the surface described by FloorResult.
	// Accounts for step height limits, surface walkability, and relative surface velocity.
	extern CHAOSMOVER_API bool CanStepUpOnHitSurface(
		const FFloorCheckResult& FloorResult,
		const FVector& CharacterVelocity,
		const FWalkingFloorCheckParams& CheckParams);

	// Performs a walking floor sweep at the proposed end position, adjusting OutDeltaPos and
	// OutFloorResult to prevent movement onto unwalkable surfaces or into blocked geometry.
	extern CHAOSMOVER_API void GetFloorAndCheckMovement(
		const FMoverDefaultSyncState& SyncState,
		const FProposedMove& ProposedMove,
		const FChaosMoverSimulationDefaultInputs& DefaultSimInputs,
		float DeltaSeconds,
		const FWalkingFloorCheckParams& CheckParams,
		FFloorCheckResult& OutFloorResult,
		FWaterCheckResult& OutWaterResult,
		FVector& OutDeltaPos);

}