// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ChaosMover/ChaosMoverSourceBase.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "ChaosCharacterAirSource.generated.h"

#define UE_API CHAOSMOVER_API

class USharedChaosCharacterMovementSettings;
struct FProposedMove;

/**
 * UChaosCharacterAirSource: a UChaosMoverSourceBase that produces an in-air
 * FProposedMove, including in-air control
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosCharacterAirSource
	: public UChaosMoverSourceBase
	, public IChaosMotionParametersInterface
{
	GENERATED_BODY()

public:
	/**
	 * When falling, amount of movement control available to the actor.
	 * 0 = no control, 1 = full control
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0", ClampMax = "1.0"))
	float AirControlPercentage = 0.4f;

	/**
	 * Deceleration to apply to air movement when falling slower than terminal velocity.
	 * Note: This is NOT applied to vertical velocity, only movement plane velocity
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0", ForceUnits = "cm/s^2"))
	float FallingDeceleration = 200.0f;

	/**
	 * Friction to apply to air movement.
	 * Lateral velocity is scaled each tick by a factor (1-Friction * TimeStep) so friction
	 * values greater than 1/TimeStep will result in all lateral velocity being removed.
	 * Note: This is NOT applied to vertical velocity, only movement plane velocity
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0"))
	float FallingLateralFriction = 0.0f;

	/**
	 * Friction to apply to rotational air movement.
	 * Angular velocity is scaled each tick by a factor (1-Friction * TimeStep) so friction
	 * values greater than 1/TimeStep will result in all angular velocity being removed.
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0"))
	float FallingAngularFriction = 30.0f;

	/**
	 * Deceleration to apply to air movement when falling faster than terminal velocity.
	 * Note: This is NOT applied to vertical velocity, only movement plane velocity
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0", ForceUnits = "cm/s^2"))
	float OverTerminalSpeedFallingDeceleration = 800.0f;

	/**
	 * If the actor's movement plane velocity is greater than this speed falling will start
	 * applying OverTerminalSpeedFallingDeceleration instead of FallingDeceleration.
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0", ForceUnits = "cm/s"))
	float TerminalMovementPlaneSpeed = 1500.0f;

	/** When exceeding maximum vertical speed, should it be enforced via a hard clamp? If false, VerticalFallingDeceleration will be used for a smoother transition to the terminal speed limit. */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite)
	bool bShouldClampTerminalVerticalSpeed = true;

	/** Deceleration to apply to vertical velocity when it's greater than TerminalVerticalSpeed. Only used if bShouldClampTerminalVerticalSpeed is false. */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "!bShouldClampTerminalVerticalSpeed", ClampMin = "0", ForceUnits = "cm/s^2"))
	float VerticalFallingDeceleration = 4000.0f;

	/**
	 * If the actor's vertical velocity is greater than this speed VerticalFallingDeceleration will be applied to vertical velocity
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0", ForceUnits = "cm/s"))
	float TerminalVerticalSpeed = 2000.0f;

	/**
	 * If true and input requests a velocity, whether to always clamp that velocity to max speed, regardless of input's bForceMaxSpeed flag
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite)
	bool bAlwaysClampRequestedVelocityToMaxSpeed = false;

	/**
	 * Whether the character can apply angular velocity to respond to stick input
	 */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite)
	bool bShouldApplyAngularVelocityToTarget = true;

	/** When true, gravity integration is skipped in GenerateMove_Async. */
	UPROPERTY(Category = Mover, EditAnywhere, BlueprintReadWrite)
	bool bIgnoreGravity = false;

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
	virtual float GetFallingDeceleration() const override             { return FallingDeceleration; }
	virtual void  SetFallingDeceleration(float Value) override        { FallingDeceleration = Value; }
	virtual float GetTerminalVerticalSpeed() const override           { return TerminalVerticalSpeed; }
	virtual void  SetTerminalVerticalSpeed(float Value) override      { TerminalVerticalSpeed = Value; }
	virtual float GetAirControlPercentage() const override            { return AirControlPercentage; }
	virtual void  SetAirControlPercentage(float Value) override       { AirControlPercentage = Value; }
	virtual bool  ShouldClampTerminalVerticalSpeed() const override   { return bShouldClampTerminalVerticalSpeed; }
	virtual void  SetShouldClampTerminalVerticalSpeed(bool Value) override { bShouldClampTerminalVerticalSpeed = Value; }

private:
	TWeakObjectPtr<const USharedChaosCharacterMovementSettings> SharedSettingsWeakPtr;

	TOptional<float> MaxSpeedOverride;
	TOptional<float> AccelerationOverride;
};

#undef UE_API
