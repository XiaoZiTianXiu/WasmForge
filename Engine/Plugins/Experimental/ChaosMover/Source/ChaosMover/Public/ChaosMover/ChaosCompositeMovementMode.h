// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ChaosMover/ChaosMovementMode.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/ChaosMoverSourceBase.h"
#include "ChaosMover/ChaosMoveExecutorBase.h"
#include "ChaosCompositeMovementMode.generated.h"

#define UE_API CHAOSMOVER_API

/**
 * UChaosCompositeMovementMode: a ChaosMover movement mode that composes a
 * UChaosMoverSourceBase (what velocity to produce) with a UChaosMoveExecutorBase
 * (how to apply it to the physics simulation). This separates move generation from
 * physics application so that both can be configured and swapped independently.
 *
 * When MoveSource::IsFinished() returns true, the mode automatically transitions to
 * NextModeName (if set).
 *
 * Interfaces implemented by executors or move sources can be found by calling GetModeInterface<>
 * on a mode, in place of casting
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosCompositeMovementMode : public UChaosMovementMode
{
	GENERATED_BODY()

public:
	UE_API UChaosCompositeMovementMode(const FObjectInitializer& ObjectInitializer);

	/** The source that produces a FProposedMove each tick. */
	UPROPERTY(EditAnywhere, Instanced, Category = Mover)
	TObjectPtr<UChaosMoverSourceBase> MoveSource;

	/** Applies the proposed move to the Chaos physics simulation state each tick. */
	UPROPERTY(EditAnywhere, Instanced, Category = Mover)
	TObjectPtr<UChaosMoveExecutorBase> MoveExecutor;

	/** Mode to transition to when MoveSource::IsFinished() returns true. NAME_None = no auto-transition. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	FName NextModeName;

	UE_API virtual void OnRegistered(const FName ModeName, const FMoverSimContext& SimContext) override;
	UE_API virtual void OnUnregistered(const FMoverSimContext& SimContext) override;

	UE_API virtual void Activate(const FMoverEventContext& Context, FName PrevModeName, const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, FMoverSyncState* OutSyncState, FMoverAuxStateContext* OutAuxState) override;
	UE_API virtual void Deactivate(const FMoverEventContext& Context, FName InNextModeName, const FMoverSimContext& SimContext) override;

	UE_API virtual void GenerateMove_Implementation(const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const override;
	UE_API virtual void SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState) override;

	UE_API virtual void CollectSimulationInterfaces(FChaosMoverSimulationInterfaceCache& OutCache) override;

private:
	// Set when MoveSource->OnEnd_Async has been called, cleared on Activate.
	// Prevents OnEnd_Async from being called more than once per activation when
	// IsFinished() returns true but no mode transition is configured.
	bool bMoveSourceEnded = false;
};

#undef UE_API

namespace UE::ChaosMover
{
	/**
	 * Returns interface T from a movement mode. Search order: mode itself, then executor,
	 * then source. Returns the first match and stops -- if both executor and source implement
	 * T, the executor's implementation is returned and the source's is not reachable via this
	 * function. To reach the source's interface directly, cast UChaosCompositeMovementMode::MoveSource.
	 * Returns nullptr if none of the three objects implement T.
	 */
	template <typename T>
	T* GetModeInterface(UBaseMovementMode* Mode)
	{
		if (!Mode)
		{
			return nullptr;
		}
		if (T* Direct = Cast<T>(Mode))
		{
			return Direct;
		}
		if (UChaosCompositeMovementMode* Composite = Cast<UChaosCompositeMovementMode>(Mode))
		{
			if (T* FromExecutor = Cast<T>(Composite->MoveExecutor))
			{
				return FromExecutor;
			}
			return Cast<T>(Composite->MoveSource);
		}
		return nullptr;
	}

	template <typename T>
	const T* GetModeInterface(const UBaseMovementMode* Mode)
	{
		if (!Mode)
		{
			return nullptr;
		}
		if (const T* Direct = Cast<const T>(Mode))
		{
			return Direct;
		}
		if (const UChaosCompositeMovementMode* Composite = Cast<const UChaosCompositeMovementMode>(Mode))
		{
			if (const T* FromExecutor = Cast<const T>(Composite->MoveExecutor))
			{
				return FromExecutor;
			}
			return Cast<const T>(Composite->MoveSource);
		}
		return nullptr;
	}
} // namespace UE::ChaosMover
