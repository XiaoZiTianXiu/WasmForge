// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementMode.h"
#include "MoveForwardMode.generated.h"

/**
 * Test movement mode that moves the actor along its local forward-facing axis
 */
UCLASS(MinimalAPI, BlueprintType)
class UMoveForwardMode : public UBaseMovementMode
{
	GENERATED_BODY()

public:
	/** Forward speed, in units per second */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MoverTest", meta = (ForceUnits = "cm/s"))
	float Speed = 100.0f;

	// ── UBaseMovementMode overrides ────────────────────────
	virtual void GenerateMove_Implementation(const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const override;
	virtual void SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState) override;
};

/**
 * Test movement mode that keeps the velocity the actor starts each substep with, so changes made to it before the mode's move (e.g.
 * by instant movement effects) persist and can be observed. Moves like UMoveForwardMode.
 */
UCLASS(MinimalAPI, BlueprintType)
class UCoastMode : public UMoveForwardMode
{
	GENERATED_BODY()

public:
	virtual void GenerateMove_Implementation(const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const override;
};
