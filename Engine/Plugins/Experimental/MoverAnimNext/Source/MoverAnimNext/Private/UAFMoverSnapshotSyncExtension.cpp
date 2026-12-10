// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverSnapshotSyncExtension.h"

#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"
#include "UAFMoverGraphStep.h"
#include "UAFMoverSimulationHost.h"
#include "UAFMoverTypes.h"

void FUAFMoverSnapshotSyncExtension::OnPostStep(FMoverPostStepContext& Context) const
{
	// A host that keeps its step state in the sync state already carries the snapshot there
	UMoverSimulation* HostSimulation = Context.SimContext.Simulation.Get();
	const TSharedPtr<IUAFMoverSimulationHost> StorageHost = HostSimulation ? UE::UAF::Mover::FindOrCreateHost(*HostSimulation) : nullptr;
	if (StorageHost && StorageHost->UsesSyncStateStorage())
	{
		return;
	}

	FMoverDataCollection& SyncData = Context.SyncState.SyncStateCollection;
	if (!UE::UAF::Mover::IsSnapshotInSyncState())
	{
		SyncData.RemoveDataByType(FUAFMoverGraphSnapshot::StaticStruct());
		return;
	}

	// This step's capture sits in the simulation's local state; a step whose graphs did not run keeps the previous one
	UMoverSimulation* Simulation = Context.SimContext.Simulation.Get();
	const TSharedPtr<IUAFMoverSimulationHost> Host = Simulation ? UE::UAF::Mover::FindOrCreateHost(*Simulation) : nullptr;
	const FUAFMoverGraphSnapshot* Captured = Host ? Host->GetStepState().FindDataByType<FUAFMoverGraphSnapshot>() : nullptr;
	if (!Captured && Host)
	{
		Captured = Host->GetPreviousStepState().FindDataByType<FUAFMoverGraphSnapshot>();
	}

	if (Captured)
	{
		SyncData.FindOrAddMutableDataByType<FUAFMoverGraphSnapshot>() = *Captured;
	}
	else
	{
		SyncData.RemoveDataByType(FUAFMoverGraphSnapshot::StaticStruct());
	}
}
