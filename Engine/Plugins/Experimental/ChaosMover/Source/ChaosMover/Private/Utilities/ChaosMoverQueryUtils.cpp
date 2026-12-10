// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"

#include "Chaos/ParticleHandle.h"
#include "Chaos/PhysicsObject.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "ChaosMover/ChaosMoverConsoleVariables.h"
#include "ChaosMover/ChaosMoverDefines.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Utilities/ChaosGroundMovementUtils.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "Framework/Threading.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/GroundMovementUtils.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverTypes.h"
#include "Physics/GenericPhysicsInterface.h"
#include "WaterBodyActor.h"

#if CHAOSMOVER_DEBUG_DRAW
#include "Chaos/DebugDrawQueue.h"
#endif

namespace UE::ChaosMover::Utils
{
	namespace Internal
	{
		bool GetWaterResultFromHitResults_Internal(const TArray<FHitResult>& Hits, const FVector& Location, const float TargetHeight, FWaterCheckResult& OutWaterResult)
		{
			// Find the closet hit that is a water body
			// Note: Relies on ordering of hit results
			for (int32 Idx = 0; Idx < Hits.Num(); ++Idx)
			{
				const FHitResult& Hit = Hits[Idx];

				if (Hit.Component.IsValid())
				{
					if (AActor* Actor = Hit.Component->GetOwner())
					{
						if (Actor->IsA(AWaterBody::StaticClass()))
						{
							AWaterBody* WaterBody = Cast<AWaterBody>(Actor);

							OutWaterResult.HitResult = Hit;
							OutWaterResult.bSwimmableVolume = true;

							OutWaterResult.WaterSplineData.SplineInputKey = WaterBody->GetWaterBodyComponent()->FindInputKeyClosestToWorldLocation(Location);

							OutWaterResult.WaterSplineData.WaterBody = WaterBody;

							TValueOrError<FWaterBodyQueryResult, EWaterBodyQueryError> QueryResult = WaterBody->GetWaterBodyComponent()->TryQueryWaterInfoClosestToWorldLocation(
								Location,
								EWaterBodyQueryFlags::ComputeLocation | EWaterBodyQueryFlags::ComputeNormal | EWaterBodyQueryFlags::ComputeImmersionDepth,
								OutWaterResult.WaterSplineData.SplineInputKey
							);

							// If the query has no value, treat it as if this was never in the hit list:
							if (!QueryResult.HasValue())
							{
								continue;
							}

							const FWaterBodyQueryResult& Query = QueryResult.GetValue();

							OutWaterResult.WaterSplineData.ImmersionDepth = Query.GetImmersionDepth();

							OutWaterResult.WaterSplineData.WaterPlaneLocation = Query.GetWaterPlaneLocation();
							OutWaterResult.WaterSplineData.WaterPlaneNormal = Query.GetWaterPlaneNormal();

							const float CapsuleBottom = Location.Z;
							const float CapsuleTop = Location.Z + (TargetHeight * 2);
							OutWaterResult.WaterSplineData.WaterSurfaceLocation = Query.GetWaterSurfaceLocation();

							OutWaterResult.WaterSplineData.WaterSurfaceOffset = OutWaterResult.WaterSplineData.WaterSurfaceLocation - Location;

							OutWaterResult.WaterSplineData.ImmersionPercent = FMath::Clamp((OutWaterResult.WaterSplineData.WaterSurfaceLocation.Z - CapsuleBottom) / (CapsuleTop - CapsuleBottom), 0.f, 1.f);

							OutWaterResult.WaterSplineData.WaterSurfaceNormal = Query.GetWaterSurfaceNormal();

	#if CHAOSMOVER_DEBUG_DRAW
							Chaos::FDebugDrawQueue::GetInstance().DrawDebugLine(Location, Location - FVector::UpVector * OutWaterResult.WaterSplineData.ImmersionDepth, FColor::Blue, false, -1.f, 10, 1.0f);
							Chaos::FDebugDrawQueue::GetInstance().DrawDebugPoint(OutWaterResult.HitResult.Location, FColor::Blue, false, -1.f, 10, 1.0f);
	#endif
							return true;
						}
					}
				}
			}

			return false;
		}

	} // namespace Internal

	void FloorSweep_Internal(const FFloorSweepParams& Params, FFloorCheckResult& OutFloorResult, FWaterCheckResult& OutWaterResult)
	{
		QUICK_SCOPE_CYCLE_COUNTER(ChaosMoverUtils_FloorSweep);

		Chaos::EnsureIsInPhysicsThreadContext();

		TArray<FHitResult> Hits;

		const float DeltaPosVertLength = Params.DeltaPos.Dot(Params.UpDir);
		const FVector DeltaPosHoriz = Params.DeltaPos - DeltaPosVertLength * Params.UpDir;

		// Make sure the query is long enough to include the vertical movement
		const float AdjustedQueryDistance = FMath::Max(UE_KINDA_SMALL_NUMBER - DeltaPosVertLength + Params.TargetHeight, Params.QueryDistance);

		// The bottom of the query shape should be at the integrated location (ignoring vertical movement)
		FVector Start = Params.Location + DeltaPosHoriz + (Params.QueryRadius + UE_KINDA_SMALL_NUMBER) * Params.UpDir;
		FVector End = Start - AdjustedQueryDistance * Params.UpDir;
		FHitResult OutHit;
		if (Chaos::Private::FGenericPhysicsInterface_Internal::SpherecastMulti(Params.World, Params.QueryRadius, Hits, Start, End, Params.CollisionChannel, Params.QueryParams, Params.ResponseParams))
		{
			OutHit = Hits.Last();
		}

#if CHAOSMOVER_DEBUG_DRAW
		// Draw full length of query
		if (CVars::bDrawGroundQueries)
		{
			const FVector Center = 0.5f * (Start + End);
			const float Dist = (Start - End).Size();
			Chaos::FDebugDrawQueue::GetInstance().DrawDebugCapsule(Center, 0.5f * Dist + Params.QueryRadius, Params.QueryRadius, FQuat::Identity, FColor::Silver, false, -1.f, 10, 1.0f);
		}
#endif
		
		if (OutHit.bBlockingHit)
		{
			bool bWalkable = UFloorQueryUtils::IsHitSurfaceWalkable(OutHit, Params.UpDir, Params.MaxWalkSlopeCosine);

#if CHAOSMOVER_DEBUG_DRAW
			if (CVars::bDrawGroundQueries)
			{
				const FVector Center = Start - 0.5f * OutHit.Distance * Params.UpDir;
				const FColor Color = bWalkable ? FColor::Green : FColor::Red;
				Chaos::FDebugDrawQueue::GetInstance().DrawDebugCapsule(Center, 0.5f * OutHit.Distance + Params.QueryRadius, Params.QueryRadius, FQuat::Identity, Color, false, -1.f, 10, 1.0f);
			}
#endif
			OutFloorResult.bBlockingHit = true;
			OutFloorResult.bWalkableFloor = bWalkable;
			OutFloorResult.FloorDist = Params.UpDir.Dot(Params.Location - OutHit.ImpactPoint);
			OutFloorResult.HitResult = OutHit;

			// Update the ground distance based on the slope. If you are on a slope the query might hit on an edge
			// rather than directly under the capsule. Also move back to the start location
			const float DP = OutHit.ImpactNormal.Dot(Params.UpDir);
			if (DP > UE_SMALL_NUMBER)
			{
				OutFloorResult.FloorDist += 2.0f * Params.QueryRadius * (1.0f - DP) / DP
					+ FVector::VectorPlaneProject(Params.DeltaPos, OutHit.ImpactNormal).Dot(Params.UpDir);
			}

			// Make sure that the object stored in the hit result is the root object
			if (const Chaos::FPhysicsObjectHandle HitObject = OutHit.PhysicsObject)
			{
				Chaos::FReadPhysicsObjectInterface_Internal Interface = Chaos::FPhysicsObjectInternalInterface::GetRead();
				OutFloorResult.HitResult.PhysicsObject = Interface.GetRootObject(HitObject);
			}
		}
		else
		{
			OutFloorResult.Clear();
			OutFloorResult.FloorDist = 1.0e10f;
		}

		Internal::GetWaterResultFromHitResults_Internal(Hits, Params.Location, Params.TargetHeight, OutWaterResult);
	}

	bool CapsuleOverlapTest_Internal(const FCapsuleOverlapTestParams& Params)
	{
		QUICK_SCOPE_CYCLE_COUNTER(ChaosMoverUtils_CapsuleOverlapTest);

		Chaos::EnsureIsInPhysicsThreadContext();

		TArray<FHitResult> Hits;

		FVector Start = Params.Location - (Params.CapsuleHalfHeight -  Params.CapsuleRadius) * Params.UpDir;
		FVector End = Params.Location + (Params.CapsuleHalfHeight - Params.CapsuleRadius) * Params.UpDir;
		FHitResult OutHit;
		if (Chaos::Private::FGenericPhysicsInterface_Internal::SpherecastMulti(Params.World, Params.CapsuleRadius, Hits, Start, End, Params.CollisionChannel, Params.QueryParams, Params.ResponseParams))
		{
			OutHit = Hits.Last();
		}

		bool bBlockingHitFound = false;
		if (OutHit.bBlockingHit)
		{
			if (!Params.bBlockOnDynamic)
			{
				Chaos::FReadPhysicsObjectInterface_Internal Interface = Chaos::FPhysicsObjectInternalInterface::GetRead();
				bBlockingHitFound = !Interface.AreAllDynamic({ OutHit.PhysicsObject });
			}
			else
			{
				bBlockingHitFound = true;
			}
		}

#if CHAOSMOVER_DEBUG_DRAW
		if (CVars::bDrawOverlapQueries)
		{
			const FVector Center = Params.Location;
			const FColor Color = bBlockingHitFound ? FColor::Purple : FColor::Turquoise;
			Chaos::FDebugDrawQueue::GetInstance().DrawDebugCapsule(Center, Params.CapsuleHalfHeight, Params.CapsuleRadius, FQuat::Identity, Color, false, -1.f, 10, 1.0f);
		}
#endif

		return bBlockingHitFound;
	}

	bool MovementSweep_Internal(const FMovementSweepParams& Params, FHitResult& OutHit)
	{
		QUICK_SCOPE_CYCLE_COUNTER(ChaosMoverUtils_MovementSweep);

		Chaos::EnsureIsInPhysicsThreadContext();

		TArray<FHitResult> Hits;
		const FCollisionShape CapsuleShape = FCollisionShape::MakeCapsule(Params.CapsuleRadius, Params.CapsuleHalfHeight);
		const FQuat CapsuleOrient = FQuat::FindBetweenNormals(FVector::UpVector, Params.UpDir);

		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		Chaos::Private::FGenericPhysicsInterface_Internal::GeomSweepMulti(
			Params.World, CapsuleShape, CapsuleOrient,
			Hits,
			Params.StartLocation, Params.StartLocation + Params.MoveDelta,
			Params.CollisionChannel, Params.QueryParams, Params.ResponseParams);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		// Ignore hits where we are moving away from or parallel to the surface (false positives
		// from starting in contact with geometry). Always keep start-penetrating hits so callers
		// can apply MTD depenetration.
		const FVector MoveDir = Params.MoveDelta.GetSafeNormal();
		const FHitResult* Earliest = nullptr;
		for (const FHitResult& H : Hits)
		{
			if (H.bBlockingHit
				&& (H.bStartPenetrating || FVector::DotProduct(MoveDir, H.ImpactNormal) < 0.f)
				&& (!Earliest || H.Time < Earliest->Time))
			{
				Earliest = &H;
			}
		}

		if (!Earliest)
		{
			return false;
		}

		OutHit = *Earliest;
		return true;
	}

	// ---------------------------------------------------------------------------

	namespace
	{
		// Pull Hit.Time back slightly so the capsule stops just short of the blocking
		// surface, preventing the capsule from being placed exactly flush against it.
		// Mirrors the same helper in Mover's AsyncMovementUtils.cpp.
		void PullBackHit(FHitResult& Hit, const float OrigMoveDist)
		{
			if (OrigMoveDist > UE_SMALL_NUMBER)
			{
				const float DesiredTimeBack = FMath::Clamp(0.1f, 0.1f / OrigMoveDist, 1.f / OrigMoveDist) + 0.001f;
				Hit.Time = FMath::Clamp(Hit.Time - DesiredTimeBack, 0.f, 1.f);
			}
		}
	} // anonymous namespace

	// ---------------------------------------------------------------------------

	bool KinematicMoveSweep_Internal(const FMovementSweepParams& Params, FHitResult& OutHit, FVector& OutNewLocation)
	{
		QUICK_SCOPE_CYCLE_COUNTER(ChaosMoverUtils_KinematicMoveSweep);

		OutNewLocation = Params.StartLocation + Params.MoveDelta;

		if (!MovementSweep_Internal(Params, OutHit))
		{
			return false;
		}

		if (OutHit.bStartPenetrating)
		{
			// MTD depenetration: push out of geometry by the overlap depth plus a small clearance.
			OutNewLocation = Params.StartLocation + OutHit.Normal * (OutHit.PenetrationDepth + 0.125f);
			return true;
		}

		// Normal blocking hit: pull back slightly to prevent exact-surface placement.
		PullBackHit(OutHit, Params.MoveDelta.Size());
		OutNewLocation = Params.StartLocation + Params.MoveDelta * OutHit.Time;
		return true;
	}

	// ---------------------------------------------------------------------------

	FVector KinematicSlideSweep_Internal(const FMovementSweepParams& Params, const FVector& RemainingDelta, const FHitResult& FirstHit)
	{
		QUICK_SCOPE_CYCLE_COUNTER(ChaosMoverUtils_KinematicSlideSweep);

		// Project remaining movement onto first wall's plane.
		// Use .Normal (GJK contact normal) not .ImpactNormal: at convex edges ImpactNormal selects an adjacent face and can zero the projection.
		const FVector SlideDir = FVector::VectorPlaneProject(RemainingDelta, FirstHit.Normal);
		if (SlideDir.IsNearlyZero())
		{
			return Params.StartLocation;
		}

		// Sweep along the slide direction.
		FMovementSweepParams SlideParams = Params;
		SlideParams.MoveDelta = SlideDir;

		FHitResult SlideHit;
		FVector SlideNewPos;
		if (!KinematicMoveSweep_Internal(SlideParams, SlideHit, SlideNewPos))
		{
			// No second wall -- slide completed fully.
			return SlideNewPos;
		}

		if (SlideHit.bStartPenetrating)
		{
			// MTD depenetration only, no further slide this step.
			return SlideNewPos;
		}

		// Second wall hit: apply two-wall corner logic.
		const FVector FirstNormal  = FirstHit.Normal;
		const FVector SecondNormal = SlideHit.Normal;
		const FVector SlideRemaining = SlideDir * (1.f - SlideHit.Time);

		FVector CornerDelta;
		if (FirstNormal.Dot(SecondNormal) > 0.f)
		{
			// Obtuse corner: re-project onto the second wall's plane.
			CornerDelta = FVector::VectorPlaneProject(SlideRemaining, SecondNormal);
		}
		else
		{
			// Tight corner: move only along the crease (cross product of both normals).
			const FVector Crease = (FirstNormal ^ SecondNormal).GetSafeNormal();
			CornerDelta = (SlideRemaining | Crease) * Crease;
		}

		if (CornerDelta.IsNearlyZero())
		{
			return SlideNewPos;
		}

		// Final sweep along the corner direction.
		FMovementSweepParams CornerParams = Params;
		CornerParams.StartLocation = SlideNewPos;
		CornerParams.MoveDelta     = CornerDelta;

		FHitResult CornerHit;
		FVector CornerNewPos;
		KinematicMoveSweep_Internal(CornerParams, CornerHit, CornerNewPos);
		return CornerNewPos;
	}

	// ---------------------------------------------------------------------------

	bool CanStepUpOnHitSurface(
		const FFloorCheckResult& FloorResult,
		const FVector& CharacterVelocity,
		const FWalkingFloorCheckParams& CheckParams)
	{
		const float StepHeight = CheckParams.TargetHeight - FloorResult.FloorDist;

		bool bWalkable = StepHeight <= CheckParams.MaxStepHeight;
		constexpr float MinStepHeight = 2.0f;
		const bool bSteppingUp = StepHeight > MinStepHeight;
		if (bWalkable && bSteppingUp)
		{
			bWalkable = UGroundMovementUtils::CanStepUpOnHitSurface(FloorResult.HitResult);

			// Make sure the surface isn't moving away relative to the character when stepping up.
			if (const Chaos::FPBDRigidParticleHandle* GroundParticle = UChaosGroundMovementUtils::GetRigidParticleHandleFromFloorResult_Internal(FloorResult))
			{
				const FVector Pos = GroundParticle->IsKinematic() ? FVector(GroundParticle->GetX()) : GroundParticle->GetTransformXRCom().GetLocation();
				const FVector R       = FloorResult.HitResult.ImpactPoint - Pos;
				const FVector GroundV = GroundParticle->GetV() + GroundParticle->GetW().Cross(R);
				const FVector Dir     = CharacterVelocity.GetSafeNormal();
				const float SurfaceV  = Chaos::FVec3::VectorPlaneProject(CharacterVelocity - GroundV, FloorResult.HitResult.ImpactNormal).Dot(Dir);
				bWalkable = bWalkable && (SurfaceV > UE_KINDA_SMALL_NUMBER);
			}
		}

		return bWalkable;
	}

	void GetFloorAndCheckMovement(
		const FMoverDefaultSyncState& SyncState,
		const FProposedMove& ProposedMove,
		const FChaosMoverSimulationDefaultInputs& DefaultSimInputs,
		float DeltaSeconds,
		const FWalkingFloorCheckParams& CheckParams,
		FFloorCheckResult& OutFloorResult,
		FWaterCheckResult& OutWaterResult,
		FVector& OutDeltaPos)
	{
		FVector DeltaPos = ProposedMove.LinearVelocity * DeltaSeconds;
		OutDeltaPos = DeltaPos;

		const FVector VelocityWithGravity = SyncState.GetVelocity_WorldSpace() + UMovementUtils::ComputeVelocityFromGravity(DefaultSimInputs.Gravity, DeltaSeconds);
		const float VelocityPadding = FMath::Max(DefaultSimInputs.UpDir.Dot(-VelocityWithGravity) * DeltaSeconds, 0.0f);

		FFloorSweepParams SweepParams{
			.ResponseParams     = DefaultSimInputs.CollisionResponseParams,
			.QueryParams        = DefaultSimInputs.CollisionQueryParams,
			.Location           = SyncState.GetLocation_WorldSpace(),
			.DeltaPos           = DeltaPos,
			.UpDir              = DefaultSimInputs.UpDir,
			.World              = DefaultSimInputs.World,
			.QueryDistance      = CheckParams.TargetHeight + CheckParams.MaxStepHeight + VelocityPadding,
			.QueryRadius        = FMath::Min(CheckParams.QueryRadius, FMath::Max(DefaultSimInputs.PawnCollisionRadius - 5.0f, 0.0f)),
			.MaxWalkSlopeCosine = CheckParams.MaxWalkSlopeCosine,
			.TargetHeight       = CheckParams.TargetHeight,
			.CollisionChannel   = DefaultSimInputs.CollisionChannel
		};

		FloorSweep_Internal(SweepParams, OutFloorResult, OutWaterResult);

		if (!OutFloorResult.bBlockingHit)
		{
			return;
		}

		bool bWalkableFloor = OutFloorResult.bWalkableFloor && CanStepUpOnHitSurface(OutFloorResult, ProposedMove.LinearVelocity, CheckParams);
		if (bWalkableFloor)
		{
			return;
		}

		const float StepBlockedHeight = CheckParams.TargetHeight - DefaultSimInputs.PawnCollisionHalfHeight + DefaultSimInputs.PawnCollisionRadius;
		const float StepHeight        = CheckParams.TargetHeight - OutFloorResult.FloorDist;

		bool bIsDynamicSurface = false;
		if (const Chaos::FPBDRigidParticleHandle* GroundParticle = UChaosGroundMovementUtils::GetRigidParticleHandleFromFloorResult_Internal(OutFloorResult))
		{
			bIsDynamicSurface = GroundParticle->IsDynamic();
		}

		if ((StepHeight > StepBlockedHeight) || bIsDynamicSurface)
		{
			SweepParams.QueryRadius = 0.25f * CheckParams.QueryRadius;
			SweepParams.DeltaPos    = FVector::ZeroVector;

			FloorSweep_Internal(SweepParams, OutFloorResult, OutWaterResult);
			OutFloorResult.bWalkableFloor = OutFloorResult.bWalkableFloor && CanStepUpOnHitSurface(OutFloorResult, ProposedMove.LinearVelocity, CheckParams);
			return;
		}

		if (DeltaPos.SizeSquared() < UE_SMALL_NUMBER)
		{
			OutDeltaPos = FVector::ZeroVector;
			return;
		}

		FVector HorizSurfaceDir       = FVector::VectorPlaneProject(OutFloorResult.HitResult.ImpactNormal, DefaultSimInputs.UpDir);
		float   HorizSurfaceDirSizeSq = HorizSurfaceDir.SizeSquared();
		bool    bFoundOutwardDir      = false;
		if (HorizSurfaceDirSizeSq > UE_SMALL_NUMBER)
		{
			HorizSurfaceDir *= FMath::InvSqrt(HorizSurfaceDirSizeSq);
			bFoundOutwardDir = true;
		}
		else
		{
			HorizSurfaceDir       = FVector::VectorPlaneProject(OutFloorResult.HitResult.Normal, DefaultSimInputs.UpDir);
			HorizSurfaceDirSizeSq = HorizSurfaceDir.SizeSquared();
			if (HorizSurfaceDirSizeSq > UE_SMALL_NUMBER)
			{
				HorizSurfaceDir *= FMath::InvSqrt(HorizSurfaceDirSizeSq);
				bFoundOutwardDir = true;
			}
		}

		if (bFoundOutwardDir)
		{
			const float DP      = DeltaPos.Dot(HorizSurfaceDir);
			FVector NewDeltaPos = DeltaPos;
			if (DP > 0.0f)
			{
				SweepParams.QueryRadius = 0.0f;
			}
			else
			{
				SweepParams.QueryRadius = 0.25f * CheckParams.QueryRadius;
				NewDeltaPos = DeltaPos - DP * HorizSurfaceDir;
			}
			SweepParams.DeltaPos = NewDeltaPos;

			FloorSweep_Internal(SweepParams, OutFloorResult, OutWaterResult);
			OutFloorResult.bWalkableFloor = OutFloorResult.bWalkableFloor && CanStepUpOnHitSurface(OutFloorResult, ProposedMove.LinearVelocity, CheckParams);

			if (OutFloorResult.bWalkableFloor)
			{
				OutDeltaPos = NewDeltaPos;
			}
		}
		else
		{
			OutDeltaPos = FVector::ZeroVector;
		}
	}

} // namespace UE::ChaosMover::Utils