// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleGeo.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleRectangles;

/** Hashes everything BuildGeometry reads of the given rectangle, so a rebuild can tell whether it would come out the same */
UE_API uint32 HashGeometry(const FDoodleRectangles& InRectangles, int32 InRectangleIndex);

/** Gets the total number of vertices and triangles all the rectangles will need */
UE_API FGeometrySize GetGeometrySize(const FDoodleRectangles& InRectangles, const FGeometryOptions& InOptions);

/** Builds the vertices and triangles that form the given rectangle geometry */
UE_API void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleRectangles& InRectangles, int32 InRectangleIndex, const FGeometryOptions& InOptions);

/** Gets the colors the given rectangle's built vertices resolve to */
UE_API FVertexColors GetVertexColors(const FDoodleRectangles& InRectangles, int32 InRectangleIndex);

} // UE::Doodle

#undef UE_API
