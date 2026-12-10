// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleGeo.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleLines;

/** Hashes everything BuildGeometry reads of the given line, so a rebuild can tell whether it would come out the same */
UE_API uint32 HashGeometry(const FDoodleLines& InLines, int32 InLineIndex);

/** Gets the total number of vertices and triangles all the lines will need */
UE_API FGeometrySize GetGeometrySize(const FDoodleLines& InLines, const FGeometryOptions& InOptions);

/** Builds the vertices and triangles that form the given line geometry  */
UE_API void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleLines& InLines, int32 InLineIndex, const FGeometryOptions& InOptions);

/** Gets the colors the given line's built vertices resolve to */
UE_API FVertexColors GetVertexColors(const FDoodleLines& InLines, int32 InLineIndex);

} // UE::Doodle

#undef UE_API
