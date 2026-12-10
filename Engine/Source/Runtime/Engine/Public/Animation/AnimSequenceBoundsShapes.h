// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UPhysicsAsset;
struct FReferenceSkeleton;

enum class EAnimSequenceBoundsShapeType : uint8
{
	Sphere,
	Box,
	Sphyl,
	TaperedCapsule,
	Convex,
};

/**
 * One physics shape flattened out of a bounds body, resolved to a single compact bone index.
 * Evaluating every shape for its bone transform and unioning the results reproduces the union of
 * FKAggregateGeom::CalcAABB over the physics asset's bounds bodies.
 */
struct FAnimSequenceBoundsShape
{
	FQuat4f LocalRotation = FQuat4f::Identity;
	FVector3f LocalCenter = FVector3f::ZeroVector;
	FVector3f LocalScale = FVector3f::OneVector;

	/** Convex only: the element's precomputed local bounds. */
	FVector3f ConvexMin = FVector3f::ZeroVector;
	FVector3f ConvexMax = FVector3f::ZeroVector;

	/** Box: full dimensions along each axis. */
	FVector3f BoxDimensions = FVector3f::ZeroVector;

	float Radius0 = 0.0f;
	float Radius1 = 0.0f;
	float Length = 0.0f;
	float Width = 0.0f;

	uint16 CompactBoneIndex = 0;
	EAnimSequenceBoundsShapeType Type = EAnimSequenceBoundsShapeType::Sphere;
};

/**
 * Flattens a physics asset's bounds bodies into the compact bone space described by MeshToCompact,
 * which holds INVALID_BONE_INDEX (0xFFFF) for bones the LOD does not evaluate.
 *
 * Pass a null OutShapes to validate and count without building, so a caller can size a GPU
 * allocation without holding the flattened records. When OutShapes is supplied it is reset and
 * filled, and is left empty on failure.
 *
 * Returns false when the asset contributes no bounds geometry, when a bounds body's bone is absent
 * from this LOD, or when a body carries geometry with no closed-form AABB (level sets, skinned
 * triangle meshes). In all three cases the LOD cannot produce correct bounds.
 */
ENGINE_API bool BuildAnimSequenceBoundsShapes(
	const UPhysicsAsset& PhysicsAsset,
	const FReferenceSkeleton& RefSkeleton,
	TConstArrayView<uint16> MeshToCompact,
	TArray<FAnimSequenceBoundsShape>* OutShapes,
	int32& OutNumShapes);

/** Mirrors the per-element math in FKAggregateGeom::CalcAABB for a single flattened shape. */
ENGINE_API FBox ComputeAnimSequenceBoundsShapeAABB(
	const FAnimSequenceBoundsShape& Shape,
	const FTransform& BoneTransform);
