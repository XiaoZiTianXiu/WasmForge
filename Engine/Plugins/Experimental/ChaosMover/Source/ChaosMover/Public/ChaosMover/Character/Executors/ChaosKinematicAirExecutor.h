// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ChaosMover/ChaosMoveExecutorBase.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosKinematicAirExecutor.generated.h"

#define UE_API CHAOSMOVER_API

class USharedChaosCharacterMovementSettings;
struct FMoverDefaultSyncState;

/**
 * UChaosKinematicAirExecutor: kinematic-particle air executor for the Chaos character.
 *
 * Drives the controlled particle kinematically: sweeps the capsule along
 * the proposed velocity, resolves collisions, then positions the particle via
 * SetActuationTargetTransform (IChaosKinematicActuationInterface)
 * 
 * Use this instead of UChaosCharacterAirExecutor when kinematic movement is required.
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, Experimental, EditInlineNew, DefaultToInstanced)
class UChaosKinematicAirExecutor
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
	UPROPERTY(EditAnywhere, Category = "Query Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> TargetHeightOverride;

	// Optional override for the ground query radius. If unset, derived from capsule radius.
	UPROPERTY(EditAnywhere, Category = "Query Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> QueryRadiusOverride;

	// Fraction of the capsule collision radius used for the floor detection sweep while airborne.
	// 0 = pure raycast (conservative, prevents ledge sticking). 1 = full capsule radius.
	UPROPERTY(EditAnywhere, Category = "Query Settings", meta = (ClampMin = "0", UIMin = "0", UIMax = "1"))
	float FloorQueryRadiusFraction = 0.0f;

	// Constant offset (cm) added to FloorQueryRadiusFraction * CapsuleRadius. May be negative.
	UPROPERTY(EditAnywhere, Category = "Query Settings", meta = (ForceUnits = "cm"))
	float FloorQueryRadiusOffset = 0.0f;

	// UChaosMoveExecutorBase overrides
	UE_API virtual void OnModeRegistered(const FName ModeName) override;
	UE_API virtual void OnModeUnregistered() override;
	UE_API virtual void ExecuteMove_Async(const FSimulationTickParams& Params, FMoverTickEndData& OutputState) override;

	// IChaosCharacterFloorInterface
	virtual float GetExpectedFloorDistance() const override { return TargetHeight; }
	virtual float GetGroundQueryRadius() const override { return QueryRadius; }
	virtual float GetFloorQueryRadius() const override { return FloorQueryRadius; }
	UE_API virtual float GetMaxWalkSlopeCosine() const override;

	// IChaosCharacterOrientationInterface
	virtual bool ShouldCharacterRemainUpright() const override { return true; }
	virtual void SetShouldCharacterRemainUpright(bool) override {} // kinematic executors are always upright

private:
	// Resolved on the game thread in OnModeRegistered
	float TargetHeight = 95.0f;
	float QueryRadius = 30.0f;
	float FloorQueryRadius = 0.0f;
	TWeakObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsWeakPtr;
};

#undef UE_API
