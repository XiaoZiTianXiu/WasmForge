// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Character/ChaosCharacterSimUtils.h"

#include "Chaos/Character/CharacterGroundConstraint.h"
#include "ChaosMover/Backends/ChaosMoverBackend.h"
#include "ChaosMover/Character/ChaosCharacterInputs.h"
#include "ChaosMover/ChaosMoverConsoleVariables.h"
#include "Chaos/Character/CharacterGroundConstraintContainer.h"
#include "Chaos/Character/CharacterGroundConstraintSettings.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/WaterMovementUtils.h"
#include "MoverTypes.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsBodyInstanceOwnerInterface.h"
#include "PhysicsEngine/SphylElem.h"

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// UpdateCurrentFloor
// ---------------------------------------------------------------------------

void UE::ChaosMover::UpdateCurrentFloor(FChaosMoverPreSimContext& Context, IChaosCharacterFloorInterface& FloorInterface)
{
	UChaosMoverSimulation* ChaosMoverSim = Cast<UChaosMoverSimulation>(Context.Simulation);
	if (!ChaosMoverSim)
	{
		return;
	}

	UMoverBlackboard* SimBlackboard = ChaosMoverSim->GetBlackboard_Mutable();
	if (!SimBlackboard)
	{
		return;
	}

	// bEnablePreSimGroundCheck OFF allows saving performance by reusing last frame's
	// result, but the blackboard is invalidated on rollback or when the NetSyncState 
	// overwrites the local sim state, invalidating the ground.
	if (!UE::ChaosMover::CVars::bEnablePreSimGroundCheck)
	{
		FFloorCheckResult FloorResult;
		if (SimBlackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult))
		{
			return;
		}
	}

	bool bFloorCheckSucceeded = false;

	if (const FChaosMoverSimulationDefaultInputs* SimInputs =
			ChaosMoverSim->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>())
	{
		if (const Chaos::FPBDRigidParticleHandle* UpdatedParticle = ChaosMoverSim->GetControlledParticle())
		{
			FFloorCheckResult FloorResult;
			FWaterCheckResult WaterResult;

			const float DeltaSeconds = Context.TimeStep.StepMs * 0.001f;
			const FVector VelocityWithGravity = UpdatedParticle->GetV() +
				UMovementUtils::ComputeVelocityFromGravity(SimInputs->Gravity, DeltaSeconds);

			// Air executors set GetFloorQueryRadius() > 0 for their specific air detection radius.
			// Walking executors leave it at 0, so we fall back to GetGroundQueryRadius() capped
			// to stay inside the capsule's inner radius.
			const float ExplicitFloorRadius = FloorInterface.GetFloorQueryRadius();
			const float QueryRadius = ExplicitFloorRadius > 0.0f
				? ExplicitFloorRadius
				: FMath::Min(FloorInterface.GetGroundQueryRadius(),
				             FMath::Max(SimInputs->PawnCollisionRadius - 5.0f, 0.0f));

			UE::ChaosMover::Utils::FFloorSweepParams SweepParams{
				.ResponseParams     = SimInputs->CollisionResponseParams,
				.QueryParams        = SimInputs->CollisionQueryParams,
				.Location           = UpdatedParticle->GetX(),
				.DeltaPos           = VelocityWithGravity * DeltaSeconds,
				.UpDir              = SimInputs->UpDir,
				.World              = SimInputs->World,
				.QueryDistance      = 1.5f * FloorInterface.GetExpectedFloorDistance(),
				.QueryRadius        = QueryRadius,
				.MaxWalkSlopeCosine = FloorInterface.GetMaxWalkSlopeCosine(),
				.TargetHeight       = FloorInterface.GetExpectedFloorDistance(),
				.CollisionChannel   = SimInputs->CollisionChannel
			};

			UE::ChaosMover::Utils::FloorSweep_Internal(SweepParams, FloorResult, WaterResult);

			SimBlackboard->Set(CommonBlackboard::LastFloorResult, FloorResult);
			SimBlackboard->Set(CommonBlackboard::LastWaterResult, WaterResult);
			SimBlackboard->Set(UE::ChaosMover::Blackboard::GroundDynamicsInfo,
			                   UE::ChaosMover::FGroundDynamicsInfo(FloorResult));

			bFloorCheckSucceeded = true;
		}
	}

	if (!bFloorCheckSucceeded)
	{
		SimBlackboard->Invalidate(CommonBlackboard::LastFloorResult);
		SimBlackboard->Invalidate(CommonBlackboard::LastWaterResult);
		SimBlackboard->Invalidate(UE::ChaosMover::Blackboard::GroundDynamicsInfo);
	}
}

// ---------------------------------------------------------------------------
// ReconcileParticleVelocity
// ---------------------------------------------------------------------------

void UE::ChaosMover::ReconcileParticleVelocity(FChaosMoverPostSimContext& Context, IChaosCharacterOrientationInterface* OrientationInterface)
{
	FMoverDefaultSyncState* PostSimDefaultSyncState = Context.SyncStateData.FindMutableDataByType<FMoverDefaultSyncState>();
	check(PostSimDefaultSyncState);

	UChaosMoverSimulation* ChaosMoverSim = Cast<UChaosMoverSimulation>(Context.Simulation);
	if (!ChaosMoverSim)
	{
		return;
	}

	Chaos::FPBDRigidParticleHandle* ParticleHandle = ChaosMoverSim->GetControlledParticle();
	if (!ParticleHandle)
	{
		return;
	}

	if (!Context.TimeStep.bIsResimulating && ChaosMoverSim->IsNonResimSimProxy())
	{
		const float DeltaSeconds = Context.TimeStep.StepMs * 0.001f;
		const FVector ExtrapolatedPos = ParticleHandle->GetX() + ParticleHandle->GetV() * DeltaSeconds;
		const Chaos::FRotation3 IntegratedRot = Chaos::FRotation3::IntegrateRotationWithAngularVelocity(
			ParticleHandle->GetR(),
			ParticleHandle->GetW(),
			DeltaSeconds);
		const FRotator ExtrapolatedRot(IntegratedRot);
		const FVector ParticleV = ParticleHandle->GetV();
		const FVector ParticleAngVelDeg = FMath::RadiansToDegrees(ParticleHandle->GetW());
		PostSimDefaultSyncState->SetTransforms_WorldSpace(ExtrapolatedPos, ExtrapolatedRot, ParticleV, ParticleAngVelDeg);
	}
	else
	{
		ParticleHandle->SetV(PostSimDefaultSyncState->GetVelocity_WorldSpace());
		if (OrientationInterface && OrientationInterface->ShouldCharacterRemainUpright())
		{
			ParticleHandle->SetW(FMath::DegreesToRadians(PostSimDefaultSyncState->GetAngularVelocityDegrees_WorldSpace()));
		}
		else
		{
			// Physics owns angular velocity; reflect it back so sync state stays consistent.
			PostSimDefaultSyncState->SetTransforms_WorldSpace(
				PostSimDefaultSyncState->GetLocation_WorldSpace(),
				PostSimDefaultSyncState->GetOrientation_WorldSpace(),
				PostSimDefaultSyncState->GetVelocity_WorldSpace(),
				FMath::RadiansToDegrees(ParticleHandle->GetW()));
		}
	}
}

// ---------------------------------------------------------------------------
// ApplyGroundAndWaterResults
// ---------------------------------------------------------------------------

void UE::ChaosMover::ApplyGroundAndWaterResults(FChaosMoverPostSimContext& Context, IChaosCharacterFloorInterface* FloorInterface)
{
	if (!FloorInterface)
	{
		return;
	}

	FMoverDefaultSyncState* PostSimDefaultSyncState = Context.SyncStateData.FindMutableDataByType<FMoverDefaultSyncState>();
	check(PostSimDefaultSyncState);

	UChaosMoverSimulation* ChaosMoverSim = Cast<UChaosMoverSimulation>(Context.Simulation);
	if (!ChaosMoverSim)
	{
		return;
	}

	UMoverBlackboard* Blackboard = ChaosMoverSim->GetBlackboard_Mutable();
	check(Blackboard);

	FFloorCheckResult FloorResult;
	const bool bFoundFloorResult = Blackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult);

	bool bIsInGroundMode = false;
	if (const UBaseMovementMode* CurrentMode = ChaosMoverSim->GetCurrentMovementMode().Get())
	{
		bIsInGroundMode = CurrentMode->HasGameplayTag(Mover_IsOnGround, /* bExactMatch = */ true);
	}
	if (bFoundFloorResult && FloorResult.bBlockingHit && bIsInGroundMode)
	{
		PostSimDefaultSyncState->SetTransforms_WorldSpace(
			PostSimDefaultSyncState->GetLocation_WorldSpace(),
			PostSimDefaultSyncState->GetOrientation_WorldSpace(),
			PostSimDefaultSyncState->GetVelocity_WorldSpace(),
			PostSimDefaultSyncState->GetAngularVelocityDegrees_WorldSpace(),
			FloorResult.HitResult.GetComponent(),
			FloorResult.HitResult.BoneName);
		PostSimDefaultSyncState->MoveDirectionIntent =
			PostSimDefaultSyncState->GetCapturedMovementBaseQuat().UnrotateVector(PostSimDefaultSyncState->MoveDirectionIntent);
	}

	FFloorResultData& FloorData = Context.AdditionalOutputData.FindOrAddMutableDataByType<FFloorResultData>();
	FloorData.FloorResult = FloorResult;

	FWaterCheckResult WaterResult;
	Blackboard->TryGet(CommonBlackboard::LastWaterResult, WaterResult);

	FChaosWaterResultData& WaterData = Context.AdditionalOutputData.FindOrAddMutableDataByType<FChaosWaterResultData>();
	WaterData.WaterResult = WaterResult;
}

// ---------------------------------------------------------------------------
// ConfigureCharacterGroundConstraint
// ---------------------------------------------------------------------------

void UE::ChaosMover::ConfigureCharacterGroundConstraint(
	FChaosMoverPostSimContext& Context,
	IChaosCharacterConstraintInterface* ConstraintInterface)
{
	if (!ConstraintInterface)
	{
		return;
	}

	UChaosMoverSimulation* ChaosMoverSim = Cast<UChaosMoverSimulation>(Context.Simulation);
	if (!ChaosMoverSim)
	{
		return;
	}

	Chaos::FCharacterGroundConstraintHandle* CharacterGroundConstraintHandle = ChaosMoverSim->GetCharacterGroundConstraintHandle();
	if (!CharacterGroundConstraintHandle)
	{
		return;
	}

	if (!ConstraintInterface->ShouldEnableConstraint())
	{
		// Constraint stays disabled (simulation already disabled it upfront).
		return;
	}

	ChaosMoverSim->EnableCharacterGroundConstraint();

	Chaos::FCharacterGroundConstraintSettings& Settings = CharacterGroundConstraintHandle->GetSettings_Mutable();
	const FChaosMoverSimulationDefaultInputs* SimInputs = ChaosMoverSim->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	if (SimInputs)
	{
		ConstraintInterface->UpdateConstraintSettings(Settings);
		Settings.VerticalAxis = SimInputs->UpDir;
		Settings.TargetHeight = ConstraintInterface->GetTargetHeight();

		if (ChaosMoverSim->IsNonResimSimProxy())
		{
			Settings.RadialForceLimit   = 0.0f;
			Settings.FrictionForceLimit = 0.0f;
			Settings.TwistTorqueLimit   = 0.0f;
			Settings.SwingTorqueLimit   = 0.0f;
		}
	}

	// Compute target deltas: how far the game simulation wants to move and rotate the particle.
	FVector TargetDeltaPosition = FVector::ZeroVector;
	float TargetDeltaFacing = 0.0f;
	if (Chaos::FPBDRigidParticleHandle* ParticleHandle = ChaosMoverSim->GetControlledParticle())
	{
		FMoverDefaultSyncState* PostSimDefaultSyncState = Context.SyncStateData.FindMutableDataByType<FMoverDefaultSyncState>();
		check(PostSimDefaultSyncState);

		TargetDeltaPosition = PostSimDefaultSyncState->GetLocation_WorldSpace() - ParticleHandle->GetX();

		FQuat TgtQuat = PostSimDefaultSyncState->GetOrientation_WorldSpace().Quaternion();
		TgtQuat.EnforceShortestArcWith(ParticleHandle->GetR());
		const FQuat QuatRotation = TgtQuat * ParticleHandle->GetR().Inverse();
		const FVector AngularDisplacement = QuatRotation.ToRotationVector();

		FVector UpDir = FVector::UpVector;
		if (SimInputs)
		{
			UpDir = SimInputs->UpDir;
		}
		TargetDeltaFacing = AngularDisplacement.Dot(UpDir);
	}

	UMoverBlackboard* Blackboard = ChaosMoverSim->GetBlackboard_Mutable();
	check(Blackboard);
	FFloorCheckResult FloorResult;
	const bool bFoundFloorResult = Blackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult);

	if (bFoundFloorResult && FloorResult.bBlockingHit)
	{
		Chaos::FGeometryParticleHandle* GroundParticle = nullptr;

		// Since the query for the floor might have happened at a different frame, it's possible the ground particle
		// no longer exists, making access to it crash. The ground dynamics info only hands out the ground physics object
		// when it was built from this floor result and the proxy handle it stored for the ground is still valid.
		// TODO: move that proxy handle directly into FFloorCheckResult
		UE::ChaosMover::FGroundDynamicsInfo GroundDynamicsInfo;
		Blackboard->TryGet(UE::ChaosMover::Blackboard::GroundDynamicsInfo, GroundDynamicsInfo);
		if (TStrongObjectPtr<UObject> PinnedOwner = FloorResult.HitResult.PhysicsObjectOwner.Pin())
		{
			if (Chaos::FPhysicsObjectHandle GroundPhysicsObject = GroundDynamicsInfo.GetGroundPhysicsObject(FloorResult))
			{
				Chaos::FReadPhysicsObjectInterface_Internal ReadInterface = Chaos::FPhysicsObjectInternalInterface::GetRead();
				if (!ReadInterface.AreAllDisabled({ GroundPhysicsObject }))
				{
					GroundParticle = ReadInterface.GetParticle(GroundPhysicsObject);
					if (GroundParticle && ReadInterface.AreAllSleeping({ GroundPhysicsObject }))
					{
						Chaos::FWritePhysicsObjectInterface_Internal WriteInterface = Chaos::FPhysicsObjectInternalInterface::GetWrite();
						WriteInterface.WakeUp({ GroundPhysicsObject });
					}
				}
			}
		}
		CharacterGroundConstraintHandle->SetGroundParticle(GroundParticle);

		float WalkableSlopeCosine = CharacterGroundConstraintHandle->GetSettings().CosMaxWalkableSlopeAngle;
		if (const TStrongObjectPtr<UPrimitiveComponent> PrimComp = FloorResult.HitResult.Component.Pin())
		{
			const FWalkableSlopeOverride& SlopeOverride = PrimComp->GetWalkableSlopeOverride();
			WalkableSlopeCosine = SlopeOverride.ModifyWalkableFloorZ(WalkableSlopeCosine);
		}
		if (!FloorResult.bWalkableFloor)
		{
			WalkableSlopeCosine = 2.0f;
		}

		CharacterGroundConstraintHandle->SetData({
			FloorResult.HitResult.ImpactNormal,
			TargetDeltaPosition,
			TargetDeltaFacing,
			FloorResult.FloorDist,
			WalkableSlopeCosine
		});
	}
	else
	{
		CharacterGroundConstraintHandle->SetGroundParticle(nullptr);
		CharacterGroundConstraintHandle->SetData({
			CharacterGroundConstraintHandle->GetSettings().VerticalAxis,
			Chaos::FVec3::ZeroVector,
			0.0,
			1.0e10,
			0.5f
		});
	}
}

// ---------------------------------------------------------------------------
// GetBodyCapsuleDimensions
// ---------------------------------------------------------------------------

namespace
{
	const FBodyInstance* GetCharacterCapsuleBodyInstance(const UChaosMoveExecutorBase& Executor)
	{
		// The simulation is created with its backend as outer on both the actor path and the entity path. The
		// owning actor's component list would only find the actor path's UChaosMoverBackendComponent; entity-path
		// backends are plain UObjects injected into the mover component.
		const UChaosMoverSimulation* Simulation = Executor.GetSimulation();
		const UChaosMoverBackend* Backend = Simulation ? Simulation->GetTypedOuter<UChaosMoverBackend>() : nullptr;
		if (const IPhysicsBodyInstanceOwner* BodyOwner = Backend ? Backend->GetPhysicsBodyInstanceOwner() : nullptr)
		{
			if (const FBodyInstance* BodyInstance = BodyOwner->GetBodyInstance())
			{
				const UBodySetup* BodySetup = BodyInstance->GetBodySetup();
				if (BodySetup && BodySetup->AggGeom.GetElementCount() == 1 && BodySetup->AggGeom.SphylElems.Num() == 1
					&& BodySetup->AggGeom.SphylElems[0].Rotation.IsNearlyZero())
				{
					return BodyInstance;
				}
			}
		}
		return nullptr;
	}
}

void UE::ChaosMover::GetBodyCapsuleDimensions(const TNonNullPtr<UChaosMoveExecutorBase> Executor, float& InOutGroundToOriginHeight, float& InOutRadius)
{
	if (const ACharacter* CharacterOwner = Executor->GetTypedOuter<ACharacter>())
	{
		if (const USkeletalMeshComponent* Mesh = CharacterOwner->GetMesh())
		{
			InOutGroundToOriginHeight = -Mesh->GetRelativeLocation().Z;
		}

		if (const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent())
		{
			InOutRadius = Capsule->GetScaledCapsuleRadius();
		}
	}
	else if (const FBodyInstance* BodyInstance = GetCharacterCapsuleBodyInstance(*Executor))
	{
		const FKSphylElem& CapsuleShape = BodyInstance->GetBodySetup()->AggGeom.SphylElems[0];
		const FVector Scale = BodyInstance->Scale3D;
		// Scene Graph capsules can be offset from the body origin used by ground queries.
		InOutGroundToOriginHeight = CapsuleShape.GetScaledHalfLength(Scale) - CapsuleShape.Center.Z * Scale.Z;
		InOutRadius = CapsuleShape.GetScaledRadius(Scale);
	}
}
