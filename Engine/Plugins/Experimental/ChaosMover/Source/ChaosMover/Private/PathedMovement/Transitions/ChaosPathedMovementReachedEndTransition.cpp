// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/PathedMovement/Transitions/ChaosPathedMovementReachedEndTransition.h"

#include "ChaosMover/PathedMovement/ChaosPathedMovementTypes.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosPathedMovementReachedEndTransition)

UChaosPathedMovementReachedEndTransition::UChaosPathedMovementReachedEndTransition(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bSupportsAsync = true;

	TransitionToMode = DefaultModeNames::Falling;
}

FTransitionEvalResult UChaosPathedMovementReachedEndTransition::Evaluate_Implementation(const FSimulationTickParams& Params) const
{
	FTransitionEvalResult EvalResult;

	if (TransitionToMode.IsNone())
	{
		return EvalResult;
	}
	
	check(Simulation);

	bool IsInPathedMovementMode = (nullptr != Cast<IChaosPathedMovementModeInterface>(Simulation->GetCurrentMovementMode()));

	if (IsInPathedMovementMode)
	{
		const FChaosPathedMovementState* FoundPreSimMoveState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FChaosPathedMovementState>();
		if (FoundPreSimMoveState && FoundPreSimMoveState->bHasFinished)
		{
			EvalResult.NextMode = TransitionToMode;
		}
	}

	return EvalResult;
}

void UChaosPathedMovementReachedEndTransition::Trigger_Implementation(const FSimulationTickParams& Params)
{
}