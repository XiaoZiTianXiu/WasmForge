// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Math/Vector2D.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

enum class ESizeMode : uint8
{
	Stretch,
	Fit,
	FitWidth,
	FitHeight,
	Fill,
};

struct FViewport
{
	UE_API bool Equals(const FViewport& InOther, float InTolerance = UE_KINDA_SMALL_NUMBER) const;

	FVector2f Position = FVector2f::ZeroVector;
	FVector2f Size = FVector2f(100.f, 100.f);
};

/**
 * A rect inside an area, given as fractions of the area's size.
 * (0, 0) is the top left corner of the area. (1, 1) is the bottom right corner.
 */
struct FViewRect
{
	FVector2f Position = FVector2f::ZeroVector;
	FVector2f Size = FVector2f::UnitVector;
};

struct FViewBox
{
	FVector2f Position = FVector2f::ZeroVector;
	FVector2f Size = FVector2f(100.f, 100.f);
};

/** Old name of FViewBox. Removed once nothing uses it. */
using FDoodleViewBox = FViewBox;

/** For a given view box for local space coordinates and target viewport, offers helper functions to map a local point or vector to viewport space */
struct FViewTransform
{
	struct FArguments
	{
		FViewBox ViewBox;
		FViewport Viewport;
		ESizeMode SizeMode = ESizeMode::Stretch;
	};
	UE_API explicit FViewTransform(FArguments InArgs);

	/**
	 * The parts a view transform is made of, for callers that derive one rather than fit a view box to a viewport.
	 * A point then maps to ViewportPosition + (Point - ViewBox.Position) * VectorScale, so the view box's size
	 * takes no part in the mapping and is only carried for GetViewBox and Equals.
	 */
	struct FDirectArguments
	{
		FViewBox ViewBox;
		FVector2f VectorScale = FVector2f::UnitVector;
		float ScalarScale = 1.f;
		/** Point the view box's origin maps to */
		FVector2f ViewportPosition = FVector2f::ZeroVector;
	};
	UE_API explicit FViewTransform(FDirectArguments InArgs);

	/**
	 * Returns whether the given transform holds the same view box, viewport and scales as this one.
	 * Stricter than whether the two map the same way, as the view box and viewport sizes are compared even
	 * though only their positions and the scales reach the mapping.
	 */
	UE_API bool Equals(const FViewTransform& InOther, float InTolerance = UE_KINDA_SMALL_NUMBER) const;

	/** Per axis scale a length in view box space maps to in viewport space */
	FVector2f GetVectorScale() const
	{
		return VectorScale;
	}

	/** Scale a size that has to stay uniform, such as a brush size, maps to in viewport space */
	float GetScalarScale() const
	{
		return ScalarScale;
	}

	/** View box this maps out of */
	const FViewBox& GetViewBox() const
	{
		return ViewBox;
	}

	/** Transforms a point in view box space to viewport space */
	UE_API FVector2f TransformPoint(FVector2f InPoint) const;

	/**
	 * Transforms points in view box space to viewport space, as TransformPoint does. Both views must have the same number of points, and can be the same points.
	 * In parallel, large arrays are split over several threads.
	 */
	UE_API void TransformPoints(TArrayView<FVector2f> OutPoints, TConstArrayView<FVector2f> InPoints, bool bInParallel = true) const;

	/** Transforms a vector in view box space to viewport space */
	UE_API FVector2f TransformVector(FVector2f InVector) const;

	/** Transforms a scalar in view box space to viewport space */
	UE_API float TransformScalar(float InScalar) const;

	/** Inverse of TransformPoint. Transforms a point in viewport space to view box space */
	UE_API FVector2f InverseTransformPoint(FVector2f InPoint) const;

	/** Inverse of TransformPoints. Both views must have the same number of points, and can be the same points. In parallel, large arrays are split over several threads. */
	UE_API void InverseTransformPoints(TArrayView<FVector2f> OutPoints, TConstArrayView<FVector2f> InPoints, bool bInParallel = true) const;

	/** Inverse of TransformVector. Transforms a vector in viewport space to view box space */
	UE_API FVector2f InverseTransformVector(FVector2f InVector) const;

	/** Inverse of TransformScalar. Transforms a scalar in viewport space to view box space */
	UE_API float InverseTransformScalar(float InScalar) const;

private:
	/** Space to transform from (or to if inverse transform) */
	FViewBox ViewBox;

	/** Space to transform to (or from if inverse transform) */
	FViewport Viewport;

	/** VectorScale over Viewport.Size, used to transform points */
	FVector2f UVScale = FVector2f::ZeroVector;

	/** Per axis scale applied to vectors */
	FVector2f VectorScale = FVector2f::UnitVector;

	/** Scale applied to the sizes that stay uniform whatever the per axis scale is, such as brush sizes */
	float ScalarScale = 1.f;
};

} // UE::Doodle

#undef UE_API
