// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "MoverObjectInterface.h"
#include "MovementModifier.h"
#include "MoverTestObjectSimulation.h"
#include "MoverTypes.h"
#include "MoverTestBackendLiaison.generated.h"

/**
 * Test backend liaison UObject for exercising the IMoverObjectInterface
 * without coupling to the full Mover backend infrastructure.
 *
 * Test cases create one, initialize it with a MoverObject, tick it, and
 * eventually uninitialize it — mirroring how a real backend liaison works.
 *
 * The liaison creates and owns the UMoverTestObjectSimulation, reads the
 * mover object's current transform each frame, seeds the sync state, runs
 * DoSimulationTick, and propagates results back to the mover object via
 * IMoverObjectInterface::OnStateUpdated.
 */
UCLASS(MinimalAPI, BlueprintType)
class UMoverTestBackendLiaison : public UObject
{
	GENERATED_BODY()

public:
	/** Bind to an object implementing IMoverObjectInterface and initialise the simulation. */
	void Initialize(IMoverObjectInterface* InMoverObject);

	/** Advance simulation by InDeltaTime seconds. */
	void Tick(float InDeltaTime);


	/** Release the bound object and destroy the simulation. */
	void Uninitialize();

	/** The bound mover object, if any. */
	IMoverObjectInterface* GetMoverObject() const;

	/** The sync state that seeds the next tick. */
	const FMoverSyncState& GetCurrentSyncState() const { return CurrentSyncState; }

	/** Replaces the sync state that seeds the next tick, the way a backend applying a correction from the authority would. */
	void SetCurrentSyncState(const FMoverSyncState& InSyncState) { CurrentSyncState = InSyncState; }

	/** Marks the following ticks as resimulating (or not), the way a backend replaying frames after a correction would. */
	void SetResimulating(bool bIsResimulating) { CurrentTimeStep.bIsResimulating = bIsResimulating; }

private:
	/** The bound object's UObject, kept alive for GC purposes. */
	UPROPERTY(Transient)
	TObjectPtr<UObject> MoverObjectObj;

	/** Cached interface pointer into MoverObjectObj. */
	IMoverObjectInterface* MoverObjectInterface = nullptr;

	/** The simulation owned by this liaison. */
	UPROPERTY(Transient)
	TObjectPtr<UMoverTestObjectSimulation> Simulation;

	/** Running simulation clock for this liaison */
	FMoverTimeStep CurrentTimeStep;

	/**
	 * Simulation state that persists across ticks. Initialized once by Initialize(), used to seed each tick's start
	 * data, and replaced with the tick's output. 
	 */
	FMoverSyncState CurrentSyncState;
	FMoverAuxStateContext CurrentAuxState;
};
