// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ChaosMover/ChaosMoveExecutorBase.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosKinematicWalkingExecutor.generated.h"

#define UE_API CHAOSMOVER_API

class USharedChaosCharacterMovementSettings;
struct FMoverDefaultSyncState;

/**
 * UChaosKinematicWalkingExecutor: movement executor that drives the controlled particle
 * kinematically, sweeps the capsule along the proposed velocity, resolves collisions,
 * then positions the particle via SetActuationTargetTransform (IChaosKinematicActuationInterface)
 * 
 * Use this instead of UChaosCharacterWalkingExecutor when kinematic movement on ground is required.
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, Experimental, EditInlineNew, DefaultToInstanced)
class UChaosKinematicWalkingExecutor
	: public UChaosMoveExecutorBase
	, public IChaosCharacterFloorInterface
	, public IChaosCharacterOrientationInterface
	, public IChaosKinematicActuationInterface
{
	GENERATED_BODY()

public:
	/**
	 * Optional override for target height (desired distance from capsule center to floor).
	 * If unset, derived automatically from the owning character's skeletal mesh Z offset.
	 */
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> TargetHeightOverride;

	// Optional override for the ground query radius. If unset, derived from capsule radius.
	UPROPERTY(EditAnywhere, Category = "Query Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> QueryRadiusOverride;

	// UChaosMoveExecutorBase overrides
	UE_API virtual void OnModeRegistered(const FName ModeName) override;
	UE_API virtual void OnModeUnregistered() override;
	UE_API virtual void ExecuteMove_Async(const FSimulationTickParams& Params, FMoverTickEndData& OutputState) override;

	// IChaosCharacterFloorInterface
	virtual float GetExpectedFloorDistance() const override { return TargetHeight; }
	virtual float GetGroundQueryRadius() const override { return QueryRadius; }
	UE_API virtual float GetMaxWalkSlopeCosine() const override;

	// IChaosCharacterOrientationInterface
	virtual bool ShouldCharacterRemainUpright() const override { return true; }
	virtual void SetShouldCharacterRemainUpright(bool) override {} // kinematic executors are always upright

private:
	// Resolved on the game thread in OnModeRegistered
	float TargetHeight = 95.0f;
	float QueryRadius = 30.0f;
	TWeakObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsWeakPtr;
};

#undef UE_API
