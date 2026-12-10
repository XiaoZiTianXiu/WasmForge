// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosMover/ChaosMovementModeTransition.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"

#include "ChaosCharacterLandingCheck.generated.h"

#define UE_API CHAOSMOVER_API


UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosCharacterLandingCheck : public UChaosMovementModeTransition
{
	GENERATED_BODY()

public:
	UE_API UChaosCharacterLandingCheck(const FObjectInitializer& ObjectInitializer);

	UE_API virtual FTransitionEvalResult Evaluate_Implementation(const FSimulationTickParams& Params) const override;
	UE_API virtual void Trigger_Implementation(const FSimulationTickParams& Params) override;

	/** Height at which we consider the character to be on the ground */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (Units = "cm"))
	float FloorDistanceTolerance = 0.5f;

	/**
	 * Controls how much of the landing impulse the character applies to the surface it lands on.
	 * 0 = no impulse applied (surface does not react to the character landing).
	 * 1 = full equal and opposite landing impulse applied based on the character's velocity
	 * relative to the surface at the moment of contact.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ClampMax = "1", UIMax = "1"))
	float FractionalLandingImpulse = 1.0f;

	/** Name of movement mode to transition to when landing on ground */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters)
	FName TransitionToGroundMode;

protected:
	/** Create the event data we will use for the landed event*/
	UE_API virtual TSharedPtr<FLandedEventData> AllocLandedEventData();
	
	/** Used to fill the landed event data before adding the Landed Event into the simulation */
	UE_API virtual void PopulateLandedEventData(const FSimulationTickParams& Params, const FFloorCheckResult& FloorResult, FLandedEventData& OutLandedEvent);
};

#undef UE_API
