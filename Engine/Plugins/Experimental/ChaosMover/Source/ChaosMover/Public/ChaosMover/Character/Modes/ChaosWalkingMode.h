// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Chaos/Character/CharacterGroundConstraintSettings.h"
#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/Character/Executors/ChaosCharacterWalkingExecutor.h"
#include "ChaosMover/Character/Sources/ChaosCharacterWalkingSource.h"

#include "ChaosWalkingMode.generated.h"

#define UE_API CHAOSMOVER_API

/**
 * Chaos character walking mode.
 *
 * Inherits from UChaosCompositeMovementMode, pairing:
 * - UChaosCharacterWalkingExecutor (MoveExecutor): applies walking physics, owns
 *   constraint settings (RadialForceLimit, GroundDamping, etc.).
 * - UChaosCharacterWalkingSource (MoveSource): drives the proposed move each tick,
 *   owns motion parameters (MaxSpeed, Acceleration) and bMaintainHorizontalGroundVelocity.
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosWalkingMode : public UChaosCompositeMovementMode
{
	GENERATED_BODY()

public:
	UE_API UChaosWalkingMode(const FObjectInitializer& ObjectInitializer);

	UE_API virtual void OnRegistered(const FName ModeName, const FMoverSimContext& SimContext) override;

	UE_API virtual void ModifyContacts(const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationInputData& InputData, const UE::ChaosMover::FSimulationOutputData& OutputData, Chaos::FCollisionContactModifier& Modifier) const override;

	// Returns the walking executor for this mode, or nullptr if MoveExecutor is not a UChaosCharacterWalkingExecutor.
	UChaosCharacterWalkingExecutor* GetWalkingExecutor() const { return Cast<UChaosCharacterWalkingExecutor>(MoveExecutor); }

	// Returns the walking source for this mode, or nullptr if MoveSource is not a UChaosCharacterWalkingSource.
	UChaosCharacterWalkingSource* GetWalkingSource() const { return Cast<UChaosCharacterWalkingSource>(MoveSource); }

	// Populate constraint force/torque limits. Delegates to the executor by default;
	// subclasses may override to supply different settings.
	UE_API virtual void UpdateConstraintSettings(Chaos::FCharacterGroundConstraintSettings& ConstraintSettings) const;

	// Set/clear the executor's target height override.
	void SetTargetHeightOverride(float InTargetHeight) { if (MoveExecutor) { MoveExecutor->SetTargetHeightOverride(InTargetHeight); } }
	void ClearTargetHeightOverride()                   { if (MoveExecutor) { MoveExecutor->ClearTargetHeightOverride(); } }

	// Motion parameter forwarding -- delegate to the source's IChaosMotionParametersInterface.
	UE_API float GetMaxSpeed() const;
	UE_API void OverrideMaxSpeed(float Value);
	UE_API void ClearMaxSpeedOverride();

	// Floor interface forwarding -- delegate to the executor's IChaosCharacterFloorInterface.
	UE_API float GetMaxWalkSlopeCosine() const;

protected:
	// Shared character movement settings, resolved on the game thread in OnRegistered.
	// Used by ModifyContacts (MaxStepHeight).
	TWeakObjectPtr<const class USharedChaosCharacterMovementSettings> SharedSettingsWeakPtr;
};

#undef UE_API
