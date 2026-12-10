// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleGeo.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleLassos;

/** Hashes everything BuildGeometry reads of the given lasso, so a rebuild can tell whether it would come out the same */
UE_API uint32 HashGeometry(const FDoodleLassos& InLassos, int32 InLassoIndex);

/** Gets the total number of vertices and triangles all the lassos will need */
UE_API FGeometrySize GetGeometrySize(const FDoodleLassos& InLassos, const FGeometryOptions& InOptions);

/** Builds the vertices and triangles that form the given lasso geometry */
UE_API void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleLassos& InLassos, int32 InLassoIndex, const FGeometryOptions& InOptions);

/** Gets the colors the given lasso's built vertices resolve to */
UE_API FVertexColors GetVertexColors(const FDoodleLassos& InLassos, int32 InLassoIndex);

} // UE::Doodle

#undef UE_API
