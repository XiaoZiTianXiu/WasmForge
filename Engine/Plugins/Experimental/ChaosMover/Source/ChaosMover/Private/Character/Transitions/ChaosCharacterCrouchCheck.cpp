// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/Character/Transitions/ChaosCharacterCrouchCheck.h"

#include "Chaos/Capsule.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/ChaosMoverLog.h"
#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosMover/Character/ChaosCharacterInputs.h"
#include "ChaosMover/Character/Modifiers/ChaosInstancedStanceModifier.h"
#include "ChaosMover/Character/Modifiers/ChaosStanceModifier.h"
#include "ChaosMover/Utilities/ChaosMoverQueryUtils.h"
#include "Components/CapsuleComponent.h"
#include "MoverComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosCharacterCrouchCheck)

UChaosCharacterCrouchCheck::UChaosCharacterCrouchCheck(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bSupportsAsync = true;
	bAllowModeReentry = true;
	bFirstSubStepOnly = true;
}

void UChaosCharacterCrouchCheck::OnRegistered()
{
	Super::OnRegistered();

	if (const UPrimitiveComponent* PrimComp = Cast<UPrimitiveComponent>(GetMoverComponent()->GetUpdatedComponent()))
	{
		PrimComp->CalcBoundingCylinder(OriginalCapsuleRadius, OriginalCapsuleHalfHeight);
	}

	// Registration happens on the game thread, where the logic object can be created. It's kept across simulations: a
	// replacement simulation registers the same object, which any surviving sync state still points at.
	if (Simulation)
	{
		if (!StanceModifierLogic)
		{
			StanceModifierLogic = NewObject<UChaosStanceModifierLogic>(this);
		}

		if (!Simulation->IsModifierLogicClassRegistered(StanceModifierLogic->GetClass()))
		{
			Simulation->RegisterModifierLogicObject(StanceModifierLogic);
		}
	}
}

void UChaosCharacterCrouchCheck::OnUnregistered()
{
	Super::OnUnregistered();
}

bool UChaosCharacterCrouchCheck::CanCrouch(const FSimulationTickParams& Params) const
{
	return true;
}

bool UChaosCharacterCrouchCheck::CanUncrouch(const FSimulationTickParams& Params) const
{
	if (const FChaosMoverSimulationDefaultInputs* SimInputs = Simulation->GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>())
	{
		if (const FMoverDefaultSyncState* StartingSyncState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>())
		{
			UE::ChaosMover::Utils::FCapsuleOverlapTestParams OverlapTestParams{
				.ResponseParams = SimInputs->CollisionResponseParams,
				.QueryParams = SimInputs->CollisionQueryParams,
				.Location = StartingSyncState->GetLocation_WorldSpace(),
				.UpDir = SimInputs->UpDir,
				.World = SimInputs->World,
				.CapsuleHalfHeight = OriginalCapsuleHalfHeight,
				.CapsuleRadius = OriginalCapsuleRadius,
				.CollisionChannel = SimInputs->CollisionChannel
			};

			return !UE::ChaosMover::Utils::CapsuleOverlapTest_Internal(OverlapTestParams);
		}
	}

	return false;
}

void UChaosCharacterCrouchCheck::Crouch(const FSimulationTickParams& TickParams)
{
	UE_LOGF(LogChaosMover, Verbose, "Crouch Activated");

	float OriginalCapsuleGroundClearance = 10.0f;
	if (TStrongObjectPtr<const UBaseMovementMode> CurrentMode = Simulation->GetCurrentMovementMode().Pin())
	{
		if (const IChaosCharacterFloorInterface* CharacterMode = UE::ChaosMover::GetModeInterface<IChaosCharacterFloorInterface>(CurrentMode.Get()))
		{
			OriginalCapsuleGroundClearance = CharacterMode->GetExpectedFloorDistance() - OriginalCapsuleHalfHeight;
		}
	}

	TSharedPtr<FChaosStanceModifierData> StanceData = MakeShared<FChaosStanceModifierData>();
	StanceData->ModifiedCapsuleHalfHeight = CapsuleHalfHeight.IsSet() ? CapsuleHalfHeight.GetValue() : OriginalCapsuleHalfHeight;
	StanceData->ModifiedCapsuleRadius = CapsuleRadius.IsSet() ? CapsuleRadius.GetValue() : OriginalCapsuleRadius;
	StanceData->ModifiedCapsuleGroundClearance = CapsuleGroundClearance.IsSet() ? CapsuleGroundClearance.GetValue() : OriginalCapsuleGroundClearance;
	StanceData->DefaultCapsuleHalfHeight = OriginalCapsuleHalfHeight;
	StanceData->DefaultCapsuleRadius = OriginalCapsuleRadius;
	StanceData->DefaultCapsuleGroundClearance = OriginalCapsuleGroundClearance;
	StanceData->AccelerationOverride = Acceleration;
	StanceData->MaxSpeedOverride = MaxSpeed;
	StanceData->bCancelOnModeChange = bCancelOnModeChange;

	Simulation->QueueInstancedMovementModifier_Internal(FQueueInstancedMovementModifierParams(UChaosStanceModifierLogic::StaticClass(), StanceData));
}

void UChaosCharacterCrouchCheck::Uncrouch(const FSimulationTickParams& TickParams)
{
	UE_LOGF(LogChaosMover, Verbose, "Uncrouch Activated");

	check(Simulation);

	if (const FMovementModifierInstance* Modifier = TickParams.StartState.SyncState.InstancedMovementModifiers.FindActiveModifierByLogicClass(UChaosStanceModifierLogic::StaticClass()))
	{
		// A handle is local, so an activation that arrived in a correction may not have one; cancel it by its tag instead.
		if (Modifier->GetHandle().IsValid())
		{
			Simulation->CancelInstancedMovementModifier_Internal(Modifier->GetHandle());
		}
		else
		{
			Simulation->CancelInstancedMovementModifiersWithTag_Internal(Mover_IsCrouching, /*bRequireExactMatch*/ true);
		}
	}

	// Subclasses (e.g. the Fortnite sliding check) may still crouch with a struct-based FChaosStanceModifier or a type derived from it,
	// which this lookup matches, so their stance is released too.
	if (const FChaosStanceModifier* StructStanceModifier = Simulation->FindMovementModifierByType<FChaosStanceModifier>())
	{
		Simulation->CancelModifierFromHandle(StructStanceModifier->GetHandle());
	}
}

FTransitionEvalResult UChaosCharacterCrouchCheck::Evaluate_Implementation(const FSimulationTickParams& TickParams) const
{
	FTransitionEvalResult EvalResult;

	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "No Simulation set on UChaosCharacterCrouchCheck. Check you have a Chaos Backend");
		return EvalResult;
	}

	if (bTriggerCrouch || bTriggerUncrouch)
	{
		UE_LOGF(LogChaosMover, Warning, "Trying to crouch/uncrouch in the same substep");
		return EvalResult;
	}

	const FChaosMoverCrouchInputs* CrouchInputs = TickParams.StartState.InputCmd.InputCollection.FindDataByType<FChaosMoverCrouchInputs>();
	if (CrouchInputs)
	{
		if (Simulation->HasMovementMode(TickParams.StartState.SyncState.MovementMode))
		{
			bool bIsCrouching = Simulation->HasGameplayTag(Mover_IsCrouching, true);

			if (bIsCrouching && !CrouchInputs->bWantsToCrouch && CanUncrouch(TickParams))
			{
				bTriggerUncrouch = true;
				if (TransitionToUncrouchedMode.IsSet())
				{
					EvalResult.NextMode = TransitionToUncrouchedMode.GetValue();
				}
				else
				{
					EvalResult.NextMode = TickParams.StartState.SyncState.MovementMode;
				}
			}
			else if (!bIsCrouching && CrouchInputs->bWantsToCrouch && CanCrouch(TickParams))
			{
				bTriggerCrouch = true;
				if (TransitionToCrouchedMode.IsSet())
				{
					EvalResult.NextMode = TransitionToCrouchedMode.GetValue();
				}
				else
				{
					EvalResult.NextMode = TickParams.StartState.SyncState.MovementMode;
				}
			}
		}
	}

	return EvalResult;
}

void UChaosCharacterCrouchCheck::Trigger_Implementation(const FSimulationTickParams& TickParams)
{
	if (!Simulation)
	{
		UE_LOGF(LogChaosMover, Warning, "No Simulation set on UChaosCharacterCrouchCheck. Check you have a Chaos Backend");
		return;
	}

	if (bTriggerCrouch)
	{
		Crouch(TickParams);
	}
	else if (bTriggerUncrouch)
	{
		Uncrouch(TickParams);
	}

	bTriggerUncrouch = bTriggerCrouch = false;
}