// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class USkeletalMesh;
class UStaticMesh;

namespace ChaosFlesh
{
	// Per-LOD render geometry used as the source to embed into a simulation mesh.
	struct FRenderMeshLODData
	{
		TArray<FVector3f> Vertices;
		TArray<FIntVector> Triangles;
		TArray<TArray<uint32>> NeighborNodes; // per-vertex 1-ring adjacency (position-welded)
	};

	// Read a skeletal mesh's render-model LODs, or (bUseImportModel) its editor import model LOD0.
	CHAOSFLESHENGINE_API void ReadRenderMeshLODs(const USkeletalMesh* SkeletalMesh, bool bUseImportModel, TArray<FRenderMeshLODData>& OutLODs);

	// Read a static mesh's max-resolution mesh description as a single LOD (editor only).
	CHAOSFLESHENGINE_API void ReadRenderMeshLODs(const UStaticMesh* StaticMesh, TArray<FRenderMeshLODData>& OutLODs);
}
