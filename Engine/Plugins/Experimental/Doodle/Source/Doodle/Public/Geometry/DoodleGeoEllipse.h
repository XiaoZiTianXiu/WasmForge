// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleGeo.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleEllipses;

/** Hashes everything BuildGeometry reads of the given ellipse, so a rebuild can tell whether it would come out the same */
UE_API uint32 HashGeometry(const FDoodleEllipses& InEllipses, int32 InEllipseIndex);

/**  Gets the total number of vertices and triangles all the ellipses will need */
UE_API FGeometrySize GetGeometrySize(const FDoodleEllipses& InEllipses, const FGeometryOptions& InOptions);

/** Builds the vertices and triangles that form the given ellipse geometry */
UE_API void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleEllipses& InEllipses, int32 InEllipseIndex, const FGeometryOptions& InOptions);

/** Gets the colors the given ellipse's built vertices resolve to */
UE_API FVertexColors GetVertexColors(const FDoodleEllipses& InEllipses, int32 InEllipseIndex);

} // UE::Doodle

#undef UE_API
