// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ChaosMover/Character/Sources/ChaosCharacterSimpleWalkingSource.h"
#include "ChaosCharacterSmoothWalkingSource.generated.h"

#define UE_API CHAOSMOVER_API

/**
 * UChaosCharacterSmoothWalkingSource: move source for walking with spring-damper velocity
 * and facing smoothing.
 *
 * Derives from UChaosCharacterSimpleWalkingSource and overrides ApplyWalkMove to replace
 * the snap-to-velocity default with CriticalSpringDamper integration.
 *
 * PersistentState: Spring state (FChaosSmoothWalkingState)
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosCharacterSmoothWalkingSource : public UChaosCharacterSimpleWalkingSource
{
	GENERATED_BODY()

public:
	// ---------------------------------------------------------------------------
	// Velocity Controls
	// ---------------------------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s^2"))
	float Acceleration = 1500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s^2"))
	float Deceleration = 1500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ClampMax = "1", UIMax = "1"))
	float DirectionalAccelerationFactor = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0"))
	float TurningStrength = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "s"))
	float AccelerationSmoothingTime = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "s"))
	float DecelerationSmoothingTime = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ClampMax = "1", UIMax = "1"))
	float AccelerationSmoothingCompensation = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ClampMax = "1", UIMax = "1"))
	float DecelerationSmoothingCompensation = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s"))
	float VelocityDeadzoneThreshold = 0.01f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s^2"))
	float AccelerationDeadzoneThreshold = 0.001f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "s"))
	float OutsideInfluenceSmoothingTime = 0.05f;

	// ---------------------------------------------------------------------------
	// Facing Controls
	// ---------------------------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "s"))
	float FacingSmoothingTime = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings")
	bool bSmoothFacingWithDoubleSpring = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "deg"))
	float FacingDeadzoneThreshold = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaosMover|Advanced Smooth Walking Settings", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "deg/s"))
	float AngularVelocityDeadzoneThreshold = 0.01f;

	UE_API virtual TConstArrayView<const UScriptStruct*> GetPersistentSyncStateTypes() const override;
	UE_API virtual float GetAcceleration() const override;

protected:
	UE_API virtual void ApplyWalkMove(
		FMoverTickStartData& StartState,
		float DeltaSeconds,
		const FVector& DesiredVelocity,
		const FQuat& DesiredFacing,
		const FQuat& CurrentFacing,
		FVector& InOutAngularVelocityDegrees,
		FVector& InOutVelocity) override;
};

#undef UE_API
