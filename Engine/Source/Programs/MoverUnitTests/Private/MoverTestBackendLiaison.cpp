// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestBackendLiaison.h"
#include "MoverTestObject.h"
#include "MoverTestTypes.h"
#include "MoverSimulationTypes.h"
#include "MoverDataModelTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoverTestBackendLiaison)

void UMoverTestBackendLiaison::Initialize(IMoverObjectInterface* InMoverObject)
{
	Uninitialize();

	// This liaison only drives test objects, so resolve that concrete type up front. Everything below can then
	// assume a valid mover object without repeating cast or null checks.
	UMoverTestObject* TestObj = InMoverObject ? Cast<UMoverTestObject>(InMoverObject) : nullptr;
	if (!ensureMsgf(TestObj != nullptr, TEXT("UMoverTestBackendLiaison::Initialize requires a UMoverTestObject.")))
	{
		return;
	}

	MoverObjectObj = TestObj;
	MoverObjectInterface = InMoverObject;

	// Start the simulation clock at frame 0, t=0. Tick advances it from here.
	CurrentTimeStep = FMoverTimeStep();
	CurrentTimeStep.ServerFrame = 0;
	CurrentTimeStep.BaseSimTimeMs = 0.0;

	// Create and initialise the simulation, borrowing the mover object's
	// registered movement modes and initial transform.
	Simulation = NewObject<UMoverTestObjectSimulation>(this, TEXT("Simulation"));

	UMoverTestObjectSimulation::FInitParams Params;
	Params.World = TestObj->GetWorld();
	Params.SimulationOwner = TestObj;
	Params.InitialLocation = TestObj->GetLocation();
	Params.InitialRotation = TestObj->GetRotation();
	Params.InitialVelocity = TestObj->GetVelocity();
	Params.ModesToRegister = TestObj->MovementModes;
	Params.GlobalTransitionsToRegister = TestObj->Transitions;
	Params.StartingMovementMode = MoveForwardModeName;
	Simulation->Init(Params);

	// Establish the starting simulation state once. Tick carries it forward from here, the way a real backend
	// does; re-initializing per tick would discard active modifiers, layered moves and the current mode.
	Simulation->InitializeSimulationState(CurrentSyncState, CurrentAuxState);

	// Give the mover object a reference to the simulation
	MoverObjectInterface->SetSimulation(*Simulation);
}


void UMoverTestBackendLiaison::Tick(float InDeltaTime)
{
	if (!ensureMsgf(Simulation != nullptr, TEXT("UMoverTestBackendLiaison::Tick requires Initialize() to be called first.")))
	{
		return;
	}

	if (!MoverObjectInterface || !MoverObjectObj)
	{
		return;
	}

	// Continue from the previous tick's output, then apply the mover object's current transform (the test can
	// set that via IMoverObjectInterface before calling Tick).
	FMoverSyncState SyncState = CurrentSyncState;
	FMoverAuxStateContext AuxState = CurrentAuxState;

	FMoverDefaultSyncState& DefaultSync = SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	DefaultSync.SetTransforms_WorldSpace(
		MoverObjectInterface->GetLocation(),
		MoverObjectInterface->GetRotation(),
		MoverObjectInterface->GetVelocity(),
		FVector::ZeroVector);

	// Build tick start data.
	FMoverTickStartData StartData;
	StartData.SyncState = SyncState;
	StartData.AuxState = AuxState;

	// Let the mover object produce its own input via IMoverInputProducerInterface.
	if (IMoverInputProducerInterface* InputProducer = Cast<IMoverInputProducerInterface>(MoverObjectObj))
	{
		InputProducer->ProduceInput_Implementation(static_cast<int32>(InDeltaTime * 1000.0f), StartData.InputCmd);
	}

	CurrentTimeStep.StepMs = InDeltaTime * 1000.0f;

	FMoverTickEndData EndData;
	EndData.InitForNewFrame();

	// Run the simulation tick.
	Simulation->SimulationTick(CurrentTimeStep, StartData, EndData);

	for (const TSharedPtr<FMoverSimulationEventData>& Event : Simulation->ConsumeEvents())
	{
		if (const FMoverSimulationEventData* EventData = Event.Get())
		{
			MoverObjectInterface->DispatchSimulationEvent(*EventData);
		}
	}

	CurrentSyncState = EndData.SyncState;
	CurrentAuxState = EndData.AuxState;

	// Forward the results back to the mover object
	if (MoverObjectInterface)
	{
		MoverObjectInterface->OnStateUpdated(EndData.SyncState, EndData.AuxState);

		// Update the test object's transform from the output sync state so that
		// the next tick's seed reads the correct accumulated state.
		if (const FMoverDefaultSyncState* OutputSync = EndData.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>())
		{
			if (UMoverTestObject* TestObj = Cast<UMoverTestObject>(MoverObjectObj))
			{
				TestObj->SetLocation(OutputSync->GetLocation_WorldSpace());
				TestObj->SetRotation(OutputSync->GetOrientation_WorldSpace());
				TestObj->SetVelocity(OutputSync->GetVelocity_WorldSpace());
			}
		}
	}

	// BaseSimTimeMs is the time at the START of a step, so it only advances once the step is complete.
	++CurrentTimeStep.ServerFrame;
	CurrentTimeStep.BaseSimTimeMs += CurrentTimeStep.StepMs;
}

void UMoverTestBackendLiaison::Uninitialize()
{
	if (Simulation)
	{
		Simulation->Uninit();
		Simulation = nullptr;
	}

	MoverObjectObj = nullptr;
	MoverObjectInterface = nullptr;
	CurrentTimeStep = FMoverTimeStep();
	CurrentSyncState = FMoverSyncState();
	CurrentAuxState = FMoverAuxStateContext();
}

IMoverObjectInterface* UMoverTestBackendLiaison::GetMoverObject() const
{
	return MoverObjectInterface;
}
