// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleGeo.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleTriangles;

/** Hashes everything BuildGeometry reads of the given triangle, so a rebuild can tell whether it would come out the same */
UE_API uint32 HashGeometry(const FDoodleTriangles& InTriangles, int32 InTriangleIndex);

/**  Gets the total number of vertices and triangles all the triangles will need */
UE_API FGeometrySize GetGeometrySize(const FDoodleTriangles& InTriangles, const FGeometryOptions& InOptions);

/** Builds the vertices and triangles that form the given triangle geometry */
UE_API void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleTriangles& InTriangles, int32 InTriangleIndex, const FGeometryOptions& InOptions);

/** Gets the colors the given triangle's built vertices resolve to */
UE_API FVertexColors GetVertexColors(const FDoodleTriangles& InTriangles, int32 InTriangleIndex);

} // UE::Doodle

#undef UE_API
