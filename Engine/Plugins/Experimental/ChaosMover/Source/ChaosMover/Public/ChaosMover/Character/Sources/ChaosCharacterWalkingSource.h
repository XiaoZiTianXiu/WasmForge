// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ChaosMover/ChaosMoverSourceBase.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosCharacterWalkingSource.generated.h"

#define UE_API CHAOSMOVER_API

class USharedChaosCharacterMovementSettings;

/**
 * Move source for a character walking on ground (or running, crouching, etc.)
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosCharacterWalkingSource
	: public UChaosMoverSourceBase
	, public IChaosMotionParametersInterface
{
	GENERATED_BODY()

public:
	/**
	 * If true, walking movement always maintains horizontal velocity when moving up ramps,
	 * which causes movement up ramps to be faster parallel to the ramp surface.
	 * If false, walking movement maintains velocity magnitude parallel to the ramp surface.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement Settings")
	bool bMaintainHorizontalGroundVelocity = false;

	// UChaosMoverSourceBase overrides
	UE_API virtual void OnModeRegistered(const FName ModeName) override;
	UE_API virtual void OnModeUnregistered() override;
	UE_API virtual void GenerateMove_Async(
		const FMoverTickStartData& StartState,
		const FMoverTimeStep& TimeStep,
		UMoverBlackboard* SimBlackboard,
		FProposedMove& OutProposedMove) override;

	// IChaosMotionParametersInterface
	UE_API virtual float GetMaxSpeed() const override;
	UE_API virtual void OverrideMaxSpeed(float Value) override;
	UE_API virtual void ClearMaxSpeedOverride() override;
	UE_API virtual float GetAcceleration() const override;
	UE_API virtual void OverrideAcceleration(float Value) override;
	UE_API virtual void ClearAccelerationOverride() override;

private:
	// Resolved on the game thread in OnModeRegistered
	TWeakObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsWeakPtr;

	TOptional<float> MaxSpeedOverride;
	TOptional<float> AccelerationOverride;
};

#undef UE_API
