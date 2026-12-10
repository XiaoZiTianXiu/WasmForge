// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementModeTransition.h"
#include "MoverTestTransitions.generated.h"

/**
 * Test transition that requests TargetModeName while armed, and counts how often it's evaluated and triggered
 */
UCLASS(MinimalAPI)
class UTestMovementModeTransition : public UBaseMovementModeTransition
{
	GENERATED_BODY()

public:
	virtual FTransitionEvalResult Evaluate_Implementation(const FSimulationTickParams& Params) const override;
	virtual void Trigger_Implementation(const FSimulationTickParams& Params) override;

	/** Mode this transition requests while armed */
	FName TargetModeName = NAME_None;

	/** Whether Evaluate requests TargetModeName. Tests set this between ticks. */
	bool bIsArmed = false;

	/** Number of Evaluate calls. Mutable because Evaluate is const. */
	mutable int32 NumEvaluations = 0;

	/** Number of Trigger calls */
	int32 NumTriggers = 0;
};
