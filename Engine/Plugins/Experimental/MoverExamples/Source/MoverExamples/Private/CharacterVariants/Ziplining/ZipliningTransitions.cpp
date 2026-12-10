// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CharacterVariants/Ziplining/ZipliningTransitions.h"
#include "CharacterVariants/AbilityInputs.h"
#include "CharacterVariants/Ziplining/ZiplineInterface.h"
#include "DefaultMovementSet/CharacterMoverComponent.h"
#include "MoveLibrary/MovementUtils.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetSystemLibrary.h"


// UZiplineStartTransition //////////////////////////////

UZiplineStartTransition::UZiplineStartTransition(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

FTransitionEvalResult UZiplineStartTransition::Evaluate_Implementation(const FSimulationTickParams& Params) const
{
	FTransitionEvalResult EvalResult = FTransitionEvalResult::NoTransition;

	UCharacterMoverComponent* MoverComp = Cast<UCharacterMoverComponent>(UMovementUtils::GetMovingComponentSet(Params.SimContext).MoverComponent.Get());

	const FMoverSyncState& SyncState = Params.StartState.SyncState;

	if (MoverComp && MoverComp->IsAirborne() && SyncState.MovementMode != ZipliningModeName)
	{
		if (const FMoverExampleAbilityInputs* AbilityInputs = Params.StartState.InputCmd.InputCollection.FindDataByType<FMoverExampleAbilityInputs>())
		{
			if (AbilityInputs->bWantsToStartZiplining)
			{
				TArray<AActor*> OverlappingActors;
				MoverComp->GetOwner()->GetOverlappingActors(OUT OverlappingActors);

				for (AActor* CandidateActor : OverlappingActors)
				{
					bool bIsZipline = UKismetSystemLibrary::DoesImplementInterface(CandidateActor, UZipline::StaticClass());

					if (bIsZipline)
					{
						EvalResult.NextMode = ZipliningModeName;
						break;
					}
				}
			}
		}
	}

	return EvalResult;
}



// UZiplineEndTransition //////////////////////////////

UZiplineEndTransition::UZiplineEndTransition(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}


FTransitionEvalResult UZiplineEndTransition::Evaluate_Implementation(const FSimulationTickParams& Params) const
{
	FTransitionEvalResult EvalResult = FTransitionEvalResult::NoTransition;

	if (const FCharacterDefaultInputs* DefaultInputs = Params.StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>())
	{
		if (DefaultInputs->bIsJumpJustPressed)
		{
			EvalResult.NextMode = AutoExitToMode;
		}
	}

	return EvalResult;
}

void UZiplineEndTransition::Trigger_Implementation(const FSimulationTickParams& Params)
{
	//TODO: create a small jump, using current directionality
}

