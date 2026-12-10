// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "SpatialRetargetVolumeShape.generated.h"

/** Shape type for bone volumes used in spatially-aware retarget ops. */
UENUM(BlueprintType)
enum class ERetargetVolumeShapeType : uint8
{
	/** Oriented bounding box defined by HalfExtents (X/Y/Z edge distances from center).
	    Cheapest after Sphere but can produce subtle pops when the bone rotates past axis-aligned angles.
	    Best for: blocky body regions (torso cross-sections), quick prototyping. */
	Box			UMETA(DisplayName = "Box"),

	/** Smooth ellipsoid with semi-axes equal to HalfExtents (X/Y/Z radii).
	    No rotational discontinuities — recommended as the default for most body volumes.
	    Best for: organic shapes (thighs, upper arms, head approximations). */
	Ellipsoid	UMETA(DisplayName = "Ellipsoid"),

	/** Capsule (cylinder + two hemisphere caps) aligned to the local X axis.
	    X = half-length of the cylindrical segment, Y = Z = cap radius.
	    Total length tip-to-tip = 2 * (X + Y).
	    Best for: limbs (forearm, shin), elongated weapons (rifles, staffs). */
	Capsule		UMETA(DisplayName = "Capsule"),

	/** Sphere using the largest of (X, Y, Z) as its radius. All three half-extent
	    values are ignored except the max — set them equal for clarity.
	    Cheapest shape (single multiply). No orientation sensitivity.
	    Best for: round joints (head, fist, kneecap, shoulder ball). */
	Sphere		UMETA(DisplayName = "Sphere"),

	/** Cylinder with flat caps aligned to the local X axis.
	    X = half-height, Y = Z = radius.
	    Unlike Capsule, ends are flat discs — good for stacking adjacent volumes.
	    Best for: torso segments, barrel/drum shapes, spine column. */
	Cylinder	UMETA(DisplayName = "Cylinder"),

	/** Half-ellipsoid (dome + flat disc). Dome faces local +Z, flat face at Z=0.
	    Semi-axes from HalfExtents (X/Y/Z radii, same as Ellipsoid).
	    Rotate via LocalRotationOffset to orient the flat face (e.g. flat bottom for feet).
	    Best for: feet (flat sole, round top), hands (flat palm, round back). */
	HalfEllipsoid	UMETA(DisplayName = "Half Ellipsoid"),
};

/**
 * Defines a volume around a bone for orientation-aware spatial queries.
 * Half-extents serve as box edges or ellipsoid semi-axes depending on the shape type.
 */
USTRUCT(BlueprintType)
struct FRetargetVolumeShape
{
	GENERATED_BODY()

	/** Offset from bone origin in bone-local space (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape")
	FVector LocalCenterOffset = FVector::ZeroVector;

	/** Half-extents in bone-local space (cm). Interpretation depends on the shape type:
	    - Box: X/Y/Z are half-edge distances from center.
	    - Ellipsoid / Half Ellipsoid: X/Y/Z are semi-axis radii.
	    - Capsule/Cylinder: X = half-length along local X, Y = Z = radius.
	    - Sphere: largest of (X, Y, Z) is used as radius.
	    Tip: set X along the bone's long axis for elongated shapes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0.1"))
	FVector HalfExtents = FVector(15.0, 10.0, 10.0);

	/** Optional rotation of the volume in bone-local space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape")
	FRotator LocalRotationOffset = FRotator::ZeroRotator;

	/** Expand the volume uniformly in all directions (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0"))
	double Padding = 0.0;
};
	