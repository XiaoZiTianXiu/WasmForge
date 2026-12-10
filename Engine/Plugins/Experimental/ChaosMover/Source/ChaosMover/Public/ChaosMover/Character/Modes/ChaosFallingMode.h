// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Chaos/Character/CharacterGroundConstraintSettings.h"
#include "ChaosMover/ChaosCompositeMovementMode.h"
#include "ChaosMover/Character/Executors/ChaosCharacterAirExecutor.h"
#include "ChaosMover/Character/Settings/SharedChaosCharacterMovementSettings.h"
#include "ChaosMover/Character/Sources/ChaosCharacterAirSource.h"

#include "ChaosFallingMode.generated.h"

#define UE_API CHAOSMOVER_API

/**
 * Chaos character falling mode.
 *
 * Inherits from UChaosCompositeMovementMode. Move generation is delegated to
 * UChaosCharacterAirSource (MoveSource) and physics application to
 * UChaosCharacterAirExecutor (MoveExecutor).
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosFallingMode : public UChaosCompositeMovementMode
{
	GENERATED_BODY()

public:
	UE_API UChaosFallingMode(const FObjectInitializer& ObjectInitializer);
	UE_API virtual void OnRegistered(const FName ModeName, const FMoverSimContext& SimContext) override;

	// Returns the air source for this mode, or nullptr if MoveSource is not a UChaosCharacterAirSource.
	// Use this to access or modify air movement parameters (FallingDeceleration, TerminalVerticalSpeed, etc.).
	UChaosCharacterAirSource* GetAirSource() const { return Cast<UChaosCharacterAirSource>(MoveSource); }

	// Returns the air executor for this mode, or nullptr if MoveExecutor is not a UChaosCharacterAirExecutor.
	// Use this to access or modify executor properties (SwingTorqueLimit, bShouldCharacterRemainUpright, etc.).
	UChaosCharacterAirExecutor* GetAirExecutor() const { return Cast<UChaosCharacterAirExecutor>(MoveExecutor); }

	// Populate constraint force/torque limits. Delegates to the executor by default;
	// subclasses may override to supply different settings.
	UE_API virtual void UpdateConstraintSettings(Chaos::FCharacterGroundConstraintSettings& ConstraintSettings) const;

	// Set/clear the executor's target height override. Delegates to UChaosMoveExecutorBase::SetTargetHeightOverride.
	void SetTargetHeightOverride(float InTargetHeight) { if (MoveExecutor) { MoveExecutor->SetTargetHeightOverride(InTargetHeight); } }
	void ClearTargetHeightOverride()                   { if (MoveExecutor) { MoveExecutor->ClearTargetHeightOverride(); } }

	// Forwarding accessors for subclasses that previously accessed these directly on the mode.
	// They delegate to the paired executor or source via their respective interfaces.
	float GetMaxSpeed() const         { return GetAirSource() ? GetAirSource()->GetMaxSpeed()    : 0.0f; }
	float GetAcceleration() const     { return GetAirSource() ? GetAirSource()->GetAcceleration() : 0.0f; }
	UE_API float GetTargetHeight() const;
	UE_API float GetGroundQueryRadius() const;
	UE_API float GetMaxWalkSlopeCosine() const;
	UE_API bool  ShouldCharacterRemainUpright() const;

protected:
	TWeakObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsWeakPtr;

	// TODO: not yet implemented in ChaosMover. AsyncFallingMode and Mover's FallingMode both implement this -- wire it up in UChaosCharacterLandingCheck or UChaosCharacterAirSource.
	// UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite)
	// bool bCancelVerticalSpeedOnLanding;
};

#undef UE_API
