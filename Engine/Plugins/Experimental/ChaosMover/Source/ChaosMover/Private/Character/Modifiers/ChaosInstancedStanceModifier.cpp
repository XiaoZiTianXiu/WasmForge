// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Modifiers/ChaosInstancedStanceModifier.h"

#include "Chaos/Capsule.h"
#include "Chaos/PBDRigidsEvolutionGBF.h"
#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "MoverSimulationTypes.h"
#include "MoverTypes.h"
#include "PBDRigidsSolver.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/PhysicsObjectExternalInterface.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosInstancedStanceModifier)

bool FChaosStanceModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FChaosStanceModifierData& OtherData = static_cast<const FChaosStanceModifierData&>(Other);
	return ActiveStance == OtherData.ActiveStance
		&& bCancelOnModeChange == OtherData.bCancelOnModeChange
		&& ModifiedCapsuleHalfHeight == OtherData.ModifiedCapsuleHalfHeight
		&& ModifiedCapsuleRadius == OtherData.ModifiedCapsuleRadius
		&& ModifiedCapsuleGroundClearance == OtherData.ModifiedCapsuleGroundClearance
		&& DefaultCapsuleHalfHeight == OtherData.DefaultCapsuleHalfHeight
		&& DefaultCapsuleRadius == OtherData.DefaultCapsuleRadius
		&& DefaultCapsuleGroundClearance == OtherData.DefaultCapsuleGroundClearance
		&& MaxSpeedOverride == OtherData.MaxSpeedOverride
		&& AccelerationOverride == OtherData.AccelerationOverride
		&& CurrentModeName == OtherData.CurrentModeName;
}

void FChaosStanceModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);

	Ar << ActiveStance;
	Ar << bCancelOnModeChange;
	Ar << ModifiedCapsuleHalfHeight;
	Ar << ModifiedCapsuleRadius;
	Ar << ModifiedCapsuleGroundClearance;
	Ar << DefaultCapsuleHalfHeight;
	Ar << DefaultCapsuleRadius;
	Ar << DefaultCapsuleGroundClearance;
	Ar << AccelerationOverride;
	Ar << MaxSpeedOverride;
	Ar << CurrentModeName;
}

UChaosStanceModifierLogic::UChaosStanceModifierLogic()
{
	SetInstancedDataType(FChaosStanceModifierData::StaticStruct());
}

void UChaosStanceModifierLogic::GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const
{
	// TODO: Eventually add other stance tags here like prone
	InOutTags.AddTag(Mover_IsCrouching);
}

void UChaosStanceModifierLogic::OnActivated(const FInstancedMovementModifierActivatedParams& Params)
{
	FChaosStanceModifierData& Data = AccessExecutionData<FChaosStanceModifierData>();
	const FName MovementMode = Params.StartingState.SyncState.MovementMode;
	UpdateStance(Params.SimContext, Params.TimeStep, MovementMode, Data, EStanceMode::Crouch);

	// Recorded to detect a mode change
	Data.CurrentModeName = MovementMode;
}

void UChaosStanceModifierLogic::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	FChaosStanceModifierData& Data = AccessExecutionData<FChaosStanceModifierData>();
	UpdateStance(Params.SimContext, Params.TimeStep, Params.StartingState.SyncState.MovementMode, Data, EStanceMode::Invalid);

	Data.CurrentModeName = NAME_None;
}

void UChaosStanceModifierLogic::OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params)
{
	FChaosStanceModifierData& Data = AccessExecutionData<FChaosStanceModifierData>();
	if (Data.bCancelOnModeChange && Data.CurrentModeName != Params.StartingState.SyncState.MovementMode)
	{
		Data.DurationMs = 0.0;
	}
}

void UChaosStanceModifierLogic::UpdateStance(const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, FName MovementMode, FChaosStanceModifierData& Data, EStanceMode NewStance) const
{
	UChaosMoverSimulation* Simulation = Cast<UChaosMoverSimulation>(SimContext.Simulation);
	if (!Simulation)
	{
		return;
	}

	const FName ModeName = Data.CurrentModeName.IsNone() ? MovementMode : Data.CurrentModeName;
	const TWeakObjectPtr<UBaseMovementMode> ModePtr = Simulation->FindMovementModeByName_Mutable(ModeName);
	IChaosMotionParametersInterface* MotionParameterInterface = UE::ChaosMover::GetModeInterface<IChaosMotionParametersInterface>(ModePtr.Get());
	IChaosCharacterFloorInterface* FloorInterface = UE::ChaosMover::GetModeInterface<IChaosCharacterFloorInterface>(ModePtr.Get());
	if (!MotionParameterInterface || !FloorInterface)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosStanceModifierLogic only works with character modes");
		return;
	}

	const FChaosMoverSimulationDefaultInputs* SimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	if (!SimInputs)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosStanceModifierLogic requires FChaosMoverSimulationDefaultInputs");
		return;
	}

	FPhysScene* Scene = SimInputs->World ? SimInputs->World->GetPhysicsScene() : nullptr;
	Chaos::FPhysicsSolver* Solver = Scene ? Scene->GetSolver() : nullptr;
	if (!Solver)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosStanceModifierLogic requires FPhysicsSolver");
		return;
	}

	if (NewStance == Data.ActiveStance)
	{
		// Happens on the first resim frame after a rollback to a frame where the activation was already active: ActiveStance was
		// restored from the sync state before the activation is replayed. The capsule must still be re-applied for physics
		// correctness on that frame only; on any other frame this is a genuine no-op.
		if (!TimeStep.bIsResimulating || !TimeStep.bIsFirstResimFrame)
		{
			UE_LOGF(LogChaosMover, Verbose, "Skipping stance change - not required");
			return;
		}
	}

	// Validates the physics object first, so a body whose proxy is being torn down mid-step isn't used.
	Chaos::FPBDRigidParticleHandle* ParticleHandle = Simulation->GetControlledParticle();
	if (!ParticleHandle)
	{
		return;
	}

	if (!GetCapsule(ParticleHandle))
	{
		UE_LOGF(LogChaosMover, Warning, "No capsule shape found in UChaosStanceModifierLogic");
		return;
	}

	// TODO: Preserve the union's other shapes (replace only the capsule) and restore the original geometry on uncrouch, here and in
	// FChaosStanceModifier. UpdateCapsule currently replaces the whole geometry with a single capsule.
	if (const Chaos::FImplicitObjectUnion* ImplicitUnion = ParticleHandle->GetGeometry()->GetObject<Chaos::FImplicitObjectUnion>())
	{
		if (ImplicitUnion->GetObjects().Num() > 1)
		{
			UE_LOGF(LogChaosMover, Warning, "UChaosStanceModifierLogic: the particle's geometry is a union of %d shapes. Changing stance replaces it with a single capsule, discarding the other shapes.",
				ImplicitUnion->GetObjects().Num());
		}
	}

	// Invalidate the particle as we are about to change the collision geometry so need to clear contacts etc.
	Solver->GetEvolution()->InvalidateParticle(ParticleHandle);

	float NewHalfHeight = 0.0f;
	float NewRadius = 0.0f;
	float NewGroundClearance = 0.0f;
	if (NewStance == EStanceMode::Crouch)
	{
		NewHalfHeight = Data.ModifiedCapsuleHalfHeight;
		NewRadius = Data.ModifiedCapsuleRadius;
		NewGroundClearance = Data.ModifiedCapsuleGroundClearance;

		if (Data.MaxSpeedOverride.IsSet())
		{
			MotionParameterInterface->OverrideMaxSpeed(Data.MaxSpeedOverride.GetValue());
		}

		if (Data.AccelerationOverride.IsSet())
		{
			MotionParameterInterface->OverrideAcceleration(Data.AccelerationOverride.GetValue());
		}
	}
	else
	{
		NewHalfHeight = Data.DefaultCapsuleHalfHeight;
		NewRadius = Data.DefaultCapsuleRadius;
		NewGroundClearance = Data.DefaultCapsuleGroundClearance;

		MotionParameterInterface->ClearMaxSpeedOverride();
		MotionParameterInterface->ClearAccelerationOverride();
	}

	UpdateCapsule(ParticleHandle, NewRadius, NewHalfHeight, NewGroundClearance, FloorInterface->GetExpectedFloorDistance());

	const EStanceMode OldStance = Data.ActiveStance;
	Data.ActiveStance = NewStance;

	// The capsule is set on the physics thread, and nothing reflects that on the game thread automatically, so a callback does it.
	Chaos::FImplicitObjectPtr NewCapsule = ParticleHandle->GetGeometry();
	Chaos::FPhysicsObjectHandle PhysicsObject = SimInputs->PhysicsObject;

	auto SetGeometryGTCallback = [NewCapsule, PhysicsObject](const FMoverSimulationEventData& EventData, const FMoverSimEventGameThreadContext& GTContext)
		{
			Chaos::FPBDRigidParticle* Particle = FPhysicsObjectExternalInterface::LockRead(PhysicsObject)->GetRigidParticle(PhysicsObject);
			if (Particle && NewCapsule.IsValid())
			{
				Particle->SetGeometry(NewCapsule);
			}
		};

	Simulation->AddEvent(MakeShared<FStanceModifiedEventData>(TimeStep, OldStance, Data.ActiveStance, SetGeometryGTCallback));
}

void UChaosStanceModifierLogic::UpdateCapsule(Chaos::FPBDRigidParticleHandle* ParticleHandle, float NewRadius, float NewHalfHeight, float NewGroundClearance, float TargetHeight)
{
	check(ParticleHandle);

	const float NewHeight = FMath::Max(2.0f * (NewHalfHeight - NewRadius), 0.0f);
	const Chaos::FVec3 Axis = Chaos::FVec3::UpVector;
	const Chaos::FVec3 NewX1 = (NewGroundClearance + NewRadius - TargetHeight) * Axis;
	const Chaos::FVec3 NewX2 = NewX1 + Axis * NewHeight;
	const Chaos::FCapsule NewCapsule(NewX1, NewX2, NewRadius);

	ParticleHandle->SetGeometry(Chaos::FImplicitObjectPtr(new Chaos::FCapsule(NewX1, NewX2, NewRadius)));
	ParticleHandle->SetCenterOfMass(NewCapsule.GetCenterf());
}

const Chaos::FCapsule* UChaosStanceModifierLogic::GetCapsule(Chaos::FPBDRigidParticleHandle* ParticleHandle)
{
	const Chaos::FImplicitObjectRef Geometry = ParticleHandle->GetGeometry();
	if (!Geometry || !Geometry->IsValidGeometry())
	{
		return nullptr;
	}

	if (const Chaos::FCapsule* FoundCapsule = Geometry->GetObject<Chaos::FCapsule>())
	{
		return FoundCapsule;
	}

	if (const Chaos::FImplicitObjectUnion* ImplicitUnion = Geometry->GetObject<Chaos::FImplicitObjectUnion>())
	{
		for (const Chaos::FImplicitObjectRef ObjectRef : ImplicitUnion->GetObjects())
		{
			if (const Chaos::FCapsule* FoundCapsule = ObjectRef->GetObject<Chaos::FCapsule>())
			{
				return FoundCapsule;
			}
		}
	}

	return nullptr;
}
