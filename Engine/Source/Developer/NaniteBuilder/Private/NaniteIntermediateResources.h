// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Bounds.h"
#include "ClusterDAG.h"

namespace Nanite
{

struct FMeshDataSection;

/** Intermediate representation of the Nanite mesh data for building. */
struct FIntermediateResources
{
	FClusterDAG	ClusterDAG;

	TArray<FMeshDataSection> Sections;
	
	float	SurfaceArea				= 0.0f;	// Only used for computing relative error for fallback and trim.

	uint32	NumInputTriangles		= 0; // Mesh-based input
	uint32	NumInputCurves			= 0; // Curve-based input
	uint32	NumInputVertices		= 0;
	uint32	ResourceFlags			= 0;
};

} // namespace Nanite