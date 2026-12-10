// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DefaultMovementSet/MoverMontageSimulationTypes.h"
#include "MoverTypes.h"
#include "ChaosMoverSourceBase.generated.h"

#define UE_API CHAOSMOVER_API

class UChaosMoverSimulation;
class UMoverBlackboard;
struct FMoverTickStartData;
struct FMoverTimeStep;
struct FMoverTime;
struct FProposedMove;

/**
 * Abstract base class for move sources.
 *
 * A move source is responsible for producing a FProposedMove from simulation state. It
 * decouples the "what velocity to generate" concern from the movement mode, allowing the
 * same generation logic to be reused across different modes or physics backends.
 *
 * All methods must be safe to call from the physics simulation thread: no access to
 * AActor or UActorComponent is permitted.
 */
UCLASS(Abstract, MinimalAPI, EditInlineNew, DefaultToInstanced)
class UChaosMoverSourceBase : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Called on the game thread during the owning mode's OnRegistered, after the paired
	 * executor's OnModeRegistered has run. Subclasses may override to resolve shared
	 * settings or cache physics parameters from the executor before simulation begins.
	 */
	virtual void OnModeRegistered(const FName ModeName) {}

	/**
	 * Called on the game thread during the owning mode's OnUnregistered. Subclasses
	 * should release any references acquired in OnModeRegistered.
	 */
	virtual void OnModeUnregistered() {}

	/** Called once when the owning mode is activated. Async-safe. */
	virtual void OnStart_Async(UMoverBlackboard* SimBlackboard, const FMoverTime& SimTime) {}

	/**
	 * Produces a proposed move from the current simulation state. Called during the mode's
	 * GenerateMove phase. Async-safe: no AActor or UActorComponent access.
	 */
	virtual void GenerateMove_Async(
		const FMoverTickStartData& StartState,
		const FMoverTimeStep& TimeStep,
		UMoverBlackboard* SimBlackboard,
		FProposedMove& OutProposedMove) {}

	/** Returns true when this source has naturally expired (e.g. a duration-limited move has elapsed). */
	virtual bool IsFinished(double CurrentSimTimeMs) const { return false; }

	/** Called when the owning mode is deactivated or when IsFinished() returns true. Async-safe. */
	virtual void OnEnd_Async(UMoverBlackboard* SimBlackboard, double CurrentSimTimeMs) {}

	/**
	 * Append simulation-authoritative montage state to OutEntries so the game thread can drive
	 * FAnimMontageInstance from this source's output. Called once per substep from
	 * UChaosMoverSimulation::SimulationTick alongside the equivalent call on FLayeredMoveGroup.
	 * Default implementation is a no-op: sources with no montage output need not override.
	 */
	virtual void AppendMontageOutputEntry(TArray<FMoverSimDrivenMontageEntry>& OutEntries, const FMoverTimeStep& TimeStep) const {}

	/**
	 * Returns the set of SyncState struct types this source persists across frames.
	 * UChaosCompositeMovementMode pre-populates PersistentState from StartState for each
	 * declared type before calling GenerateMove_Async, then dumps PersistentState back
	 * into OutputState after the executor runs.
	 * Default returns empty (no persistent state). Override to declare owned types.
	 */
	virtual TConstArrayView<const UScriptStruct*> GetPersistentSyncStateTypes() const { return {}; }

	/**
	 * Staging area for SyncState structs that this source reads and writes each tick.
	 * Pre-populated by UChaosCompositeMovementMode before GenerateMove_Async for types
	 * declared in GetPersistentSyncStateTypes(), then dumped to OutputState after the executor.
	 * Sources access this directly: FindOrAddMutableDataByType<T>() to read/write state.
	 */
	FMoverDataCollection PersistentState;

	/**
	 * Propagates the simulation reference so that the source can access simulation-level
	 * information.
	 */
	virtual void SetSimulation(UChaosMoverSimulation* InSimulation)
	{
		Simulation = InSimulation;
	}

protected:
	UChaosMoverSimulation* Simulation = nullptr;
};

#undef UE_API
