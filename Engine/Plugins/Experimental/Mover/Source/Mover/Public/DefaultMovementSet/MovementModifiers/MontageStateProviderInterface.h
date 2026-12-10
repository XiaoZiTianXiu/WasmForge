// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"
#include "UObject/Interface.h"
#include "MontageStateProviderInterface.generated.h"

#define UE_API MOVER_API

class UMoverSimulation;
struct FMoverAnimMontageState;
struct FMoverSimDrivenMontageEntry;
struct FMoverTimeStep;
struct FMovementModifierInstanceGroup;
struct FMovementModifierInstancedData;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UMontageStateProvider : public UInterface
{
	GENERATED_BODY()
};

/**
 * Optional interface for instanced movement modifier logic (UMovementModifierLogic) whose activations play a montage. Counterpart of the
 * FLayeredMove_MontageStateProvider layered move base: simulated proxies replay the montage state it reports, and simulations that drive
 * montages from the simulation (e.g. ChaosMover) collect its montage output.
 *
 * Like the tag functions, these are answered for the activation passed in, outside its execution scope: don't call AccessExecutionData.
 * They can be called on the game thread against replicated state, so they must be a pure function of InstanceData.
 */
class IMontageStateProvider
{
	GENERATED_BODY()

public:
	/**
	 * The montage state of the activation described by InstanceData.
	 * @return false if the activation has no montage state.
	 */
	virtual bool GetMontageState(const FMovementModifierInstancedData& InstanceData, FMoverAnimMontageState& OutMontageState) const = 0;

	/**
	 * Appends one entry per montage the activation drives from the simulation, so the game thread can follow the simulation-authoritative
	 * montage state. TimeStep is the substep that produced the state. By default the activation drives none.
	 */
	virtual void AppendMontageOutputEntry(const FMovementModifierInstancedData& InstanceData, const FMoverTimeStep& TimeStep, TArray<FMoverSimDrivenMontageEntry>& OutEntries) const {}
};

namespace UE::Mover
{
	/**
	 * Calls Func for each active modifier in Modifiers whose logic implements IMontageStateProvider. An activation without bound logic
	 * (replicated state that hasn't been bound yet) uses the logic registered with Simulation for its class, when Simulation is given.
	 */
	UE_API void ForEachMontageStateProvider(const FMovementModifierInstanceGroup& Modifiers, const UMoverSimulation* Simulation,
		TFunctionRef<void(const IMontageStateProvider& Provider, const FMovementModifierInstancedData& InstanceData)> Func);

	/**
	 * Finds the montage state of the first active modifier in Modifiers that reports one. Logic is found as in ForEachMontageStateProvider.
	 * @return false if no active modifier reports a montage state.
	 */
	UE_API bool FindModifierMontageState(const FMovementModifierInstanceGroup& Modifiers, const UMoverSimulation* Simulation, FMoverAnimMontageState& OutMontageState);
}

#undef UE_API
