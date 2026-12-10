// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosFlesh/RenderMeshReader.h"

#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"

#if WITH_EDITOR
#include "DynamicMesh/DynamicMesh3.h"
#include "GeometryCollection/GeometryCollectionEngineConversion.h"
#include "IndexTypes.h"
#include "MeshDescription.h"
#include "MeshDescriptionToDynamicMesh.h"
#endif // WITH_EDITOR

namespace ChaosFlesh
{
	// Build per-vertex 1-ring adjacency from a skeletal LOD's render sections, welding render vertices that share a position.
	static void BuildVertexToVertexAdjacencyBuffer(const FSkeletalMeshLODRenderData& LodRenderData, TArray<TArray<uint32>>& OutNeighborNodes)
	{
		const FRawStaticIndexBuffer16or32Interface* IndexBuffer = LodRenderData.MultiSizeIndexContainer.GetIndexBuffer();
		const FPositionVertexBuffer& VertexBuffer = LodRenderData.StaticVertexBuffers.PositionVertexBuffer;
		const uint32 VertexCount = VertexBuffer.GetNumVertices();

		OutNeighborNodes.Reset();
		OutNeighborNodes.SetNum(VertexCount);

		int32 BaseTriangle = 0;
		int32 BaseVertex = 0;
		for (int32 SectionIndex = 0; SectionIndex < LodRenderData.RenderSections.Num(); ++SectionIndex)
		{
			const FSkelMeshRenderSection& RenderSection = LodRenderData.RenderSections[SectionIndex];
			const int32 NumTriangles = RenderSection.NumTriangles;
			const int32 NumVertices = RenderSection.NumVertices;

			TArray<uint32> RedirectionArray;
			RedirectionArray.SetNum(VertexCount);
			TMap<FVector, int32> UniqueIndexMap;

			for (int32 TriangleIt = BaseTriangle; TriangleIt < BaseTriangle + NumTriangles; ++TriangleIt)
			{
				const uint32 V[3] = { IndexBuffer->Get(TriangleIt * 3 + 0), IndexBuffer->Get(TriangleIt * 3 + 1), IndexBuffer->Get(TriangleIt * 3 + 2) };
				const FVector P[3] = { (FVector)VertexBuffer.VertexPosition(V[0]), (FVector)VertexBuffer.VertexPosition(V[1]), (FVector)VertexBuffer.VertexPosition(V[2]) };
				for (int32 i = 0; i < 3; ++i)
				{
					const uint32 VertexIndex = RedirectionArray[V[i]] = UniqueIndexMap.FindOrAdd(P[i], V[i]);
					TArray<uint32>& AdjacentVertices = OutNeighborNodes[VertexIndex];
					for (int32 a = 1; a < 3; ++a)
					{
						const uint32 AdjacentVertexIndex = V[(i + a) % 3];
						if (VertexIndex != AdjacentVertexIndex)
						{
							AdjacentVertices.AddUnique(AdjacentVertexIndex);
						}
					}
				}
			}

			for (int32 VertexIt = BaseVertex + 1; VertexIt < BaseVertex + NumVertices; ++VertexIt)
			{
				const int32 SiblingIndex = RedirectionArray[VertexIt];
				if (SiblingIndex != VertexIt)
				{
					for (int32 i = 0; i < OutNeighborNodes[SiblingIndex].Num(); ++i)
					{
						const uint32 OtherNode = OutNeighborNodes[SiblingIndex][i];
						if (OtherNode != (uint32)VertexIt)
						{
							OutNeighborNodes[VertexIt].AddUnique(OtherNode);
						}
					}
				}
			}

			BaseTriangle += NumTriangles;
			BaseVertex += NumVertices;
		}
	}

	static void BuildTriangles(const FSkeletalMeshLODRenderData& LodRenderData, TArray<FIntVector>& OutTriangles)
	{
		const FRawStaticIndexBuffer16or32Interface* IndexBuffer = LodRenderData.MultiSizeIndexContainer.GetIndexBuffer();
		OutTriangles.Reset();
		int32 BaseTriangle = 0;
		for (int32 SectionIndex = 0; SectionIndex < LodRenderData.RenderSections.Num(); ++SectionIndex)
		{
			const FSkelMeshRenderSection& RenderSection = LodRenderData.RenderSections[SectionIndex];
			const int32 NumTriangles = RenderSection.NumTriangles;
			OutTriangles.SetNum(BaseTriangle + NumTriangles);
			for (int32 TriangleIt = BaseTriangle; TriangleIt < BaseTriangle + NumTriangles; ++TriangleIt)
			{
				OutTriangles[TriangleIt] = FIntVector(IndexBuffer->Get(TriangleIt * 3 + 0), IndexBuffer->Get(TriangleIt * 3 + 1), IndexBuffer->Get(TriangleIt * 3 + 2));
			}
			BaseTriangle += NumTriangles;
		}
	}

#if WITH_EDITOR
	// Convert a mesh description to vertices/triangles/adjacency via a dynamic mesh.
	static void UnloadMeshDescription(const FMeshDescription& SourceMesh, FRenderMeshLODData& Out)
	{
		UE::Geometry::FDynamicMesh3 DynamicMesh;
		FMeshDescriptionToDynamicMesh Converter;
		Converter.Convert(&SourceMesh, DynamicMesh);

		Out.Vertices.SetNumUninitialized(DynamicMesh.VertexCount());
		for (int32 VertexIdx = 0; VertexIdx < DynamicMesh.VertexCount(); ++VertexIdx)
		{
			const FVector3d& Pos = DynamicMesh.GetVertex(VertexIdx);
			Out.Vertices[VertexIdx].Set(Pos[0], Pos[1], Pos[2]);
		}

		Out.Triangles.SetNumUninitialized(DynamicMesh.TriangleCount());
		for (int32 TriIdx = 0; TriIdx < DynamicMesh.TriangleCount(); ++TriIdx)
		{
			const UE::Geometry::FIndex3i& Tri = DynamicMesh.GetTriangle(TriIdx);
			Out.Triangles[TriIdx] = FIntVector(Tri[0], Tri[1], Tri[2]);
		}

		Out.NeighborNodes.Reset();
		Out.NeighborNodes.SetNum(DynamicMesh.VertexCount());
		for (int32 TriIdx = 0; TriIdx < DynamicMesh.TriangleCount(); ++TriIdx)
		{
			const UE::Geometry::FIndex3i& Tri = DynamicMesh.GetTriangle(TriIdx);
			for (int32 i = 0; i < 3; ++i)
			{
				TArray<uint32>& N = Out.NeighborNodes[Tri[i]];
				N.AddUnique(Tri[(i + 1) % 3]);
				N.AddUnique(Tri[(i + 2) % 3]);
			}
		}
	}
#endif // WITH_EDITOR

	void ReadRenderMeshLODs(const USkeletalMesh* SkeletalMesh, bool bUseImportModel, TArray<FRenderMeshLODData>& OutLODs)
	{
		OutLODs.Reset();
		if (!SkeletalMesh)
		{
			return;
		}

		if (!bUseImportModel)
		{
			FSkeletalMeshRenderData* RenderData = SkeletalMesh->GetResourceForRendering();
			if (!RenderData)
			{
				return;
			}
			OutLODs.SetNum(RenderData->LODRenderData.Num());
			for (int32 i = 0; i < RenderData->LODRenderData.Num(); ++i)
			{
				const FSkeletalMeshLODRenderData& LODRenderData = RenderData->LODRenderData[i];
				const FPositionVertexBuffer& PositionVertexBuffer = LODRenderData.StaticVertexBuffers.PositionVertexBuffer;
				FRenderMeshLODData& LOD = OutLODs[i];
				LOD.Vertices.SetNumUninitialized(PositionVertexBuffer.GetNumVertices());
				for (uint32 j = 0; j < PositionVertexBuffer.GetNumVertices(); ++j)
				{
					LOD.Vertices[j] = PositionVertexBuffer.VertexPosition(j);
				}
				BuildVertexToVertexAdjacencyBuffer(LODRenderData, LOD.NeighborNodes);
				BuildTriangles(LODRenderData, LOD.Triangles);
			}
			return;
		}

#if WITH_EDITOR
		const int32 LODIndex = 0;
		FMeshDescription SourceMesh;
#if WITH_EDITORONLY_DATA
		if (SkeletalMesh->HasMeshDescription(LODIndex))
		{
			SkeletalMesh->CloneMeshDescription(LODIndex, SourceMesh);
		}
		else
#endif // WITH_EDITORONLY_DATA
		{
			const FSkeletalMeshModel* SkeletalMeshModel = SkeletalMesh->GetImportedModel();
			if (SkeletalMeshModel && SkeletalMeshModel->LODModels.IsValidIndex(LODIndex))
			{
				SkeletalMeshModel->LODModels[LODIndex].GetMeshDescription(SkeletalMesh, LODIndex, SourceMesh);
			}
		}
		OutLODs.SetNum(1);
		UnloadMeshDescription(SourceMesh, OutLODs[0]);
#endif // WITH_EDITOR
	}

	void ReadRenderMeshLODs(const UStaticMesh* StaticMesh, TArray<FRenderMeshLODData>& OutLODs)
	{
		OutLODs.Reset();
		if (!StaticMesh)
		{
			return;
		}
#if WITH_EDITOR
		if (FMeshDescription* MeshDescription = FGeometryCollectionEngineConversion::GetMaxResMeshDescriptionWithNormalsAndTangents(StaticMesh))
		{
			OutLODs.SetNum(1);
			UnloadMeshDescription(*MeshDescription, OutLODs[0]);
		}
#endif // WITH_EDITOR
	}
}
