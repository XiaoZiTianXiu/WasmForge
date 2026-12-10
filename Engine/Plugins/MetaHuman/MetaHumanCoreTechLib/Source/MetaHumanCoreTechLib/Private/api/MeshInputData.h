// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Defs.h"

namespace TITAN_API_NAMESPACE
{

struct TITAN_API MeshInputData
{
    const int m_numTriangles;
    const int* m_triangles;
    const int m_numVertices;
    const float* m_vertices;
};

} // namespace TITAN_API_NAMESPACE
