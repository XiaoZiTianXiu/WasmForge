// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosMover/ChaosMovementMode.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"

#include "ChaosCharacterMovementMode.generated.h"

#define UE_API CHAOSMOVER_API

namespace Chaos
{
	class FCharacterGroundConstraintSettings;
}

UENUM(BlueprintType)
enum class ECharacterMoverFrictionOverrideMode : uint8
{
	DoNotOverride,
	AlwaysOverrideToZero,
	OverrideToZeroWhenMoving,
};

/**
 * Base class for non-composite character movement modes.
 *
 * Implements IChaosCharacterFloorInterface, IChaosCharacterOrientationInterface,
 * IChaosCharacterConstraintInterface, and IChaosMotionParametersInterface directly
 * on the mode. Simulation behaviors (floor sweep, constraint, velocity reconciliation)
 * trigger automatically via the behavior registry when this mode is active.
 */
UCLASS(MinimalAPI, Abstract, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosCharacterMovementMode
	: public UChaosMovementMode
	, public IChaosCharacterFloorInterface
	, public IChaosCharacterOrientationInterface
	, public IChaosCharacterConstraintInterface
	, public IChaosMotionParametersInterface
{
	GENERATED_BODY()

public:
	UE_API UChaosCharacterMovementMode(const FObjectInitializer& ObjectInitializer);

	UE_API virtual void OnRegistered(const FName ModeName, const FMoverSimContext& SimContext) override;

	UE_API virtual void ModifyContacts(const FMoverTimeStep& TimeStep, const UE::ChaosMover::FSimulationInputData& InputData, const UE::ChaosMover::FSimulationOutputData& OutputData, Chaos::FCollisionContactModifier& Modifier) const override;

	// IChaosCharacterFloorInterface
	virtual float GetExpectedFloorDistance() const override { return TargetHeight; }
	virtual float GetGroundQueryRadius() const override { return QueryRadius; }
	UE_API virtual float GetMaxWalkSlopeCosine() const override;

	// IChaosCharacterOrientationInterface
	virtual bool ShouldCharacterRemainUpright() const override { return bShouldCharacterRemainUpright; }
	virtual void SetShouldCharacterRemainUpright(bool bInValue) override { bShouldCharacterRemainUpright = bInValue; }

	// IChaosCharacterConstraintInterface
	virtual bool ShouldEnableConstraint() const override { return true; }
	UE_API virtual void UpdateConstraintSettings(Chaos::FCharacterGroundConstraintSettings& ConstraintSettings) const override;
	virtual float GetTargetHeight() const override { return TargetHeight; }

	// IChaosMotionParametersInterface
	UE_API virtual float GetMaxSpeed() const override;
	UE_API virtual void OverrideMaxSpeed(float Value) override;
	UE_API virtual void ClearMaxSpeedOverride() override;
	UE_API virtual float GetAcceleration() const override;
	UE_API virtual void OverrideAcceleration(float Value) override;
	UE_API virtual void ClearAccelerationOverride() override;

protected:
	UE_API void SetTargetHeightOverride(float InTargetHeight);
	UE_API void ClearTargetHeightOverride();

	UE_API void SetQueryRadiusOverride(float InQueryRadius);
	UE_API void ClearQueryRadiusOverride();

	TWeakObjectPtr<const class USharedChaosCharacterMovementSettings> SharedSettingsWeakPtr;

	// Maximum force the character can apply to reach the motion target
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "Newtons"))
	float RadialForceLimit = 1500.0f;

	// Maximum torque the character can apply to rotate in air about the vertical axis
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "NewtonMeters"))
	float TwistTorqueLimit = 1000.0f;

	// Maximum torque the character can apply to remain upright
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "NewtonMeters"))
	float SwingTorqueLimit = 3000.0f;

	// Controls whether the character capsule is forced to remain upright
	UPROPERTY(EditAnywhere, Category = "Constraint Settings")
	bool bShouldCharacterRemainUpright = true;

	/**
	 * Optional override for target height (the desired distance from the capsule center to the floor).
	 * If unset, the -Z offset of the owning character's skeletal mesh comp is used automatically.
	 */
	UPROPERTY(EditAnywhere, Category = "Constraint Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> TargetHeightOverride;

	// Radius used for ground queries
	UPROPERTY(EditAnywhere, Category = "Query Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm"))
	TOptional<float> QueryRadiusOverride;

	// Allows the mode to override friction on collision with other physics bodies.
	UPROPERTY(EditAnywhere, Category = "Collision Settings")
	ECharacterMoverFrictionOverrideMode FrictionOverrideMode = ECharacterMoverFrictionOverrideMode::OverrideToZeroWhenMoving;

private:
	float TargetHeight = 95.0f;
	float QueryRadius = 30.0f;

	TOptional<float> MaxSpeedOverride;
	TOptional<float> AccelerationOverride;
};

#undef UE_API
