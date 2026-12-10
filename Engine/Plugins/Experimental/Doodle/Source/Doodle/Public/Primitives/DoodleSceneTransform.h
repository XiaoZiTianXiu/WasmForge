// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/Box2D.h"
#include "Math/TransformCalculus2D.h"
#include "Math/Vector2D.h"
#include "DoodleSceneTransform.generated.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/**
 * A single primitive's scene transform, applied to its built geometry rather than baked into it.
 * Geometry building must not use this, so that moving a primitive re-uses its cached geometry instead of rebuilding it.
 * Mirrors the composition of a transform in FDoodleSceneTransforms.
 */
struct FPrimitiveSceneTransform
{
	/** Offset applied to the built geometry, in the space that geometry was built in */
	FVector2f Offset = FVector2f::ZeroVector;

	/** Maps a point of built geometry to where this transform places it */
	UE_API FVector2f TransformPoint(FVector2f InPoint) const;

	/** Maps a box of built geometry to a box holding where this transform places it. An invalid box stays invalid. */
	UE_API FBox2f TransformBox(const FBox2f& InBox) const;

	UE_API FTransform2f ToTransform2f() const;
};

/** Contains all the scene transforms for drawing a primitive */
USTRUCT()
struct FDoodleSceneTransforms
{
	GENERATED_BODY()

	int32 Num() const
	{
		return Offsets.Num();
	}

	/** Returns the scene transform of the primitive at the given index, or an identity one (with failed ensure) if out of range */
	UE_API FPrimitiveSceneTransform GetSceneTransform(int32 InIndex) const;

	TConstArrayView<FVector2f> GetOffsets() const
	{
		return Offsets;
	}
	TArrayView<FVector2f> GetOffsetsMutable()
	{
		return Offsets;
	}

private:
	/** Adds a scene transform to the arrays. Internal only when adding primitives. */
	UE_API void AddSceneTransform(const FPrimitiveSceneTransform& InTransform);

	/** Reserve a new number of scene transforms. Behaves in the same way reserving containers do */
	UE_API void ReserveSceneTransforms(int32 InNum);

	/** Appends existing scene transforms to this one */
	UE_API void AppendSceneTransforms(FDoodleSceneTransforms&& InOther);

	/** Removes the scene transforms at the given indices, preserving the order of the remaining elements. The indices must be sorted. Invalid indices are skipped. */
	UE_API void RemoveSceneTransforms(TConstArrayView<int32> InSortedIndices);

	/** Shrinks the arrays in this structure */
	UE_API void ShrinkSceneTransforms();

	/** Empties the arrays in scene transforms */
	UE_API void EmptySceneTransforms();

	/** Returns the number of bytes allocated by the arrays in scene transforms */
	UE_API SIZE_T GetSceneTransformsAllocatedSize() const;

	/** Describes the offsets of the primitives in view box space */
	UPROPERTY()
	TArray<FVector2f> Offsets;

	template<typename InPrimitive>
	friend struct TSceneTransformsProvider;
};

/** Provides array view getters for all the properties of a scene transform, and protected functions for safely manipulating the arrays in the FDoodleSceneTransforms struct  */
template<typename InPrimitive>
struct TSceneTransformsProvider
{
	const FDoodleSceneTransforms& GetSceneTransforms() const
	{
		return static_cast<const InPrimitive*>(this)->SceneTransforms;
	}
	FDoodleSceneTransforms& GetSceneTransformsMutable()
	{
		return static_cast<InPrimitive*>(this)->SceneTransforms;
	}

	FPrimitiveSceneTransform GetSceneTransform(int32 InIndex) const
	{
		return GetSceneTransforms().GetSceneTransform(InIndex);
	}

	TConstArrayView<FVector2f> GetOffsets() const
	{
		return GetSceneTransforms().Offsets;
	}
	TArrayView<FVector2f> GetOffsetsMutable()
	{
		return GetSceneTransformsMutable().Offsets;
	}

protected:
	void AddSceneTransform(const FPrimitiveSceneTransform& InTransform)
	{
		GetSceneTransformsMutable().AddSceneTransform(InTransform);
	}

	void ReserveSceneTransforms(int32 InNum)
	{
		GetSceneTransformsMutable().ReserveSceneTransforms(InNum);
	}

	void AppendSceneTransforms(FDoodleSceneTransforms&& InOther)
	{
		GetSceneTransformsMutable().AppendSceneTransforms(MoveTemp(InOther));
	}

	void RemoveSceneTransforms(TConstArrayView<int32> InSortedIndices)
	{
		GetSceneTransformsMutable().RemoveSceneTransforms(InSortedIndices);
	}

	void ShrinkSceneTransforms()
	{
		GetSceneTransformsMutable().ShrinkSceneTransforms();
	}

	void EmptySceneTransforms()
	{
		GetSceneTransformsMutable().EmptySceneTransforms();
	}

	SIZE_T GetSceneTransformsAllocatedSize() const
	{
		return GetSceneTransforms().GetSceneTransformsAllocatedSize();
	}
};

} // UE::Doodle

#undef UE_API
