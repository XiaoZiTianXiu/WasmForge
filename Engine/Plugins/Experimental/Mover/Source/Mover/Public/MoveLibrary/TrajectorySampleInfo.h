// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"
#include "Math/Rotator.h"
#include "Math/TransformVectorized.h"
#include "Math/UnrealMathSSE.h"
#include "Math/Vector.h"
#include "UObject/ObjectMacros.h"
#include "TrajectorySampleInfo.generated.h"

/** Encapsulates detailed trajectory sample info, from a move that has already occurred or one projected into the future */
USTRUCT(BlueprintType)
struct FTrajectorySampleInfo
{
	GENERATED_BODY()

	// Position and orientation (world space)
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FTransform Transform;

	// Velocity at the time of this sample (world space, units/sec)
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FVector LinearVelocity = FVector::ZeroVector;

	// Acceleration at the time of this sample (world space, units/sec^2)
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FVector InstantaneousAcceleration = FVector::ZeroVector;

	// Rotational velocity (world space, degrees/sec)
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	FRotator AngularVelocity = FRotator::ZeroRotator;

	// Time stamp of this sample, in server simulation time
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Mover)
	double SimTimeMs = 0.0f;
};
