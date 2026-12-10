// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "PhysicsAssetROMData.generated.h"

/** A single range-of-motion sample decomposed into constraint-frame swing/twist angles. */
USTRUCT(BlueprintType)
struct FPhysicsAssetConstraintROMSample
{
	GENERATED_BODY()

	/** Swing angle around the Z axis of the constraint frame (degrees). */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float Swing1Degrees = 0.f;

	/** Swing angle around the Y axis of the constraint frame (degrees). */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float Swing2Degrees = 0.f;

	/** Twist angle around the X axis (primary axis) of the constraint frame (degrees). */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float TwistDegrees = 0.f;
};

/** Aggregate min/max bounds across all ROM samples for a single constraint. */
USTRUCT(BlueprintType)
struct FPhysicsAssetConstraintROMBounds
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float MinSwing1Degrees = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float MaxSwing1Degrees = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float MinSwing2Degrees = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float MaxSwing2Degrees = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float MinTwistDegrees = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	float MaxTwistDegrees = 0.f;

	/** True if at least one valid sample was computed. */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|ROM")
	bool bIsValid = false;
};
