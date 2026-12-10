// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ClothCollisionPrim.h"
#include "Containers/Array.h"
#include "UObject/ObjectMacros.h"
#include "ClothCollisionData.generated.h"

#define UE_API CLOTHINGSYSTEMRUNTIMEINTERFACE_API

/**
 * Counts of the collision primitives a cloth simulation currently holds, by type.
 *
 * Per type rather than a total because the types differ in cost, leaving any weighting to the caller.
 * Counts what the simulation holds, not what an artist authored - a shape's representation can
 * change between pipeline stages.
 */
USTRUCT()
struct FClothCollisionCounts
{
	GENERATED_BODY()

	UPROPERTY()
	int32 NumSpheres = 0;

	UPROPERTY()
	int32 NumSphereConnections = 0;

	UPROPERTY()
	int32 NumConvexes = 0;

	UPROPERTY()
	int32 NumBoxes = 0;

	UPROPERTY()
	int32 NumExtrudedTaperedCapsules = 0;

	/**
	 * True when the simulation implements these counts, not that they describe a running one: a
	 * simulation that reports them but is not simulating returns true with zeroes.
	 */
	UPROPERTY()
	bool bIsSupported = false;

	int32 GetTotal() const
	{
		return NumSpheres + NumSphereConnections + NumConvexes + NumBoxes + NumExtrudedTaperedCapsules;
	}
};

USTRUCT()
struct FClothCollisionData
{
	GENERATED_BODY()

	UE_API void Reset();

	UE_API void Append(const FClothCollisionData& InOther);

	UE_API void AppendTransformed(const FClothCollisionData& InOther, const TArray<FTransform>& BoneTransforms);

	/**
	 * Append collision data, but only the individual collision elements that don't already exist as to avoid duplicates.
	 * @Note This is an expensive operation and therefore it is best to call Append() on the first batch of collision data to merge right after a Reset().
	 */
	UE_API void AppendUnique(const FClothCollisionData& InOther);

	bool IsEmpty() const
	{
		return Spheres.IsEmpty() && SphereConnections.IsEmpty() && Convexes.IsEmpty() && Boxes.IsEmpty() && ExtrudedTaperedCapsules.IsEmpty();;
	}

	// Sphere data
	UPROPERTY(EditAnywhere, Category = Collision)
	TArray<FClothCollisionPrim_Sphere> Spheres;

	// Capsule data
	UPROPERTY(EditAnywhere, Category = Collision)
	TArray<FClothCollisionPrim_SphereConnection> SphereConnections;

	// Convex Data
	UPROPERTY(EditAnywhere, Category = Collision)
	TArray<FClothCollisionPrim_Convex> Convexes;

	// Box data
	UPROPERTY(EditAnywhere, Category = Collision)
	TArray<FClothCollisionPrim_Box> Boxes;

	// Extruded tapered capsule data
	UPROPERTY(EditAnywhere, Category = Collision)
	TArray<FClothCollisionPrim_ExtrudedTaperedCapsule> ExtrudedTaperedCapsules;
};

#undef UE_API
