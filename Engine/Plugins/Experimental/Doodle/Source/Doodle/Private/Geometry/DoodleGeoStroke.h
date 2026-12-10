// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Geometry/DoodleGeo.h"
#include "Math/Vector2D.h"

namespace UE::Doodle
{

/** Returns true if the given points form a valid path (i.e. not all the points are the same) */
bool HasValidPath(TConstArrayView<FVector2f> InPoints);

/** Style a polyline is stroked with */
struct FPolylineStyle
{
	/** Size of the stroke */
	float BrushSize = 0.f;

	/** Scale to use with BrushSize for each point. Must match stroke points, or be empty. If empty or mismatch, no scaling will be done on brush size. */
	TConstArrayView<float> StrokeScales;
};

/** Gets the most vertices and triangles BuildPolylineGeometry can need for the given number of points. */
FGeometrySize GetPolylineGeometrySize(int32 InPointCount, const FPolylineStyle& InStyle);

/** Builds a stroke along the given points, with round joins and ends. Its triangles can overlap. */
void BuildPolylineGeometry(const FGeometryBuilder& InBuilder, TConstArrayView<FVector2f> InPoints, const FPolylineStyle& InStyle);

/** Gets the most vertices and triangles BuildClosedPolylineGeometry can need for the given points. */
FGeometrySize GetClosedPolylineGeometrySize(TConstArrayView<FVector2f> InPoints, const FPolylineStyle& InStyle);

/** Builds a stroke that loops through the given points. Its triangles can overlap. */
void BuildClosedPolylineGeometry(const FGeometryBuilder& InBuilder, TConstArrayView<FVector2f> InPoints, const FPolylineStyle& InStyle);

} // UE::Doodle
