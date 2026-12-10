// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Behaviors/ChaosMoverSimulationBehaviors.h"

#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/ChaosMovementMode.h"
#include "ChaosMover/Character/ChaosCharacterInputs.h"
#include "Character/ChaosCharacterSimUtils.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

namespace
{
	// The requested interface on the simulation's active mode, found on the mode or through a composite mode's executor
	// and source; null when there is none, which is a behavior's "nothing to do this step"
	template <typename InterfaceType, typename ContextType>
	InterfaceType* FindCurrentModeInterface(const ContextType& Context)
	{
		UChaosMoverSimulation* Sim = Cast<UChaosMoverSimulation>(Context.Simulation);
		return Sim ? UE::ChaosMover::GetModeInterface<InterfaceType>(Sim->GetCurrentMovementMode_Mutable().Get()) : nullptr;
	}
}

// ---------------------------------------------------------------------------
// FChaosCharacterDefaultInputBehavior
// ---------------------------------------------------------------------------

void FChaosCharacterDefaultInputBehavior::PreSimTick(FChaosMoverPreSimContext& Context)
{
	FCharacterDefaultInputs* CharacterInputs =
		Context.InputData.FindMutableDataByType<FCharacterDefaultInputs>();
	if (!CharacterInputs)
	{
		return;
	}

	if (CharacterInputs->GetMoveInputType() == EMoveInputType::Invalid)
	{
		CharacterInputs->SetMoveInput(EMoveInputType::DirectionalIntent, FVector::ZeroVector);
	}

	if (!CharacterInputs->SuggestedMovementMode.IsNone())
	{
		if (UChaosMoverSimulation* Sim = Cast<UChaosMoverSimulation>(Context.Simulation))
		{
			Sim->QueueNextMovementMode(CharacterInputs->SuggestedMovementMode);
		}
		CharacterInputs->SuggestedMovementMode = NAME_None;
	}
}

// ---------------------------------------------------------------------------
// FChaosMovementSettingsOverrideBehavior
// ---------------------------------------------------------------------------

void FChaosMovementSettingsOverrideBehavior::PreSimTick(FChaosMoverPreSimContext& Context)
{
	UChaosMoverSimulation* Sim = Cast<UChaosMoverSimulation>(Context.Simulation);
	if (!Sim)
	{
		return;
	}

	if (const FChaosMovementSettingsOverrides* Overrides =
			Context.InputData.FindDataByType<FChaosMovementSettingsOverrides>())
	{
		TWeakObjectPtr<UBaseMovementMode> ModePtr = !Overrides->ModeName.IsNone()
			? Sim->FindMovementModeByName_Mutable(Overrides->ModeName)
			: Sim->GetCurrentMovementMode_Mutable();

		if (IChaosMotionParametersInterface* MotionInterface =
				UE::ChaosMover::GetModeInterface<IChaosMotionParametersInterface>(ModePtr.Get()))
		{
			MotionInterface->OverrideMaxSpeed(Overrides->MaxSpeedOverride);
			MotionInterface->OverrideAcceleration(Overrides->AccelerationOverride);
		}
	}

	if (const FChaosMovementSettingsOverridesRemover* Remover =
			Context.InputData.FindDataByType<FChaosMovementSettingsOverridesRemover>())
	{
		TWeakObjectPtr<UBaseMovementMode> ModePtr = !Remover->ModeName.IsNone()
			? Sim->FindMovementModeByName_Mutable(Remover->ModeName)
			: Sim->GetCurrentMovementMode_Mutable();

		if (IChaosMotionParametersInterface* MotionInterface =
				UE::ChaosMover::GetModeInterface<IChaosMotionParametersInterface>(ModePtr.Get()))
		{
			MotionInterface->ClearMaxSpeedOverride();
			MotionInterface->ClearAccelerationOverride();
		}
	}
}

// ---------------------------------------------------------------------------
// FChaosCharacterFloorBehavior
// ---------------------------------------------------------------------------

void FChaosCharacterFloorBehavior::PreSimTick(FChaosMoverPreSimContext& Context)
{
	IChaosCharacterFloorInterface* FloorInterface =
		FindCurrentModeInterface<IChaosCharacterFloorInterface>(Context);
	if (!FloorInterface)
	{
		return;
	}

	UE::ChaosMover::UpdateCurrentFloor(Context, *FloorInterface);
}

void FChaosCharacterFloorBehavior::PostSimTick(FChaosMoverPostSimContext& Context)
{
	IChaosCharacterFloorInterface* FloorInterface =
		FindCurrentModeInterface<IChaosCharacterFloorInterface>(Context);
	if (!FloorInterface)
	{
		return;
	}

	UE::ChaosMover::ApplyGroundAndWaterResults(Context, FloorInterface);
}

// ---------------------------------------------------------------------------
// FChaosCharacterConstraintBehavior
// ---------------------------------------------------------------------------

void FChaosCharacterConstraintBehavior::PostSimTick(FChaosMoverPostSimContext& Context)
{
	IChaosCharacterConstraintInterface* ConstraintInterface =
		FindCurrentModeInterface<IChaosCharacterConstraintInterface>(Context);
	if (!ConstraintInterface)
	{
		return;
	}

	UE::ChaosMover::ConfigureCharacterGroundConstraint(Context, ConstraintInterface);
}

// ---------------------------------------------------------------------------
// FChaosKinematicActuationBehavior
// ---------------------------------------------------------------------------

void FChaosKinematicActuationBehavior::PostSimTick(FChaosMoverPostSimContext& Context)
{
	if (!FindCurrentModeInterface<IChaosKinematicActuationInterface>(Context))
	{
		return;
	}

	UChaosMoverSimulation* ChaosSimulation = Cast<UChaosMoverSimulation>(Context.Simulation);
	if (!ChaosSimulation)
	{
		return;
	}

	const FMoverDefaultSyncState* PostSimSyncState =
		Context.SyncStateData.FindDataByType<FMoverDefaultSyncState>();
	if (!PostSimSyncState)
	{
		return;
	}

	if (!ChaosSimulation->IsControlledParticleKinematic())
	{
		ChaosSimulation->SetControlledParticleKinematic();
	}

	ChaosSimulation->SetActuationTargetTransform(PostSimSyncState->GetTransform_WorldSpace());
}
