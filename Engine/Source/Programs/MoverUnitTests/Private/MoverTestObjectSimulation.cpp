// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestObjectSimulation.h"
#include "MovementModeStateMachine.h"
#include "MovementMode.h"
#include "MovementModeTransition.h"
#include "MoverSimulationTypes.h"
#include "MoverDataModelTypes.h"
#include "MoverObjectInterface.h"

UMoverTestObjectSimulation::UMoverTestObjectSimulation()
{
}

void UMoverTestObjectSimulation::BeginDestroy()
{
	Uninit();
	Super::BeginDestroy();
}

void UMoverTestObjectSimulation::Init(const FInitParams& InInitParams)
{
	Uninit();
	InitParams = InInitParams;

	LastMovementMode = InitParams.StartingMovementMode;

	ModeFSM = NewObject<UMovementModeStateMachine>(this, TEXT("TestSimStateMachine"), RF_Transient);
	ModeFSM->SetSimulation(*this);

	RegisterMovementModes(InitParams.ModesToRegister, InitParams.StartingMovementMode);

	for (UBaseMovementModeTransition* Transition : InitParams.GlobalTransitionsToRegister)
	{
		if (Transition)
		{
			ModeFSM->RegisterGlobalTransition(Transition);
		}
	}
}

void UMoverTestObjectSimulation::InitializeSimulationState(FMoverSyncState& OutSync, FMoverAuxStateContext& OutAux)
{
	OutSync = FMoverSyncState();	// start fresh
	OutAux = FMoverAuxStateContext();

	// Seed the default sync state transform from the init params.
	FMoverDefaultSyncState& MoverState = OutSync.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	MoverState.SetTransforms_WorldSpace(
		InitParams.InitialLocation,
		InitParams.InitialRotation,
		InitParams.InitialVelocity,
		FVector::ZeroVector);	// no initial angular velocity

	OutSync.MovementMode = LastMovementMode;
}

FMoverSimContext UMoverTestObjectSimulation::MakeSimContext() const
{
	// There is no UMoverComponent for a standalone test object, so SimulationOwner is the test object (or null); the
	// state machine tolerates a non-UMoverComponent owner
	FMoverSimContext SimContext = Super::MakeSimContext();
	SimContext.SimulationOwner = InitParams.SimulationOwner.Get();
	return SimContext;
}

void UMoverTestObjectSimulation::DoSimulationTick(const FMoverTimeStep& InTimeStep, FMoverTickStartData& StartData, FMoverTickEndData& EndData)
{
	if (!ModeFSM)
	{
		return;
	}

	// Carry aux state forward.
	EndData.AuxState = StartData.AuxState;

	// Carry the default sync state over from the prior frame, matching UMoverComponent's default persistent sync state types and
	// UKinematicActorSimulation::PrepareStateDataForNewFrame. Without this, a substep where a transition replaces the mode's simulation
	// tick would start from a default-initialized state instead of the prior frame's.
	if (const FMoverDataStructBase* PriorDefaultSyncState = StartData.SyncState.SyncStateCollection.FindDataByType(FMoverDefaultSyncState::StaticStruct()))
	{
		EndData.SyncState.SyncStateCollection.AddDataByCopy(PriorDefaultSyncState);
	}

	// Tick the state machine. No scene components in the standalone test path.
	ModeFSM->OnSimulationTick(
		GetBlackboard_Mutable(),
		MakeSimContext(),
		StartData,
		InTimeStep,
		OUT EndData);

	EndData.SyncState.MovementMode = ModeFSM->GetCurrentModeName();

	// Save the current mode for the next frame's seed
	LastMovementMode = ModeFSM->GetCurrentModeName();
}

TArray<FMoverInstanceHandle> UMoverTestObjectSimulation::ConsumeQueuedInstancedModifierCancellations()
{
	TArray<FMoverInstanceHandle> Cancellations = Super::ConsumeQueuedInstancedModifierCancellations();
	Cancellations.Append(MoveTemp(CancellationsToInjectOnNextDrain));
	CancellationsToInjectOnNextDrain.Reset();
	return Cancellations;
}

bool UMoverTestObjectSimulation::CanRunModifierLogic(const UMovementModifierLogic& Logic) const
{
	return !bRequireAsyncModifierLogic || Logic.CanRunAsync();
}

void UMoverTestObjectSimulation::Uninit()
{
	if (ModeFSM)
	{
		ModeFSM->Uninit();
	}

	// Mirrors UKinematicActorSimulation::Uninit.
	UnregisterAllModifierLogic();

	ModeFSM = nullptr;
	InitParams = FInitParams();
}

FMovementModifierHandle UMoverTestObjectSimulation::QueueMovementModifier(TSharedPtr<FMovementModifierBase> Modifier)
{
	return ModeFSM ? ModeFSM->QueueMovementModifier(Modifier) : FMovementModifierHandle();
}

void UMoverTestObjectSimulation::CancelModifierFromHandle(FMovementModifierHandle ModifierHandle)
{
	if (ModeFSM)
	{
		ModeFSM->CancelModifierFromHandle(ModifierHandle);
	}
}

bool UMoverTestObjectSimulation::HasFeaturesWithTag(FGameplayTag TagToMatch, bool bRequireExactMatch) const
{
	return ModeFSM ? ModeFSM->HasFeaturesWithTag(TagToMatch, bRequireExactMatch) : false;
}

void UMoverTestObjectSimulation::CancelFeaturesWithTag(FGameplayTag TagToCancel, bool bRequireExactMatch)
{
	if (ModeFSM)
	{
		ModeFSM->CancelFeaturesWithTag(TagToCancel, bRequireExactMatch);
	}
}

void UMoverTestObjectSimulation::QueueNextMode(FModeChangeParams ModeChangeParams)
{
	if (ModeFSM && ModeChangeParams.DesiredModeName != NAME_None)
	{
		ModeFSM->QueueNextMode(ModeChangeParams.DesiredModeName, ModeChangeParams.bShouldReenter);
	}
}

void UMoverTestObjectSimulation::RegisterMovementModes(const TMap<FName, TObjectPtr<UBaseMovementMode>>& ModeMap, FName StartingModeName)
{
	if (!ModeFSM)
	{
		return;
	}

	for (const auto& Pair : ModeMap)
	{
		if (Pair.Value)
		{
			ModeFSM->RegisterMovementMode(Pair.Key, Pair.Value, /*bIsDefaultMode=*/ Pair.Key == StartingModeName);
		}
	}
}
