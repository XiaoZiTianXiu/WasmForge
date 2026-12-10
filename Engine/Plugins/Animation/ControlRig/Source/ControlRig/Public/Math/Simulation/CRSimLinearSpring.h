// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigVMFunctions/Math/RigVMMathLibrary.h"
#include "CRSimLinearSpring.generated.h"

USTRUCT(BlueprintType)
struct FCRSimLinearSpring
{
	GENERATED_BODY()

	FCRSimLinearSpring()
	{
		SubjectA = SubjectB = INDEX_NONE;
		Coefficient = 32.f;
		Equilibrium = -1.f;
	}

	/**
	 * The first point affected by this spring
	 */
	UPROPERTY(EditAnywhere, Category=Simulation)
	int32 SubjectA;

	/**
	 * The second point affected by this spring
	 */
	UPROPERTY(EditAnywhere, Category=Simulation)
	int32 SubjectB;

	/**
	 * The power of this spring
	 */
	UPROPERTY(EditAnywhere, Category=Simulation)
	float Coefficient;

	/**
	 * The rest length of this spring.
	 * A value of lower than zero indicates that the equilibrium
	 * should be based on the current distance of the two subjects.
	 */
	UPROPERTY(EditAnywhere, Category=Simulation)
	float Equilibrium;

	void CalculateForPoints(const FRigVMSimPoint& InPointA, const FRigVMSimPoint& InPointB, FVector& ForceA, FVector& ForceB) const;
};
