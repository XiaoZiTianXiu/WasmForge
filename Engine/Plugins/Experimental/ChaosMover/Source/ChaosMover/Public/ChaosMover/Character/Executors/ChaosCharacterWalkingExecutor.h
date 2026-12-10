// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ChaosMover/ChaosMoveExecutorBase.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosCharacterWalkingExecutor.generated.h"

#define UE_API CHAOSMOVER_API

class USharedChaosCharacterMovementSettings;

/**
 * UChaosCharacterWalkingExecutor: a concrete UChaosMoveExecutorBase that applies
 * walking physics to the Chaos character ground constraint simulation.
 *
 * Implements IChaosCharacterFloorInterface (terrain queries, constraint configuration,
 * and character body behavior). When used inside
 * a UChaosCompositeMovementMode, CollectSimulationInterfaces automatically exposes those
 * interfaces to the simulation.
 *
 * Move generation is left to the paired UChaosMoverSourceBase: use
 * UChaosCharacterWalkingSource or a custom subclass to drive the proposed velocity.
 *
 * OnModeRegistered resolves TargetHeight and QueryRadius from the owning character
 * and locates the shared movement settings: all on the game thread before simulation
 * begins.
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosCharacterWalkingExecutor
	: public UChaosMoveExecutorBase
	, public IChaosCharacterFloorInterface
	, public IChaosCharacterOrientationInterface
	, public IChaosCharacterConstraintInterface
{
	GENERATED_BODY()

public:
	// Maximum force the character can apply to reach the motion target
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "Newtons"))
	float RadialForceLimit = 2000.0f;

	// Maximum torque the character can apply to rotate in air about the vertical axis
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "NewtonMeters"))
	float TwistTorqueLimit = 1500.0f;

	// Maximum torque the character can apply to remain upright
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "NewtonMeters"))
	float SwingTorqueLimit = 3000.0f;

	// Damping factor to control the softness of the interaction between the character and the ground.
	// Set to 0 for no damping and 1 for maximum damping.
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ClampMax = "1", UIMax = "1"))
	float GroundDamping = 0.0f;

	// Maximum force the character can apply to hold in place while standing on an unwalkable incline
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "Newtons"))
	float FrictionForceLimit = 100.0f;

	// Scaling applied to the radial force limit to raise the limit to always allow the character to
	// reach the motion target. 1 = scale as needed, 0 = no scaling.
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ClampMax = "1", UIMax = "1"))
	float FractionalRadialForceLimitScaling = 1.0f;

	// Controls the reaction force applied to the ground in the ground plane when the character is moving.
	// 1 = full reaction force, 0 = normal force only.
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ClampMax = "1", UIMax = "1"))
	float FractionalGroundReaction = 1.0f;

	// Controls whether the character capsule is forced to remain upright
	UPROPERTY(EditAnywhere, Category = "Constraint Settings")
	bool bShouldCharacterRemainUpright = true;

	/**
	 * Optional override for target height (desired distance from capsule center to floor).
	 * If unset, derived automatically from the owning character's skeletal mesh Z offset.
	 */
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> TargetHeightOverride;

	// Optional override for the ground query radius. If unset, derived from capsule radius.
	UPROPERTY(EditAnywhere, Category = "Query Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> QueryRadiusOverride;

	// Controls how much downward velocity is applied to keep the character rooted to the ground
	// when within MaxStepHeight of the surface.
	UPROPERTY(EditAnywhere, Category = "Movement Settings", meta = (ClampMin = "0", UIMin = "0", ClampMax = "1", UIMax = "1"))
	float FractionalDownwardVelocityToTarget = 1.0f;

	// Whether the character can apply angular velocity in response to stick input
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement Settings")
	bool bShouldApplyAngularVelocityToTarget = true;

	// UChaosMoveExecutorBase overrides
	UE_API virtual void OnModeRegistered(const FName ModeName) override;
	UE_API virtual void OnModeUnregistered() override;
	UE_API virtual void ExecuteMove_Async(const FSimulationTickParams& Params, FMoverTickEndData& OutputState) override;
	UE_API virtual void SetTargetHeightOverride(float InTargetHeight) override;
	UE_API virtual void ClearTargetHeightOverride() override;

	// IChaosCharacterFloorInterface
	virtual float GetTargetHeight() const override { return TargetHeight; }           // IChaosCharacterConstraintInterface
	virtual float GetExpectedFloorDistance() const override { return TargetHeight; } // IChaosCharacterFloorInterface
	virtual float GetGroundQueryRadius() const override { return QueryRadius; }
	UE_API virtual float GetMaxWalkSlopeCosine() const override;
	virtual bool ShouldCharacterRemainUpright() const override { return bShouldCharacterRemainUpright; }
	virtual void SetShouldCharacterRemainUpright(bool bInValue) override { bShouldCharacterRemainUpright = bInValue; }
	virtual bool ShouldEnableConstraint() const override { return true; }
	UE_API virtual void UpdateConstraintSettings(Chaos::FCharacterGroundConstraintSettings& ConstraintSettings) const override;
	virtual float GetGroundDamping() const override { return GroundDamping; }

private:
	// Resolved on the game thread in OnModeRegistered
	float TargetHeight = 95.0f;
	float QueryRadius = 30.0f;
	TWeakObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsWeakPtr;
};

#undef UE_API
