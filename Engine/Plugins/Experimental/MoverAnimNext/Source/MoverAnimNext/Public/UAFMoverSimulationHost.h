// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverSimulationTypes.h"
#include "MoverTypes.h"

class UBaseMovementMode;
class UClass;
class UMoverSimulation;

// Predicted path as a chain of deltas anchored at BaseTransform. Deltas[0] is the identity; each later delta is
// relative to the previous sample. The host fills SimTimeMs.
struct FUAFMoverPredictedTrajectory
{
	FTransform BaseTransform = FTransform::Identity;
	TArray<FTrajectorySampleInfo> Deltas;
};

// What the UAF Mover step needs from the simulation it runs inside, whichever Mover backend that is
class IUAFMoverSimulationHost
{
public:
	virtual ~IUAFMoverSimulationHost() = default;

	// The runner state for this step, writable.
	virtual FMoverDataCollection& GetStepState() = 0;

	// The runner state from the previous step.
	virtual const FMoverDataCollection& GetPreviousStepState() const = 0;

	// Transform of the primary visual component relative to the updated component.
	virtual FTransform GetVisualRelativeTransform() const = 0;

	// Predicts NumSteps samples spaced SecondsPerStep apart from StartState. False when the simulation cannot predict.
	virtual bool PredictTrajectory(
		const FMoverTimeStep& TimeStep,
		const FMoverTickStartData& StartState,
		int32 NumSteps,
		float SecondsPerStep,
		FUAFMoverPredictedTrajectory& Out) = 0;

	// Returns null when no movement mode has the given name.
	virtual const UBaseMovementMode* FindMovementModeByName(FName ModeName) const = 0;

	virtual bool IsAuthority() const = 0;

	// True when the step state is carried in the frame's sync state by FUAFMoverSyncStateSyncExtension
	virtual bool UsesSyncStateStorage() const { return false; }
};

namespace UE::UAF::Mover
{
	using FHostFactory = TFunction<TSharedPtr<IUAFMoverSimulationHost>(UMoverSimulation&)>;

	// Registers a factory for the given simulation class. When a simulation has multiple registered base classes, the factory of the most derived one is used.
	MOVERANIMNEXT_API void RegisterHostFactory(const UClass* SimulationClass, FHostFactory Factory);
	MOVERANIMNEXT_API void UnregisterHostFactory(const UClass* SimulationClass);

	// Returns the host for this simulation, creating it on first use. Returns null when no factory matches the simulation class.
	// Callable from the game thread and the simulation thread.
	MOVERANIMNEXT_API TSharedPtr<IUAFMoverSimulationHost> FindOrCreateHost(UMoverSimulation& Simulation);
}
