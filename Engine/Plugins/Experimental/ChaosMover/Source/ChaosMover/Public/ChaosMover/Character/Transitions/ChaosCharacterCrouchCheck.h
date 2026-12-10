// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosMover/ChaosMovementModeTransition.h"

#include "ChaosCharacterCrouchCheck.generated.h"


UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosCharacterCrouchCheck : public UChaosMovementModeTransition
{
	GENERATED_BODY()

public:
	CHAOSMOVER_API UChaosCharacterCrouchCheck(const FObjectInitializer& ObjectInitializer);

	CHAOSMOVER_API virtual void OnRegistered() override;
	CHAOSMOVER_API virtual void OnUnregistered() override;

	CHAOSMOVER_API virtual FTransitionEvalResult Evaluate_Implementation(const FSimulationTickParams& Params) const override;
	CHAOSMOVER_API virtual void Trigger_Implementation(const FSimulationTickParams& Params) override;

	/** Whether to cancel the modifier when the movement mode changes */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters)
	bool bCancelOnModeChange = false;

	/** Height of the modified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> CapsuleHalfHeight;

	/** Radius of the modified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> CapsuleRadius;

	/** Ground clearance of the modified capsule */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> CapsuleGroundClearance;

	/** Override Max Speed */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s"))
	TOptional<float> MaxSpeed;

	/** Override Acceleration */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters, meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s^2"))
	TOptional<float> Acceleration;

	/** Name of movement mode to transition to when crouched */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters)
	TOptional<FName> TransitionToCrouchedMode;

	/** Name of movement mode to transition to when uncrouched */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Parameters)
	TOptional<FName> TransitionToUncrouchedMode;

protected:
	CHAOSMOVER_API virtual bool CanCrouch(const FSimulationTickParams& Params) const;
	CHAOSMOVER_API virtual bool CanUncrouch(const FSimulationTickParams& Params) const;

	CHAOSMOVER_API virtual void Crouch(const FSimulationTickParams& Params);
	CHAOSMOVER_API virtual void Uncrouch(const FSimulationTickParams& Params);

	float OriginalCapsuleHalfHeight = 0.0f;
	float OriginalCapsuleRadius = 0.0f;

	/** Logic for the stance modifier this transition crouches with, registered with the simulation when the transition is registered. */
	UPROPERTY(Transient)
	TObjectPtr<class UChaosStanceModifierLogic> StanceModifierLogic;

	mutable bool bTriggerCrouch = false;
	mutable bool bTriggerUncrouch = false;
};