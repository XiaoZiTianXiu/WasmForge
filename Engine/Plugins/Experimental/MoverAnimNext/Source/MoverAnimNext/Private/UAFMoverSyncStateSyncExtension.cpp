// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverSyncStateSyncExtension.h"

#include "MoverSimulation.h"
#include "UAFMoverKinematicHost.h"
#include "UAFMoverSimulationHost.h"
#include "UAFMoverTypes.h"

namespace UE::UAF::Mover
{
	namespace
	{
		// The simulation's host when it keeps its step state in the sync state, else null
		TSharedPtr<FUAFMoverKinematicHost> FindSyncStateHost(const FMoverSimContext& SimContext)
		{
			UMoverSimulation* Simulation = SimContext.Simulation.Get();
			const TSharedPtr<IUAFMoverSimulationHost> Host = Simulation ? FindOrCreateHost(*Simulation) : nullptr;
			if (!Host || !Host->UsesSyncStateStorage())
			{
				return nullptr;
			}
			return StaticCastSharedPtr<FUAFMoverKinematicHost>(Host);
		}

		template<typename T>
		void CopyEntry(const FMoverDataCollection& From, FMoverDataCollection& To)
		{
			if (const T* Entry = From.FindDataByType<T>())
			{
				To.FindOrAddMutableDataByType<T>() = *Entry;
			}
		}

		void CopyRunnerState(const FMoverDataCollection& From, FMoverDataCollection& To)
		{
			CopyEntry<FUAFMoverGraphStepResults>(From, To);
			CopyEntry<FUAFMoverGraphSnapshot>(From, To);
			CopyEntry<FUAFMoverTrajectoryHistory>(From, To);
		}
	}
}

void FUAFMoverSyncStateSyncExtension::OnPreStep(FMoverPreStepContext& Context) const
{
	const TSharedPtr<UE::UAF::Mover::FUAFMoverKinematicHost> Host = UE::UAF::Mover::FindSyncStateHost(Context.SimContext);
	if (!Host)
	{
		return;
	}

	FMoverDataCollection& Previous = Host->GetPreviousStepState_Mutable();
	Previous.Empty();
	UE::UAF::Mover::CopyRunnerState(Context.SyncState.SyncStateCollection, Previous);
	Host->GetStepState().Empty();
}

void FUAFMoverSyncStateSyncExtension::OnPostStep(FMoverPostStepContext& Context) const
{
	const TSharedPtr<UE::UAF::Mover::FUAFMoverKinematicHost> Host = UE::UAF::Mover::FindSyncStateHost(Context.SimContext);
	if (!Host)
	{
		return;
	}

	UE::UAF::Mover::CopyRunnerState(Host->GetStepState(), Context.SyncState.SyncStateCollection);
}
