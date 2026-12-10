// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/ChaosFleshGenerateSurfaceBindingsNode.h"

#include "Dataflow/DataflowInputOutput.h"
#include "Dataflow/DataflowNodeFactory.h"
#include "ChaosFlesh/FleshCollectionEngineUtility.h"
#include "ChaosFlesh/RenderMeshReader.h"
#include "ChaosFlesh/TetAndSurfaceBindings.h"
#include "ChaosFlesh/TetrahedralCollection.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "GeometryCollection/Facades/CollectionTetrahedralBindingsFacade.h"
#include "IndexTypes.h"
#include "UDynamicMesh.h"
#include "DynamicMesh/InfoTypes.h"
#include "DynamicMesh/MeshNormals.h"

DEFINE_LOG_CATEGORY(LogMeshBindings);

void
FGenerateSurfaceBindings::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	using namespace UE::Geometry;
	auto FloatVert = [](FVector3d V) { return FVector3f(V.X, V.Y, V.Z); };
	auto DoubleVert = [](FVector3f V) { return FVector3d(V.X, V.Y, V.Z); };

	if (Out->IsA(&Collection) || Out->IsA(&SKMDynamicMesh))
	{
		TUniquePtr<FTetrahedralCollection> InCollection(GetValue(Context, &Collection).NewCopy<FTetrahedralCollection>());
		const TManagedArray<FIntVector4>* Tetrahedron =
			InCollection->FindAttribute<FIntVector4>(FTetrahedralCollection::TetrahedronAttribute, FTetrahedralCollection::TetrahedralGroup);
		const TManagedArray<int32>* TetrahedronStart =
			InCollection->FindAttribute<int32>(FTetrahedralCollection::TetrahedronStartAttribute, FGeometryCollection::GeometryGroup);
		const TManagedArray<int32>* TetrahedronCount =
			InCollection->FindAttribute<int32>(FTetrahedralCollection::TetrahedronCountAttribute, FGeometryCollection::GeometryGroup);

		const TManagedArray<FIntVector>* Triangle =
			InCollection->FindAttribute<FIntVector>("Indices", FGeometryCollection::FacesGroup);
		const TManagedArray<int32>* FacesStart =
			InCollection->FindAttribute<int32>("FaceStart", FGeometryCollection::GeometryGroup);
		const TManagedArray<int32>* FacesCount =
			InCollection->FindAttribute<int32>("FaceCount", FGeometryCollection::GeometryGroup);

		const TManagedArray<FVector3f>* Vertex =
			InCollection->FindAttribute<FVector3f>("Vertex", "Vertices");

		TObjectPtr<const USkeletalMesh> SkeletalMesh = GetValue(Context, &SkeletalMeshIn);
		TObjectPtr<const UStaticMesh> StaticMesh = GetValue(Context, &StaticMeshIn);
		TObjectPtr<UDynamicMesh> OutSKMDynamicMesh = NewObject<UDynamicMesh>();
		OutSKMDynamicMesh->Reset();
		FDynamicMesh3& OutSKMDynamicMesh3 = OutSKMDynamicMesh->GetMeshRef();

		const bool UseSkeletalMesh = SkeletalMesh != nullptr;
		const bool UseStaticMesh = StaticMesh != nullptr;
		if (IsConnected(&Collection) && (UseSkeletalMesh || UseStaticMesh) &&
			Tetrahedron && TetrahedronStart && TetrahedronCount &&
			Triangle && FacesStart && FacesCount && Vertex)
		{
			// Read the render mesh LODs to embed.
			FString MeshId;
			TArray<ChaosFlesh::FRenderMeshLODData> RenderLODs;
			if (UseSkeletalMesh)
			{
				MeshId = ChaosFlesh::GetMeshId(SkeletalMesh, bUseSkeletalMeshImportModel);
				ChaosFlesh::ReadRenderMeshLODs(SkeletalMesh, bUseSkeletalMeshImportModel, RenderLODs);
			}
			else // StaticMesh
			{
				MeshId = ChaosFlesh::GetMeshId(StaticMesh);
				ChaosFlesh::ReadRenderMeshLODs(StaticMesh, RenderLODs);
				if (RenderLODs.Num() == 0)
				{
					Context.Warning(FString::Printf(TEXT("No MeshDescription found in Static Mesh [%s]."), *StaticMesh->GetName()), this, Out);
				}
			}

			// Select tets and surface triangles by transform selection or geometry guids.
			TArray<FString> GeometryGroupGuidsLocal = GetValue(Context, &GeometryGroupGuidsIn);
			const TManagedArray<FString>* Guids = InCollection->FindAttribute<FString>("Guid", FGeometryCollection::GeometryGroup);

			TArray<int32> GeometryGroupSelected;
			if (IsConnected(&TransformSelection))
			{
				FDataflowTransformSelection InTransformSelection = GetValue(Context, &TransformSelection);
				if (InTransformSelection.Num() == InCollection->NumElements(FGeometryCollection::TransformGroup))
				{
					GeometryGroupSelected = InCollection->TransformSelectionToGeometryIndices(InTransformSelection.AsArray());
				}
				else
				{
					UE_LOGF(LogMeshBindings, Error,
						"TransformSelection size: %d is different from Collection Transform group size: %d",
						InTransformSelection.Num(), InCollection->NumElements(FGeometryCollection::TransformGroup));
					return;
				}
			}
			else
			{
				for (int32 GeometryIdx = 0; GeometryIdx < TetrahedronStart->Num(); ++GeometryIdx)
				{
					GeometryGroupSelected.Add(GeometryIdx);
				}
			}

			TArray<FIntVector4> SelectedTets;
			TArray<FIntVector> SelectedTriangles;
			int32 NumGuidHit = 0;
			for (const int32 GeometryIdx : GeometryGroupSelected)
			{
				if (GeometryGroupGuidsLocal.Num() && Guids)
				{
					if (!(*Guids)[GeometryIdx].IsEmpty() && !GeometryGroupGuidsLocal.Contains((*Guids)[GeometryIdx]))
					{
						continue;
					}
					++NumGuidHit;
				}
				const int32 TetMeshStart = (*TetrahedronStart)[GeometryIdx];
				const int32 TetMeshCount = (*TetrahedronCount)[GeometryIdx];
				SelectedTets.Reserve(SelectedTets.Num() + TetMeshCount);
				for (int32 i = 0; i < TetMeshCount; ++i)
				{
					SelectedTets.Add((*Tetrahedron)[TetMeshStart + i]);
				}
				if (bDoSurfaceProjection)
				{
					SelectedTriangles.Reserve(SelectedTriangles.Num() + (*FacesCount)[GeometryIdx]);
					for (int32 FaceIdx = (*FacesStart)[GeometryIdx]; FaceIdx < (*FacesStart)[GeometryIdx] + (*FacesCount)[GeometryIdx]; ++FaceIdx)
					{
						SelectedTriangles.Add((*Triangle)[FaceIdx]);
					}
				}
			}
			if (GeometryGroupGuidsLocal.Num() && NumGuidHit == 0)
			{
				UE_LOGF(LogMeshBindings, Error,
					"GeometryGroupGuids contains %d guids but none was matched (empty guids are ignored).",
					GeometryGroupGuidsLocal.Num());
				return;
			}

			// Generate bindings per LOD via the shared utility.
			TArray<TArray<FIntVector4>> Parents; Parents.SetNum(RenderLODs.Num());
			TArray<TArray<FVector4f>> Weights;	 Weights.SetNum(RenderLODs.Num());
			TArray<TArray<FVector3f>> Offsets;	 Offsets.SetNum(RenderLODs.Num());
			TArray<TArray<float>> Masks;		 Masks.SetNum(RenderLODs.Num());
			TArray<int32> LOD0Orphans;
			const TConstArrayView<FVector3f> SimVertices(Vertex->GetConstArray());

			for (int32 LOD = 0; LOD < RenderLODs.Num(); ++LOD)
			{
				const int32 NumVerts = RenderLODs[LOD].Vertices.Num();
				if (SkeletalMeshLODList.Num() && !SkeletalMeshLODList.Contains(LOD))
				{
					// Leave default (unbound, skinned) bindings for skipped LODs.
					Parents[LOD].Init(FIntVector4(INDEX_NONE), NumVerts);
					Weights[LOD].Init(FVector4f(0.f), NumVerts);
					Offsets[LOD].Init(FVector3f(0.f), NumVerts);
					Masks[LOD].Init(0.f, NumVerts);
					continue;
				}

				ChaosFlesh::FTetSurfaceBindingsParams BindParams;
				BindParams.SimVertices = SimVertices;
				BindParams.Tetrahedra = SelectedTets;
				BindParams.SurfaceTriangles = SelectedTriangles;
				BindParams.RenderVertices = RenderLODs[LOD].Vertices;
				BindParams.RenderNeighborNodes = &RenderLODs[LOD].NeighborNodes;
				BindParams.bDoSurfaceProjection = bDoSurfaceProjection;
				BindParams.bDoOrphanReparenting = bDoOrphanReparenting;
				BindParams.SurfaceProjectionSearchRadius = SurfaceProjectionSearchRadius;

				ChaosFlesh::FTetSurfaceBindingsResult BindResult;
				ChaosFlesh::GenerateTetAndSurfaceBindings(BindParams, BindResult);

				Parents[LOD] = MoveTemp(BindResult.Parents);
				Weights[LOD] = MoveTemp(BindResult.Weights);
				Offsets[LOD] = MoveTemp(BindResult.Offsets);
				Masks[LOD] = MoveTemp(BindResult.Masks);
				if (LOD == 0)
				{
					LOD0Orphans = MoveTemp(BindResult.InitialOrphans);
				}

				UE_LOGF(LogMeshBindings, Display,
					"'%ls' - Generated mesh bindings for '%ls' LOD %d - render verts: %d, in tets: %d, on surface: %d, reparented: %d, orphaned: %d",
					*GetName().ToString(), *MeshId, LOD,
					NumVerts, BindResult.NumTetHits, BindResult.NumTriHits, BindResult.NumAdoptions, BindResult.NumOrphans);
				if (BindResult.NumOrphans > 0)
				{
					Context.Warning(FString::Printf(TEXT("GenerateSurfaceBindings Node: There are %d orphans."), BindResult.NumOrphans), this, Out);
				}
			}

			// Stash bindings in the geometry collection.
			GeometryCollection::Facades::FTetrahedralBindings TetBindings(*InCollection);
			TetBindings.DefineSchema();
			FName MeshName(*MeshId, MeshId.Len());
			for (int32 LOD = 0; LOD < RenderLODs.Num(); ++LOD)
			{
				TetBindings.AddBindingsGroup(/*TetMeshIdx = */ 0, MeshName, LOD);
				TetBindings.SetBindingsData(Parents[LOD], Weights[LOD], Offsets[LOD], Masks[LOD]);
			}

			// Write debug DynamicMesh (LOD 0): green = in tet, blue = on surface, red = orphan, +red if was orphan.
			if (RenderLODs.Num())
			{
				OutSKMDynamicMesh3.EnableAttributes();
				OutSKMDynamicMesh3.EnableVertexColors(FVector3f(1, 0, 0));
				TBitArray<> WasOrphan(false, RenderLODs[0].Vertices.Num());
				for (int32 OrphanIdx : LOD0Orphans)
				{
					WasOrphan[OrphanIdx] = true;
				}
				for (int32 VertexIndex = 0; VertexIndex < RenderLODs[0].Vertices.Num(); ++VertexIndex)
				{
					FVertexInfo VertexInfo;
					VertexInfo.Position = DoubleVert(RenderLODs[0].Vertices[VertexIndex]);
					VertexInfo.bHaveC = true;
					if (Parents[0][VertexIndex][0] == INDEX_NONE)
					{
						VertexInfo.Color = FVector3f(1, 0, 0); // red if orphan
					}
					else
					{
						VertexInfo.Color = (Parents[0][VertexIndex][3] == INDEX_NONE) ? FVector3f(0, 0, 1) : FVector3f(0, 1, 0); // blue surface, green tet
						if (WasOrphan[VertexIndex])
						{
							VertexInfo.Color += FVector3f(1, 0, 0); // add red if was orphan
						}
					}
					OutSKMDynamicMesh3.AppendVertex(VertexInfo);
				}

				for (int32 TriangleIndex = 0; TriangleIndex < RenderLODs[0].Triangles.Num(); ++TriangleIndex)
				{
					OutSKMDynamicMesh3.AppendTriangle(FIndex3i(
						RenderLODs[0].Triangles[TriangleIndex][0],
						RenderLODs[0].Triangles[TriangleIndex][1],
						RenderLODs[0].Triangles[TriangleIndex][2]));
				}

				OutSKMDynamicMesh3.EnableVertexNormals(FVector3f(1, 0, 0));
				FMeshNormals MeshNormals(&OutSKMDynamicMesh3);
				MeshNormals.ComputeVertexNormals();
				for (int32 VertexIndex = 0; VertexIndex < RenderLODs[0].Vertices.Num(); ++VertexIndex)
				{
					OutSKMDynamicMesh3.SetVertexNormal(VertexIndex, FloatVert(MeshNormals[VertexIndex]));
				}
			}
		}
		SetValue<const FManagedArrayCollection&>(Context, *InCollection, &Collection);
		SetValue(Context, OutSKMDynamicMesh, &SKMDynamicMesh);
	}
}
