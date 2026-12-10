// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace ChaosFlesh
{
	// Inputs to GenerateTetAndSurfaceBindings: a simulation mesh (tet volume and/or surface) plus the render vertices to embed.
	struct FTetSurfaceBindingsParams
	{
		// Simulation mesh rest vertices; the deformation source that Parents index into.
		TConstArrayView<FVector3f> SimVertices;
		// Tetrahedra as vertex indices into SimVertices; empty runs surface-only binding (e.g. cloth).
		TConstArrayView<FIntVector4> Tetrahedra;
		// Surface triangles as vertex indices into SimVertices; empty disables surface projection.
		TConstArrayView<FIntVector> SurfaceTriangles;
		// Render vertices to bind.
		TConstArrayView<FVector3f> RenderVertices;
		// Render-vertex 1-ring adjacency used for orphan reparenting; null skips reparenting.
		const TArray<TArray<uint32>>* RenderNeighborNodes = nullptr;
		bool bDoSurfaceProjection = true;
		bool bDoOrphanReparenting = true;
		float SurfaceProjectionSearchRadius = 1.f;
	};

	// Per-render-vertex bindings. Parents[3]==INDEX_NONE marks a surface (triangle) binding; four valid parents mark a tet binding; all INDEX_NONE marks an orphan.
	struct FTetSurfaceBindingsResult
	{
		TArray<FIntVector4> Parents;
		TArray<FVector4f> Weights;
		TArray<FVector3f> Offsets;
		TArray<float> Masks;
		// Render vertices that found no tet/surface binding in the initial pass (before orphan reparenting); useful for visualization.
		TArray<int32> InitialOrphans;
		int32 NumTetHits = 0;
		int32 NumTriHits = 0;
		int32 NumAdoptions = 0;
		int32 NumOrphans = 0;
		int32 NumTetNotCollocated = 0;
	};

	// Bind render vertices to a simulation mesh: tet-interior first, surface-projection fallback, then advancing-front orphan reparenting.
	CHAOSFLESHENGINE_API void GenerateTetAndSurfaceBindings(const FTetSurfaceBindingsParams& Params, FTetSurfaceBindingsResult& Result);
}
