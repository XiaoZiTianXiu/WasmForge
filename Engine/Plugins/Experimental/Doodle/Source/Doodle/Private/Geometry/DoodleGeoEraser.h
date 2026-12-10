// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Math/MathFwd.h"
#include "Templates/SharedPointer.h"

namespace UE::Doodle
{

struct FDoodleErasers;
struct FGeometryPrimitiveErase;

/**
 * Builds the erase data of one primitive.
 * Returns null when no eraser reaches the primitive. Returns the earlier data when the new erasers change nothing.
 * @param InBounds Bounds of the primitive's geometry, in its own space
 * @param InErasers Erasers of the scene
 * @param InEraserIndices Indices of the primitive's erasers, in the order they were made
 * @param InEarlier Previous erase build data over the same bounds, or null if no previous erase build data exists.
 * @param InFirstNewEraser Index in InEraserIndices of the first eraser the earlier data doesn't have. Zero builds from all of them.
 */
TSharedPtr<const FGeometryPrimitiveErase> BuildPrimitiveErase(const FBox2f& InBounds, const FDoodleErasers& InErasers, TConstArrayView<int32> InEraserIndices, const TSharedPtr<const FGeometryPrimitiveErase>& InEarlier = nullptr, int32 InFirstNewEraser = 0);

/** Returns whether the given point of a primitive is erased fully. The point is in the primitive's own space. Agrees with the drawing. */
bool IsPointErased(const FGeometryPrimitiveErase& InErase, FVector2f InPoint);

/** Gets how much of a primitive is still visible at the given point after soft and partial strokes, from 0 to 1. The point is in the primitive's own space. */
float GetPointVisibility(const FGeometryPrimitiveErase& InErase, FVector2f InPoint);

/** Returns whether all of the given convex polygon is erased fully. The polygon is in the primitive's own space, inside the cell at the given index. */
bool IsPolygonErased(const FGeometryPrimitiveErase& InErase, int32 InCellIndex, TConstArrayView<FVector2f> InPolygon);

} // UE::Doodle
