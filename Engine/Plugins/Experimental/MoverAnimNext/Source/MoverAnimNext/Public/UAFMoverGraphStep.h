// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoverTypes.h"
#include "UAFMoverSimulationHost.h"
#include "UAFMoverTypes.h"

class UMoverSimulation;
struct FMoverSimContext;
struct FMoverTickStartData;
struct FProposedMove;

namespace UE::UAF::Mover
{
	// Value of the UAFMover.SnapshotInSyncState CVar
	MOVERANIMNEXT_API bool IsSnapshotInSyncState();

	// One graph to run for one step, from whichever UAF-aware object asks first in the frame
	struct FUAFMoverGraphStepRequest
	{
		UMoverSimulation* Simulation = nullptr;
		TSharedPtr<IUAFMoverSimulationHost> Host;
		const FUAFMoverGraphBinding* Binding = nullptr;
		FMoverTimeStep TimeStep;
		const FMoverTickStartData* StartState = nullptr;
		const FMoverSimContext* SimContext = nullptr;
		const FProposedMove* ModeMove = nullptr;
		const FProposedMove* StackMove = nullptr;
		int32 PredictionSteps = 15;
		float PredictionSecondsPerStep = 0.1f;
	};

	/**
	 * Runs the binding's graph for the current frame if it has not already run this frame. Restores the graph from its
	 * snapshot, advances it through the binding's event, captures it back and records what it produced. Returns the
	 * frame result, or null when the graph could not run. Call from the simulation thread only.
	 */
	MOVERANIMNEXT_API const FUAFMoverGraphStepResult* RunGraphStepOnce(const FUAFMoverGraphStepRequest& Request);
}
