// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosFlesh/TetAndSurfaceBindings.h"

#include "Chaos/BoundingVolumeHierarchy.h"
#include "Chaos/HierarchicalSpatialHash.h"
#include "Chaos/Tetrahedron.h"
#include "Chaos/TriangleCollisionPoint.h"
#include "Chaos/TriangleMesh.h"

DEFINE_LOG_CATEGORY_STATIC(LogTetSurfaceBindings, Log, All);

namespace ChaosFlesh
{
	void GenerateTetAndSurfaceBindings(const FTetSurfaceBindingsParams& Params, FTetSurfaceBindingsResult& Result)
	{
		auto TVec3Vert = [](const FVector3f& V) { return Chaos::TVec3<Chaos::FRealDouble>(V.X, V.Y, V.Z); };

		const TConstArrayView<FVector3f>& Vertex = Params.SimVertices;
		const TConstArrayView<FIntVector4>& Tetrahedra = Params.Tetrahedra;
		const TConstArrayView<FVector3f>& RenderVertices = Params.RenderVertices;
		const int32 NumRenderVertices = RenderVertices.Num();
		const bool bDoSurfaceProjection = Params.bDoSurfaceProjection && Params.SurfaceTriangles.Num() > 0;

		Result.Parents.Init(FIntVector4(INDEX_NONE), NumRenderVertices);
		Result.Weights.Init(FVector4f(0.f), NumRenderVertices);
		Result.Offsets.Init(FVector3f(0.f), NumRenderVertices);
		Result.Masks.Init(0.f, NumRenderVertices); // 0 = render vertex is skinned, not simulated
		if (NumRenderVertices == 0)
		{
			return;
		}

		// Build tetrahedra and a BVH for the interior point tests.
		TArray<Chaos::TTetrahedron<Chaos::FReal>> Tets;
		Tets.Reserve(Tetrahedra.Num());
		for (const FIntVector4& Tet : Tetrahedra)
		{
			Tets.Add(Chaos::TTetrahedron<Chaos::FReal>(Vertex[Tet[0]], Vertex[Tet[1]], Vertex[Tet[2]], Vertex[Tet[3]]));
		}

		// Per-sim-vertex list of incident (local) tet indices, used by orphan reparenting (rebuilt locally so this is collection-agnostic).
		TArray<TArray<int32>> IncidentTets;
		if (Params.bDoOrphanReparenting && Tets.Num() > 0)
		{
			IncidentTets.SetNum(Vertex.Num());
			for (int32 TetIdx = 0; TetIdx < Tetrahedra.Num(); ++TetIdx)
			{
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const int32 VertIdx = Tetrahedra[TetIdx][Corner];
					if (IncidentTets.IsValidIndex(VertIdx))
					{
						IncidentTets[VertIdx].AddUnique(TetIdx);
					}
				}
			}
		}

		// Surface triangle mesh and acceleration structures for the projection fallback.
		TArray<FIntVector> Triangles(Params.SurfaceTriangles);
		Chaos::FTriangleMesh SurfaceMesh;
		Chaos::FTriangleMesh::TBVHType<Chaos::FRealDouble> SurfaceBVH;
		TArray<Chaos::FVec3> VertexD;
		TConstArrayView<Chaos::TVec3<Chaos::FRealDouble>> VertexDView(VertexD);
		Chaos::THierarchicalSpatialHash<int32, Chaos::FRealDouble> SpatialHash;
		if (bDoSurfaceProjection)
		{
			// Todo(Chaosflesh): refactor reinterpret_cast in case the memory layout of the vector types is not the same.
			SurfaceMesh.Init(reinterpret_cast<const TArray<Chaos::TVec3<int32>>&>(Triangles), 0, -1, false);
			VertexD.SetNumUninitialized(Vertex.Num());
			for (int32 i = 0; i < VertexD.Num(); ++i)
			{
				VertexD[i] = Chaos::FVec3(Vertex[i][0], Vertex[i][1], Vertex[i][2]);
			}
			VertexDView = TConstArrayView<Chaos::TVec3<Chaos::FRealDouble>>(VertexD);
			SurfaceMesh.BuildBVH(VertexDView, SurfaceBVH);
			SurfaceMesh.BuildSpatialHash(VertexDView, SpatialHash, Chaos::FRealDouble(Params.SurfaceProjectionSearchRadius));
		}

		Chaos::TBoundingVolumeHierarchy<TArray<Chaos::TTetrahedron<Chaos::FReal>*>, TArray<int32>, Chaos::FReal, 3>* TetBVHPtr = nullptr;
		TArray<Chaos::TTetrahedron<Chaos::FReal>*> BVHTetPtrs;
		TUniquePtr<Chaos::TBoundingVolumeHierarchy<TArray<Chaos::TTetrahedron<Chaos::FReal>*>, TArray<int32>, Chaos::FReal, 3>> TetBVH;
		if (Tets.Num() > 0)
		{
			BVHTetPtrs.SetNumUninitialized(Tets.Num());
			for (int32 TetIdx = 0; TetIdx < Tets.Num(); ++TetIdx)
			{
				BVHTetPtrs[TetIdx] = &Tets[TetIdx];
			}
			TetBVH = MakeUnique<Chaos::TBoundingVolumeHierarchy<TArray<Chaos::TTetrahedron<Chaos::FReal>*>, TArray<int32>, Chaos::FReal, 3>>(BVHTetPtrs);
			TetBVHPtr = TetBVH.Get();
		}

		// Tet-interior, then surface-projection, collecting any orphans.
		TArray<int32> Orphans;
		TArray<int32> TetIntersections;
		TetIntersections.Reserve(64);
		for (int32 i = 0; i < NumRenderVertices; ++i)
		{
			const FVector3f& Pos = RenderVertices[i];
			bool bBound = false;

			if (TetBVHPtr)
			{
				const Chaos::TVec3<Chaos::FReal> PosD(Pos[0], Pos[1], Pos[2]);
				TetIntersections = TetBVHPtr->FindAllIntersections(PosD);
				for (int32 j = 0; j < TetIntersections.Num(); ++j)
				{
					const int32 TetIdx = TetIntersections[j];
					if (!Tets[TetIdx].Outside(Pos, 0.f)) // includes boundary
					{
						const Chaos::TVector<Chaos::FReal, 4> W = Tets[TetIdx].GetBarycentricCoordinates(Pos);
						const FIntVector4& Tet = Tetrahedra[TetIdx];
						const FVector3f EmbeddedPos =
							Vertex[Tet[0]] * W[0] + Vertex[Tet[1]] * W[1] + Vertex[Tet[2]] * W[2] + Vertex[Tet[3]] * W[3];
						if ((Pos - EmbeddedPos).SquaredLength() < UE_SMALL_NUMBER)
						{
							Result.NumTetHits++;
							Result.Parents[i] = Tet;
							Result.Weights[i] = FVector4f(W[0], W[1], W[2], W[3]);
							Result.Offsets[i] = FVector3f(0.f);
							Result.Masks[i] = 1.f; // simulated
							bBound = true;
							break;
						}
						else
						{
							Result.NumTetNotCollocated++;
						}
					}
				}
			}

			if (!bBound && bDoSurfaceProjection)
			{
				TArray<Chaos::TTriangleCollisionPoint<Chaos::FRealDouble>> ProjResult;
				if (SurfaceMesh.PointClosestTriangleQuery(SpatialHash, VertexDView, i, TVec3Vert(Pos),
					Chaos::FRealDouble(Params.SurfaceProjectionSearchRadius), Chaos::FRealDouble(Params.SurfaceProjectionSearchRadius),
					[](const int32 PointIndex, const int32 TriangleIndex) -> bool { return true; },
					ProjResult) && ProjResult.Num() > 0)
				{
					const Chaos::TTriangleCollisionPoint<Chaos::FRealDouble>& CollisionPoint = ProjResult[0];
					const FIntVector& Tri = Triangles[CollisionPoint.Indices[1]];
					Result.NumTriHits++;
					Result.Parents[i] = FIntVector4(Tri[0], Tri[1], Tri[2], INDEX_NONE);
					Result.Weights[i] = FVector4f(CollisionPoint.Bary[1], CollisionPoint.Bary[2], CollisionPoint.Bary[3], 0.f);
					const FVector3f EmbeddedPos =
						Result.Weights[i][0] * Vertex[Tri[0]] + Result.Weights[i][1] * Vertex[Tri[1]] + Result.Weights[i][2] * Vertex[Tri[2]];
					Result.Offsets[i] = EmbeddedPos - Pos;
					Result.Masks[i] = 1.f; // simulated
					bBound = true;
				}
			}

			if (!bBound)
			{
				Orphans.Add(i);
			}
		}

		Result.InitialOrphans = Orphans;

		// Advancing-front orphan reparenting: adopt orphans from neighbors' parent tets (no-op when there are no tets, e.g. cloth).
		const TArray<TArray<uint32>>* NeighborNodes = Params.RenderNeighborNodes;
		if (Params.bDoOrphanReparenting && NeighborNodes && Tets.Num() > 0)
		{
			TBitArray<> IsOrphan(false, NumRenderVertices);
			while (Orphans.Num())
			{
				for (int32 Orphan : Orphans)
				{
					IsOrphan[Orphan] = true;
				}
				// Pick the orphan with the fewest orphan neighbors and the most non-orphan neighbors.
				int32 Orphan = INDEX_NONE;
				int32 NumOrphanNeighbors = TNumericLimits<int32>::Max();
				int32 NumNonOrphanNeighbors = 0;
				for (int32 CurrOrphan : Orphans)
				{
					if (!NeighborNodes->IsValidIndex(CurrOrphan))
					{
						continue;
					}
					const TArray<uint32>& Neighbors = (*NeighborNodes)[CurrOrphan];
					int32 OrphanCount = 0;
					int32 NonOrphanCount = 0;
					for (uint32 Neighbor : Neighbors)
					{
						IsOrphan[Neighbor] ? ++OrphanCount : ++NonOrphanCount;
					}
					if (OrphanCount <= NumOrphanNeighbors && NonOrphanCount > NumNonOrphanNeighbors)
					{
						Orphan = CurrOrphan;
						NumOrphanNeighbors = OrphanCount;
						NumNonOrphanNeighbors = NonOrphanCount;
					}
				}
				if (Orphan == INDEX_NONE)
				{
					break; // only orphans with no usable neighbors remain
				}

				const FVector3f& Pos = RenderVertices[Orphan];
				const Chaos::TVec3<Chaos::FReal> PosD(Pos[0], Pos[1], Pos[2]);
				Chaos::FReal CurrDist = TNumericLimits<Chaos::FReal>::Max();
				bool bFoundBinding = false;
				for (uint32 Neighbor : (*NeighborNodes)[Orphan])
				{
					if (IsOrphan[Neighbor])
					{
						continue;
					}
					const FIntVector4& P = Result.Parents[Neighbor];
					for (int32 j = 0; j < 4; ++j)
					{
						const int32 ParentIdx = P[j];
						if (!IncidentTets.IsValidIndex(ParentIdx))
						{
							continue;
						}
						for (int32 TetIdx : IncidentTets[ParentIdx])
						{
							const Chaos::FTetrahedron& Tet = Tets[TetIdx];
							Chaos::TVec4<Chaos::FReal> W;
							const Chaos::TVec3<Chaos::FReal> EmbeddedPos = Tet.FindClosestPointAndBary(PosD, W, 0);
							const Chaos::TVec3<Chaos::FReal> O = EmbeddedPos - PosD;
							const Chaos::FReal Dist = O.SquaredLength();
							if (Dist < CurrDist)
							{
								CurrDist = Dist;
								Result.Parents[Orphan] = Tetrahedra[TetIdx];
								Result.Weights[Orphan] = FVector4f(W[0], W[1], W[2], W[3]);
								Result.Offsets[Orphan] = FVector3f(O[0], O[1], O[2]);
								Result.Masks[Orphan] = 1.f; // simulated
								bFoundBinding = true;
							}
						}
					}
				}

				IsOrphan[Orphan] = false;
				Orphans.Remove(Orphan);
				if (bFoundBinding)
				{
					Result.NumAdoptions++;
				}
			}
		}

		Result.NumOrphans = Orphans.Num();
	}
}
