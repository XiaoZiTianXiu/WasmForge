// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "PhysicsAssetCapsuleFitData.generated.h"

/** Result of fitting a capsule to the mesh vertices associated with a bone. */
USTRUCT(BlueprintType)
struct FPhysicsAssetCapsuleFitResult
{
	GENERATED_BODY()

	/** Capsule radius at the requested inlier percentile. */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	float Radius = 0.f;

	/** Distance between the two bone origins (capsule cylinder length before hemisphere caps). */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	float Length = 0.f;

	/** Capsule center in bone-local space (midpoint of the axis). */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	FVector Center = FVector::ZeroVector;

	/** Orientation to align the capsule Z-axis with the bone axis. */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	FRotator Rotation = FRotator::ZeroRotator;

	/** Total number of vertices considered for this bone. */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	int32 NumVertices = 0;

	/** Number of vertices within the inlier percentile. */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	int32 NumInlierVertices = 0;

	/** Largest perpendicular distance before percentile trimming. */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	float MaxRadius = 0.f;

	/** Median perpendicular distance. */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	float MedianRadius = 0.f;

	/** True if the fit produced a valid result (bone had vertices, axis was non-degenerate, etc.). */
	UPROPERTY(BlueprintReadOnly, Category = "Physics Asset|CapsuleFit")
	bool bIsValid = false;
};
