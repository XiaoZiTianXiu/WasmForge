// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/MutableUtils.h"

#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Engine/StaticMesh.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshRenderData.h"


TArray<FVector2f> GetUV(const USkeletalMesh& SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, const int32 UVIndex)
{
	TArray<FVector2f> Result;

	const FSkeletalMeshModel* ImportedModel = SkeletalMesh.GetImportedModel();
	const FSkeletalMeshRenderData* RenderData = SkeletalMesh.GetResourceForRendering();
	if (!ImportedModel || !RenderData || !ImportedModel->LODModels.IsValidIndex(LODIndex) || !RenderData->LODRenderData.IsValidIndex(LODIndex)
		|| !ImportedModel->LODModels[LODIndex].Sections.IsValidIndex(SectionIndex)
		|| UVIndex < 0 || UVIndex >= static_cast<int32>(ImportedModel->LODModels[LODIndex].NumTexCoords))
	{
		// A stale layout (e.g. its mesh was reimported with fewer LODs, sections or UV channels): no UVs
		return Result;
	}

	const FSkeletalMeshLODModel& LOD = ImportedModel->LODModels[LODIndex];
	const FSkelMeshSection& Section = LOD.Sections[SectionIndex];
	
	TArray<FSoftSkinVertex> Vertices;
	LOD.GetVertices(Vertices);

	TArray<uint32> Indices;
	RenderData->LODRenderData[LODIndex].MultiSizeIndexContainer.GetIndexBuffer(Indices);
	
	int32 IndexIndex = Section.BaseIndex;
	for (uint32 FaceIndex = 0; FaceIndex < Section.NumTriangles; ++FaceIndex, IndexIndex += 3)
	{
		Result.Add(Vertices[Indices[IndexIndex + 0]].UVs[UVIndex]);
		Result.Add(Vertices[Indices[IndexIndex + 1]].UVs[UVIndex]);

		Result.Add(Vertices[Indices[IndexIndex + 1]].UVs[UVIndex]);
		Result.Add(Vertices[Indices[IndexIndex + 2]].UVs[UVIndex]);
		
		Result.Add(Vertices[Indices[IndexIndex + 2]].UVs[UVIndex]);
		Result.Add(Vertices[Indices[IndexIndex + 0]].UVs[UVIndex]);
	}

	return Result;
}


TArray<FVector2f> GetUV(const UStaticMesh& StaticMesh, const int32 LODIndex, const int32 SectionIndex, const int32 UVIndex)
{
	TArray<FVector2f> Result;

	const FStaticMeshRenderData* RenderData = StaticMesh.GetRenderData();
	if (!RenderData || !RenderData->LODResources.IsValidIndex(LODIndex) || !RenderData->LODResources[LODIndex].Sections.IsValidIndex(SectionIndex)
		|| UVIndex < 0 || UVIndex >= static_cast<int32>(RenderData->LODResources[LODIndex].VertexBuffers.StaticMeshVertexBuffer.GetNumTexCoords()))
	{
		// A stale layout (e.g. its mesh was reimported with fewer LODs, sections or UV channels): no UVs
		return Result;
	}

	const FStaticMeshLODResources& LOD = RenderData->LODResources[LODIndex];
	const FStaticMeshSection& Section = LOD.Sections[SectionIndex];
	
	const FStaticMeshVertexBuffer& VertexBuffer = LOD.VertexBuffers.StaticMeshVertexBuffer;
	
	FIndexArrayView Indices = LOD.IndexBuffer.GetArrayView();

	int32 IndexIndex = Section.FirstIndex;
	for (uint32 FaceIndex = 0; FaceIndex < Section.NumTriangles; ++FaceIndex, IndexIndex += 3)
	{
		Result.Add(VertexBuffer.GetVertexUV(Indices[IndexIndex + 0], UVIndex));
		Result.Add(VertexBuffer.GetVertexUV(Indices[IndexIndex + 1], UVIndex));

		Result.Add(VertexBuffer.GetVertexUV(Indices[IndexIndex + 1], UVIndex));
		Result.Add(VertexBuffer.GetVertexUV(Indices[IndexIndex + 2], UVIndex));
		
		Result.Add(VertexBuffer.GetVertexUV(Indices[IndexIndex + 2], UVIndex));
		Result.Add(VertexBuffer.GetVertexUV(Indices[IndexIndex + 0], UVIndex));
	}
	
	return Result;
}


bool HasNormalizedBounds(const FVector2f& Point)
{
	return Point.X >= 0.0f && Point.X <= 1.0 && Point.Y >= 0.0f && Point.Y <= 1.0;
}
