// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DoodleGeo.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleFreeLines;

/** Hashes everything BuildGeometry reads of the given free line, so a rebuild can tell whether it would come out the same */
UE_API uint32 HashGeometry(const FDoodleFreeLines& InFreeLines, int32 InFreeLineIndex);

/** Gets the total number of vertices and triangles all the free lines will need */
UE_API FGeometrySize GetGeometrySize(const FDoodleFreeLines& InFreeLines, const FGeometryOptions& InOptions);

/** Builds the vertices and triangles that form the given free line geometry */
UE_API void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleFreeLines& InFreeLines, int32 InFreeLineIndex, const FGeometryOptions& InOptions);

/** Gets the colors the given free line's built vertices resolve to */
UE_API FVertexColors GetVertexColors(const FDoodleFreeLines& InFreeLines, int32 InFreeLineIndex);

} // UE::Doodle

#undef UE_API
