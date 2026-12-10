// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementModeTransition.h"
#include "CharacterVariants/Ziplining/ZipliningMode.h"
#include "ZipliningTransitions.generated.h"

/**
 * Transition that handles starting ziplining based on input. Character must be airborne to catch the
 * zipline, regardless of input.
 */
UCLASS(Blueprintable, BlueprintType)
class UZiplineStartTransition : public UBaseMovementModeTransition
{
	GENERATED_UCLASS_BODY()

public:
	virtual FTransitionEvalResult Evaluate_Implementation(const FSimulationTickParams& Params) const override;

	UPROPERTY(EditAnywhere, Category = "Ziplining")
	FName ZipliningModeName = ExtendedModeNames::Ziplining;
};

/**
 * Transition that handles exiting ziplining based on input
 */
UCLASS(Blueprintable, BlueprintType)
class UZiplineEndTransition : public UBaseMovementModeTransition
{
	GENERATED_UCLASS_BODY()

public:
	virtual FTransitionEvalResult Evaluate_Implementation(const FSimulationTickParams& Params) const override;
	virtual void Trigger_Implementation(const FSimulationTickParams& Params) override;

	// Mode to enter when exiting the zipline
	UPROPERTY(EditAnywhere, Category = "Ziplining")
	FName AutoExitToMode = DefaultModeNames::Falling;
};
