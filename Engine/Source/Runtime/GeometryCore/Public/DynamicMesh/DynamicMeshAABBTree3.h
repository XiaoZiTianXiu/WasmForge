// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Spatial/MeshAABBTree3.h"
#include "DynamicMesh/DynamicMesh3.h"

namespace UE
{
namespace Geometry
{

typedef TMeshAABBTree3<FDynamicMesh3> FDynamicMeshAABBTree3;

} // end namespace UE::Geometry
} // end namespace UE
