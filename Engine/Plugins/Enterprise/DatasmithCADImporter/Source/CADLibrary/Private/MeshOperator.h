// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "MeshTypes.h"
#include "MeshDescription.h"

namespace MeshOperator
{

void FixNonManifoldMesh(FMeshDescription& MeshDescription);

bool OrientMesh(FMeshDescription& MeshDescription);

void RecomputeNullNormal(FMeshDescription& MeshDescription);

void ResolveTJunctions(FMeshDescription& MeshDescription, double Tolerance);

}