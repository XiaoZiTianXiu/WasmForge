// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestTransitions.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoverTestTransitions)

FTransitionEvalResult UTestMovementModeTransition::Evaluate_Implementation(const FSimulationTickParams& Params) const
{
	++NumEvaluations;
	return bIsArmed ? FTransitionEvalResult(TargetModeName) : FTransitionEvalResult::NoTransition;
}

void UTestMovementModeTransition::Trigger_Implementation(const FSimulationTickParams& Params)
{
	++NumTriggers;
}
