// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCompositeMovementMode)


UChaosCompositeMovementMode::UChaosCompositeMovementMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bSupportsAsync = true;
}

void UChaosCompositeMovementMode::OnRegistered(const FName ModeName, const FMoverSimContext& SimContext)
{
	Super::OnRegistered(ModeName, SimContext);

	if (MoveSource && Simulation)
	{
		MoveSource->SetSimulation(Simulation);
	}

	if (MoveExecutor && Simulation)
	{
		MoveExecutor->SetSimulation(Simulation);
	}

	if (MoveExecutor)
	{
		MoveExecutor->OnModeRegistered(ModeName);
	}

	if (MoveSource)
	{
		MoveSource->OnModeRegistered(ModeName);
	}
}

void UChaosCompositeMovementMode::OnUnregistered(const FMoverSimContext& SimContext)
{
	if (MoveSource)
	{
		MoveSource->OnModeUnregistered();
		MoveSource->SetSimulation(nullptr);
	}

	if (MoveExecutor)
	{
		MoveExecutor->OnModeUnregistered();
		MoveExecutor->SetSimulation(nullptr);
	}

	Super::OnUnregistered(SimContext);
}

void UChaosCompositeMovementMode::Activate(const FMoverEventContext& Context, FName PrevModeName, const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, FMoverSyncState* OutSyncState, FMoverAuxStateContext* OutAuxState)
{
	Super::Activate(Context, PrevModeName, SimContext, StartState, OutSyncState, OutAuxState);

	bMoveSourceEnded = false;

	if (MoveSource && Simulation)
	{
		FMoverTime SimTime;
		SimTime.TimeMs     = Context.EventTimeMs;
		SimTime.FrameCount = Context.ServerFrame;
		MoveSource->OnStart_Async(Simulation->GetBlackboard_Mutable(), SimTime);
	}
}

void UChaosCompositeMovementMode::Deactivate(const FMoverEventContext& Context, FName InNextModeName, const FMoverSimContext& SimContext)
{
	if (MoveSource && Simulation && !bMoveSourceEnded)
	{
		MoveSource->OnEnd_Async(Simulation->GetBlackboard_Mutable(), Context.EventTimeMs);
	}

	Super::Deactivate(Context, InNextModeName, SimContext);
}

void UChaosCompositeMovementMode::GenerateMove_Implementation(const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	if (!MoveSource)
	{
		return;
	}

	// Pre-populate the source's persistent state staging area from StartState so the source
	// can read/write it freely during GenerateMove_Async without touching the const StartState.
	// Clear first so stale entries from previous ticks (or any path other than this populate
	// loop) do not survive into the output.
	MoveSource->PersistentState.Empty();
	for (const UScriptStruct* Type : MoveSource->GetPersistentSyncStateTypes())
	{
		if (const FMoverDataStructBase* Entry = StartState.SyncState.SyncStateCollection.FindDataByType(Type))
		{
			MoveSource->PersistentState.AddDataByCopy(Entry);
		}
	}

	UMoverBlackboard* SimBlackboard = Simulation ? Simulation->GetBlackboard_Mutable() : nullptr;
	MoveSource->GenerateMove_Async(StartState, TimeStep, SimBlackboard, OutProposedMove);
}

void UChaosCompositeMovementMode::SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	if (MoveExecutor)
	{
		MoveExecutor->ExecuteMove_Async(Params, OutputState);
	}
	else
	{
		UE_LOGF(LogChaosMover, Warning, "UChaosCompositeMovementMode (%ls): No MoveExecutor set. Mode will do nothing.", *GetName());
	}

	if (MoveSource)
	{
		// Dump only the declared persistent types back into the output so ChaosMoverSimulation
		// carries them forward as the StartState for the next tick. Restricting to declared
		// types prevents undeclared entries (e.g. written directly to PersistentState by a
		// subclass) from leaking into the networked SyncState.
		for (const UScriptStruct* Type : MoveSource->GetPersistentSyncStateTypes())
		{
			if (const FMoverDataStructBase* Entry = MoveSource->PersistentState.FindDataByType(Type))
			{
				OutputState.SyncState.SyncStateCollection.AddDataByCopy(Entry);
			}
		}

		const double CurrentSimTimeMs = Params.TimeStep.BaseSimTimeMs;
		if (!bMoveSourceEnded && MoveSource->IsFinished(CurrentSimTimeMs))
		{
			bMoveSourceEnded = true;
			MoveSource->OnEnd_Async(Params.SimBlackboard, CurrentSimTimeMs);

			if (!NextModeName.IsNone())
			{
				OutputState.MovementEndState.NextModeName = NextModeName;
			}
		}
	}
}

void UChaosCompositeMovementMode::CollectSimulationInterfaces(FChaosMoverSimulationInterfaceCache& OutCache)
{
	Super::CollectSimulationInterfaces(OutCache);

	if (IChaosMoverSimulationTickInterface* SimTick = Cast<IChaosMoverSimulationTickInterface>(MoveExecutor))
	{
		OutCache.SimTickInterfaces.AddUnique(SimTick);
	}
	if (IChaosMoverSimulationTickInterface* SimTick = Cast<IChaosMoverSimulationTickInterface>(MoveSource))
	{
		OutCache.SimTickInterfaces.AddUnique(SimTick);
	}
}
