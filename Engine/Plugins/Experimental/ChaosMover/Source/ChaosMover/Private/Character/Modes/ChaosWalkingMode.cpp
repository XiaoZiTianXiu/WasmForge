// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Modes/ChaosWalkingMode.h"

#include "Chaos/ContactModification.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/Executors/ChaosCharacterWalkingExecutor.h"
#include "ChaosMover/Character/Sources/ChaosCharacterWalkingSource.h"
#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Character/Transitions/ChaosCharacterFallingCheck.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "Chaos/ParticleHandle.h"
#include "MoverComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosWalkingMode)

UChaosWalkingMode::UChaosWalkingMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bSupportsAsync = true;
	GameplayTags.AddTag(Mover_IsOnGround);
	SharedSettingsClasses.Add(USharedChaosCharacterMovementSettings::StaticClass());

	MoveExecutor = CreateDefaultSubobject<UChaosCharacterWalkingExecutor>(TEXT("WalkingExecutor"));
	MoveSource   = CreateDefaultSubobject<UChaosCharacterWalkingSource>(TEXT("WalkingSource"));

	Transitions.Add(CreateDefaultSubobject<UChaosCharacterFallingCheck>(TEXT("DefaultFallingCheck")));
}

void UChaosWalkingMode::OnRegistered(const FName ModeName, const FMoverSimContext& SimContext)
{
	Super::OnRegistered(ModeName, SimContext);

	TObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsPtr = GetMoverComponent()->FindSharedSettings<USharedChaosCharacterMovementSettings>();
	if (ensureMsgf(SharedSettingsPtr, TEXT("UChaosWalkingMode failed to find USharedChaosCharacterMovementSettings on %s. Movement may not function properly."), *GetPathNameSafe(this)))
	{
		SharedSettingsWeakPtr = SharedSettingsPtr.Get();
	}
}

void UChaosWalkingMode::ModifyContacts(const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationInputData& InputData, const UE::ChaosMover::FSimulationOutputData& OutputData, Chaos::FCollisionContactModifier& Modifier) const
{
	Super::ModifyContacts(TimeStep, InputData, OutputData, Modifier);

	check(Simulation);

	// Get the updated (character) particle
	const FChaosMoverSimulationDefaultInputs* SimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
	Chaos::FGeometryParticleHandle* UpdatedParticle = Simulation->GetControlledParticle();
	if (!SimInputs || !UpdatedParticle)
	{
		return;
	}

	TStrongObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsStrongPtr = SharedSettingsWeakPtr.Pin();
	if (!SharedSettingsStrongPtr)
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosWalkingMode unable to read from shared settings (USharedChaosCharacterMovementSettings)");
		return;
	}
	const USharedChaosCharacterMovementSettings* SharedSettings = SharedSettingsStrongPtr.Get();
	check(SharedSettings);

	// Try and find the ground particle if there is one in the latest floor result
	Chaos::FGeometryParticleHandle* GroundParticle = nullptr;
	FFloorCheckResult FloorResult;
	FloorResult.FloorDist = 1.0e10;
	if (const UMoverBlackboard* SimBlackboard = Simulation->GetBlackboard())
	{
		SimBlackboard->TryGet(CommonBlackboard::LastFloorResult, FloorResult);
		UE::ChaosMover::FGroundDynamicsInfo GroundDynamicsInfo;
		SimBlackboard->TryGet(UE::ChaosMover::Blackboard::GroundDynamicsInfo, GroundDynamicsInfo);
		Chaos::FReadPhysicsObjectInterface_Internal Interface = Chaos::FPhysicsObjectInternalInterface::GetRead();
		GroundParticle = Interface.GetParticle(GroundDynamicsInfo.GetGroundPhysicsObject(FloorResult));
	}

	const float CharacterHeight = UpdatedParticle->GetX().Dot(SimInputs->UpDir);
	const float EndCapHeight = CharacterHeight - SimInputs->PawnCollisionHalfHeight + SimInputs->PawnCollisionRadius;
	constexpr float CosThetaMax = 0.707f;

	const IChaosCharacterConstraintInterface* ConstraintInterface =
		UE::ChaosMover::GetModeInterface<IChaosCharacterConstraintInterface>(this);
	const float WalkingGroundDamping = ConstraintInterface ? ConstraintInterface->GetGroundDamping() : 0.0f;

	float MinContactHeightStepUps = CharacterHeight - 1.0e10f;
	if (ConstraintInterface)
	{
		const float StepDistance = FMath::Abs(ConstraintInterface->GetTargetHeight() - FloorResult.FloorDist);
		if (StepDistance >= UE_KINDA_SMALL_NUMBER)
		{
			MinContactHeightStepUps = CharacterHeight - ConstraintInterface->GetTargetHeight() + (1.0f + WalkingGroundDamping) * SharedSettings->MaxStepHeight;
		}
	}

	for (Chaos::FContactPairModifier& PairModifier : Modifier.GetContacts(UpdatedParticle))
	{
		const int32 CharacterIdx = UpdatedParticle == PairModifier.GetParticlePair()[0] ? 0 : 1;
		Chaos::FGeometryParticleHandle* OtherParticle = PairModifier.GetOtherParticle(UpdatedParticle);
		if (!OtherParticle)
		{
			continue;
		}
		const bool bOtherParticleIsGround = OtherParticle == GroundParticle;

		for (int32 Idx = 0; Idx < PairModifier.GetNumContacts(); ++Idx)
		{
			Chaos::FVec3 Point0, Point1;
			PairModifier.GetWorldContactLocations(Idx, Point0, Point1);
			Chaos::FVec3 CharacterPoint = CharacterIdx == 0 ? Point0 : Point1;

			Chaos::FVec3 ContactNormal = PairModifier.GetWorldNormal(Idx);
			if ((ContactNormal.Z > CosThetaMax) && CharacterPoint.Z < EndCapHeight)
			{
				// Disable any nearly vertical contact with the end cap of the capsule
				// This will be handled by the character ground constraint
				PairModifier.SetContactPointDisabled(Idx);
			}
			else if (bOtherParticleIsGround && CharacterPoint.Z < MinContactHeightStepUps)
			{
				// In the case of steps ups disable all contacts below the max step height
				PairModifier.SetContactPointDisabled(Idx);
			}
		}
	}
}


void UChaosWalkingMode::UpdateConstraintSettings(Chaos::FCharacterGroundConstraintSettings& ConstraintSettings) const
{
	if (IChaosCharacterConstraintInterface* ConstraintInterface = Cast<IChaosCharacterConstraintInterface>(MoveExecutor))
	{
		ConstraintInterface->UpdateConstraintSettings(ConstraintSettings);
	}
}

float UChaosWalkingMode::GetMaxSpeed() const
{
	if (const IChaosMotionParametersInterface* MotionInterface = UE::ChaosMover::GetModeInterface<IChaosMotionParametersInterface>(this))
	{
		return MotionInterface->GetMaxSpeed();
	}
	return 0.0f;
}

void UChaosWalkingMode::OverrideMaxSpeed(float Value)
{
	if (IChaosMotionParametersInterface* MotionInterface = UE::ChaosMover::GetModeInterface<IChaosMotionParametersInterface>(this))
	{
		MotionInterface->OverrideMaxSpeed(Value);
	}
}

void UChaosWalkingMode::ClearMaxSpeedOverride()
{
	if (IChaosMotionParametersInterface* MotionInterface = UE::ChaosMover::GetModeInterface<IChaosMotionParametersInterface>(this))
	{
		MotionInterface->ClearMaxSpeedOverride();
	}
}

float UChaosWalkingMode::GetMaxWalkSlopeCosine() const
{
	if (const IChaosCharacterFloorInterface* FloorInterface = Cast<const IChaosCharacterFloorInterface>(MoveExecutor))
	{
		return FloorInterface->GetMaxWalkSlopeCosine();
	}
	return 0.707f;
}
