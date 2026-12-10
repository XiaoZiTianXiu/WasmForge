// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementMode.h"
#include "TurnClockwiseMode.generated.h"

/**
 * Test movement mode that turns the actor clockwise about its up axis.
 */
UCLASS(MinimalAPI, BlueprintType)
class UTurnClockwiseMode : public UBaseMovementMode
{
	GENERATED_BODY()

public:
	/** Turn rate, in degrees per second about the up-axis */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MoverTest", meta = (ForceUnits = "deg/s"))
	float TurnRate = 180.0f;

	// ── UBaseMovementMode overrides ────────────────────────
	virtual void GenerateMove_Implementation(const FMoverSimContext& SimContext, const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const override;
	virtual void SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState) override;
};
