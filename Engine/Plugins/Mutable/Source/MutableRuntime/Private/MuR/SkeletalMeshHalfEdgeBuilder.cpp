// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/SkeletalMeshHalfEdgeBuilder.h"

#include "MuR/MutableTrace.h"

#include "Algo/StableSort.h"
#include "Templates/TypeCompatibleBytes.h"


namespace SkeletalMeshHalfEdgeBuilderPrivate
{
	using namespace UE::Mutable::Private;

	/** Max number of triangles walked around a vertex. Same bound as RecomputeTangentsHalfEdgeGatherPass.usf. */
	constexpr int32 MaxFanIterations = 64;

	/** Buckets up to this size are sorted with an insertion sort. They usually have the half edges around a point. */
	constexpr int32 MaxInsertionSortBucketSize = 16;

	/**
	 * Hash of a position for the points table. -0.0 and +0.0 compare equal, so -0.0 hashes as +0.0. Done with integer
	 * operations, because fast math may remove a float addition of 0.
	 */
	FORCEINLINE uint32 HashPosition(const FVector3f& Position)
	{
		constexpr uint32 NegativeZero = 0x80000000u;
		const uint32 X = BitCast<uint32>(Position.X);
		const uint32 Y = BitCast<uint32>(Position.Y);
		const uint32 Z = BitCast<uint32>(Position.Z);

		const uint32 Hash =
			(X == NegativeZero ? 0u : X) * 0x8DA6B343u ^
			(Y == NegativeZero ? 0u : Y) * 0xD8163841u ^
			(Z == NegativeZero ? 0u : Z) * 0xCB1AB31Fu;
		return Hash * 0x9E3779B1u;
	}

	/** First edge of the triangle of the edge. */
	FORCEINLINE int32 TriangleBaseEdge(int32 Edge)
	{
		return Edge - static_cast<int32>(static_cast<uint32>(Edge) % 3u);
	}

	/** Edge that ends at the start of the edge, in the same triangle. */
	FORCEINLINE int32 PrevCornerEdge(int32 Edge)
	{
		const int32 BaseEdge = TriangleBaseEdge(Edge);
		return Edge == BaseEdge ? Edge + 2 : Edge - 1;
	}

	/** Triangles with coincident corners have no area and no meaningful connectivity. */
	FORCEINLINE bool IsValidTriangle(TConstArrayView<int32> CornerPoints, int32 TriangleEdge)
	{
		const int32 P0 = CornerPoints[TriangleEdge + 0];
		const int32 P1 = CornerPoints[TriangleEdge + 1];
		const int32 P2 = CornerPoints[TriangleEdge + 2];

		return (P0 != P1) & (P1 != P2) & (P0 != P2);
	}

	/** The vertices of a point have equal positions, so the position of its first vertex is the position of the point. */
	FORCEINLINE FVector3f GetTriangleNormal(TConstArrayView<FVector3f> Positions, TConstArrayView<int32> PointVertices, TConstArrayView<int32> CornerPoints, int32 TriangleEdge)
	{
		const FVector3f& P0 = Positions[PointVertices[CornerPoints[TriangleEdge + 0]]];
		const FVector3f& P1 = Positions[PointVertices[CornerPoints[TriangleEdge + 1]]];
		const FVector3f& P2 = Positions[PointVertices[CornerPoints[TriangleEdge + 2]]];

		return FVector3f::CrossProduct(P1 - P0, P2 - P0).GetSafeNormal();
	}

	FORCEINLINE bool IsPaired(TConstArrayView<int32> EdgeToTwinEdge, int32 Edge)
	{
		return EdgeToTwinEdge[Edge] != INDEX_NONE;
	}

	/** Edges with the same key join the same two points, so they have the opposite direction iff their start points differ. */
	FORCEINLINE bool IsOppositeEdge(TConstArrayView<int32> CornerPoints, int32 EdgeA, int32 EdgeB)
	{
		return CornerPoints[EdgeA] != CornerPoints[EdgeB];
	}

	/** Edges with the same key join the same two points, so their triangles have the same points iff the third points match. */
	FORCEINLINE bool IsSameTriangle(TConstArrayView<int32> CornerPoints, int32 EdgeA, int32 EdgeB)
	{
		return CornerPoints[PrevCornerEdge(EdgeA)] == CornerPoints[PrevCornerEdge(EdgeB)];
	}

	struct FBucketItem
	{
		int32 UpperPoint;
		int32 Edge;
	};

	/**
	 * Pairs the edges of a non-manifold run, more than two edges joining the same two points, in index order. Each edge is
	 * paired with the opposite edge whose triangle has the closest normal.
	 */
	void MatchNonManifoldRun(TConstArrayView<FBucketItem> Run, TConstArrayView<int32> CornerPoints, TConstArrayView<int32> PointVertices, TConstArrayView<FVector3f> Positions, int32 BaseEdge, TArrayView<int32> SectionEdgeToTwinEdge)
	{
		const int32 RunSize = Run.Num();
		for (int32 Item = 0; Item < RunSize; ++Item)
		{
			const int32 Edge = Run[Item].Edge;
			if (IsPaired(SectionEdgeToTwinEdge, Edge))
			{
				continue;
			}

			const FVector3f Normal = GetTriangleNormal(Positions, PointVertices, CornerPoints, TriangleBaseEdge(Edge));

			int32 BestEdge = INDEX_NONE;
			float BestDot = -UE_BIG_NUMBER;
			for (int32 OtherItem = Item + 1; OtherItem < RunSize; ++OtherItem)
			{
				const int32 OtherEdge = Run[OtherItem].Edge;
				const bool bPaired = IsPaired(SectionEdgeToTwinEdge, OtherEdge);
				const bool bOpposite = IsOppositeEdge(CornerPoints, Edge, OtherEdge);
				const bool bSameTriangle = IsSameTriangle(CornerPoints, Edge, OtherEdge);
				if (bPaired | !bOpposite | bSameTriangle)
				{
					continue;
				}

				const float Dot = FVector3f::DotProduct(Normal, GetTriangleNormal(Positions, PointVertices, CornerPoints, TriangleBaseEdge(OtherEdge)));
				if (Dot > BestDot)
				{
					BestDot = Dot;
					BestEdge = OtherEdge;
				}
			}

			if (BestEdge != INDEX_NONE)
			{
				SectionEdgeToTwinEdge[Edge] = BestEdge + BaseEdge;
				SectionEdgeToTwinEdge[BestEdge] = Edge + BaseEdge;
			}
		}
	}

	/** Typed arrays carved out of a single allocation, so a section allocates its temporary data once. */
	class FSectionScratch
	{
	public:
		explicit FSectionScratch(SIZE_T Size)
		{
			Memory.SetNumUninitialized(static_cast<int64>(Size));
		}

		template<typename ElementType>
		TArrayView<ElementType> Allocate(int32 Num)
		{
			Offset = Align(Offset, alignof(ElementType));
			check(Offset + Num * sizeof(ElementType) <= static_cast<SIZE_T>(Memory.Num()));

			TArrayView<ElementType> Result(reinterpret_cast<ElementType*>(Memory.GetData() + Offset), Num);
			Offset += Num * sizeof(ElementType);
			return Result;
		}

		/** Allocations made after the mark are released together by Rewind, and their memory is reused. */
		SIZE_T GetMark() const
		{
			return Offset;
		}

		void Rewind(SIZE_T Mark)
		{
			check(Mark <= Offset);
			Offset = Mark;
		}

	private:
		TArray64<uint8> Memory;
		SIZE_T Offset = 0;
	};

	/**
	 * Finds the twin edges of the valid triangles of a section. Edges are grouped in runs of edges joining the same two points,
	 * in index order. Edges are scattered in index order to a bucket per lowest point, a counting sort, and each bucket is
	 * stable sorted by the highest point. Buckets are small, about the number of half edges around a point, so this is cheaper
	 * than sorting the full undirected edge keys.
	 */
	void PairTwinEdges(FSectionScratch& Scratch, TConstArrayView<int32> CornerPoints, TConstArrayView<int32> PointVertices, TConstArrayView<FVector3f> Positions, int32 NumPoints, int32 BaseEdge, TArrayView<int32> SectionEdgeToTwinEdge)
	{
		MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_PairTwinEdges);

		const int32 NumEdges = CornerPoints.Num();

		// Counted at Point + 1 and prefix summed, so it holds the begin of each bucket. Scattering moves each entry to the end
		// of its bucket, which is the begin of the next one.
		const TArrayView<int32> BucketOffsets = Scratch.Allocate<int32>(NumPoints + 1);
		FMemory::Memzero(BucketOffsets.GetData(), (NumPoints + 1) * sizeof(int32));

		{
			MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_PairTwinEdges_CountBuckets);

			for (int32 TriangleEdge = 0; TriangleEdge < NumEdges; TriangleEdge += 3)
			{
				if (!IsValidTriangle(CornerPoints, TriangleEdge))
				{
					continue;
				}

				const int32 P0 = CornerPoints[TriangleEdge + 0];
				const int32 P1 = CornerPoints[TriangleEdge + 1];
				const int32 P2 = CornerPoints[TriangleEdge + 2];

				++BucketOffsets[FMath::Min(P0, P1) + 1];
				++BucketOffsets[FMath::Min(P1, P2) + 1];
				++BucketOffsets[FMath::Min(P2, P0) + 1];
			}

			for (int32 Point = 1; Point <= NumPoints; ++Point)
			{
				BucketOffsets[Point] += BucketOffsets[Point - 1];
			}
		}

		const TArrayView<FBucketItem> Items = Scratch.Allocate<FBucketItem>(BucketOffsets[NumPoints]);

		{
			MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_PairTwinEdges_Scatter);

			for (int32 TriangleEdge = 0; TriangleEdge < NumEdges; TriangleEdge += 3)
			{
				if (!IsValidTriangle(CornerPoints, TriangleEdge))
				{
					continue;
				}

				const int32 P0 = CornerPoints[TriangleEdge + 0];
				const int32 P1 = CornerPoints[TriangleEdge + 1];
				const int32 P2 = CornerPoints[TriangleEdge + 2];

				Items[BucketOffsets[FMath::Min(P0, P1)]++] = FBucketItem{ .UpperPoint = FMath::Max(P0, P1), .Edge = TriangleEdge + 0 };
				Items[BucketOffsets[FMath::Min(P1, P2)]++] = FBucketItem{ .UpperPoint = FMath::Max(P1, P2), .Edge = TriangleEdge + 1 };
				Items[BucketOffsets[FMath::Min(P2, P0)]++] = FBucketItem{ .UpperPoint = FMath::Max(P2, P0), .Edge = TriangleEdge + 2 };
			}
		}

		MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_PairTwinEdges_MatchRuns);

		// After the scatter, each offset is the end of its bucket.
		int32 BucketBegin = 0;
		for (int32 Point = 0; Point < NumPoints; ++Point)
		{
			const int32 BucketEnd = BucketOffsets[Point];
			const int32 BucketSize = BucketEnd - BucketBegin;
			const TArrayView<FBucketItem> Bucket = Items.Slice(BucketBegin, BucketSize);
			BucketBegin = BucketEnd;

			if (BucketSize < 2)
			{
				continue;
			}

			// Stable sorts, so the edges of a run stay in index order.
			if (BucketSize <= MaxInsertionSortBucketSize)
			{
				for (int32 Item = 1; Item < BucketSize; ++Item)
				{
					const FBucketItem Current = Bucket[Item];

					int32 Destination = Item;
					for (; Destination > 0; --Destination)
					{
						if (Bucket[Destination - 1].UpperPoint <= Current.UpperPoint)
						{
							break;
						}

						Bucket[Destination] = Bucket[Destination - 1];
					}

					Bucket[Destination] = Current;
				}
			}
			else
			{
				Algo::StableSortBy(Bucket, &FBucketItem::UpperPoint);
			}

			for (int32 RunBegin = 0; RunBegin < BucketSize;)
			{
				int32 RunEnd = RunBegin + 1;
				for (; RunEnd < BucketSize; ++RunEnd)
				{
					if (Bucket[RunEnd].UpperPoint != Bucket[RunBegin].UpperPoint)
					{
						break;
					}
				}

				// Runs are the edges joining the same two points, in index order. Edges are section local, twins are written as LOD
				// global edges, offset by BaseEdge.
				const int32 RunSize = RunEnd - RunBegin;
				if (RunSize == 2)
				{
					const int32 EdgeA = Bucket[RunBegin].Edge;
					const int32 EdgeB = Bucket[RunBegin + 1].Edge;

					// Edges with the same direction come from flipped neighbours. The gather walk can't cross them.
					// Mirrored duplicate triangles are the two sides of double sided geometry, not neighbours.
					if (IsOppositeEdge(CornerPoints, EdgeA, EdgeB) && !IsSameTriangle(CornerPoints, EdgeA, EdgeB))
					{
						SectionEdgeToTwinEdge[EdgeA] = EdgeB + BaseEdge;
						SectionEdgeToTwinEdge[EdgeB] = EdgeA + BaseEdge;
					}
				}
				else if (RunSize > 2)
				{
					MatchNonManifoldRun(Bucket.Slice(RunBegin, RunSize), CornerPoints, PointVertices, Positions, BaseEdge, SectionEdgeToTwinEdge);
				}

				RunBegin = RunEnd;
			}
		}
	}

	/**
	 * Slots of the points table of a section, a power of two at least 1.5 times the number of vertices. A section without
	 * duplicates inserts every vertex, so sizing by vertices keeps the table at most two thirds full whatever the mesh.
	 * Linear probing degrades fast near full, about 2 probes per vertex at 2/3 but 5.5 at 0.9, and each probe on an occupied
	 * slot reads the position of its vertex, often a cache miss. The table must always have an empty slot, otherwise the probe
	 * loop never ends.
	 */
	FORCEINLINE uint32 GetPointsTableSize(int32 NumVertices)
	{
		return 1u << FMath::Max<uint32>(FMath::CeilLogTwo(static_cast<uint32>(NumVertices) + static_cast<uint32>(NumVertices) / 2), 4u);
	}

	/**
	 * Merges the vertices of a section with equal positions into points, with an open addressing table of the first vertex of
	 * each point. Points are numbered in the order of their first vertex, so they do not depend on the hash. Same points as
	 * the engine half edge builder, which pairs edges by their positions, except that -0.0 and +0.0 are always the same point.
	 * @param HashTable - Memory for the table, GetPointsTableSize slots.
	 * @param OutVertexPoints - Point of each vertex.
	 * @param OutPointVertices - First vertex of each point. Must have room for one per vertex.
	 * @return The number of points.
	 */
	int32 FindVertexPoints(TConstArrayView<FVector3f> Positions, TArrayView<int32> HashTable, TArrayView<int32> OutVertexPoints, TArrayView<int32> OutPointVertices)
	{
		MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_Section_HashVertices);

		const uint32 HashSize = static_cast<uint32>(HashTable.Num());
		check(FMath::IsPowerOfTwo(HashSize));
		const uint32 HashShift = 32u - FMath::FloorLog2(HashSize);
		check(HashShift < 32u);
		const uint32 HashMask = HashSize - 1;

		FMemory::Memset(HashTable.GetData(), 0xFF, HashSize * sizeof(int32));

		int32 NumPoints = 0;
		for (int32 Vertex = 0; Vertex < Positions.Num(); ++Vertex)
		{
			const FVector3f Position = Positions[Vertex];

			for (uint32 Slot = HashPosition(Position) >> HashShift;; Slot = (Slot + 1) & HashMask)
			{
				const int32 FirstVertex = HashTable[Slot];
				if (FirstVertex == INDEX_NONE)
				{
					HashTable[Slot] = Vertex;
					OutPointVertices[NumPoints] = Vertex;
					OutVertexPoints[Vertex] = NumPoints++;

					break;
				}

				if (Positions[FirstVertex] == Position)
				{
					OutVertexPoints[Vertex] = OutVertexPoints[FirstVertex];

					break;
				}
			}
		}

		return NumPoints;
	}

	/**
	 * Point of each triangle corner, to avoid the double indirection in the loops that use them. Also sets the head edge of
	 * each vertex to its first edge in index order,
	 *
	 * @return false if an index is outside the section vertices.
	 */
	template<typename IndexType>
	FORCEINLINE bool FillCorners(
		TConstArrayView<IndexType> Indices,
		uint32 SourceBaseVertex,
		TConstArrayView<int32> VertexPoints,
		TArrayView<int32> OutCornerPoints,
		TArrayView<int32> OutVertexToEdge)
	{
		MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_Section_Corners);

		const int32 NumEdges = Indices.Num();
		const uint32 NumVertices = static_cast<uint32>(VertexPoints.Num());

		for (int32 TriangleEdge = 0; TriangleEdge < NumEdges; TriangleEdge += 3)
		{
			const uint32 V0 = static_cast<uint32>(Indices[TriangleEdge + 0]) - SourceBaseVertex;
			const uint32 V1 = static_cast<uint32>(Indices[TriangleEdge + 1]) - SourceBaseVertex;
			const uint32 V2 = static_cast<uint32>(Indices[TriangleEdge + 2]) - SourceBaseVertex;

			if ((V0 >= NumVertices) | (V1 >= NumVertices) | (V2 >= NumVertices))
			{
				return false;
			}

			OutCornerPoints[TriangleEdge + 0] = VertexPoints[V0];
			OutCornerPoints[TriangleEdge + 1] = VertexPoints[V1];
			OutCornerPoints[TriangleEdge + 2] = VertexPoints[V2];

			if (!IsValidTriangle(OutCornerPoints, TriangleEdge))
			{
				continue;
			}

			OutVertexToEdge[V0] = OutVertexToEdge[V0] != INDEX_NONE ? OutVertexToEdge[V0] : TriangleEdge + 0;
			OutVertexToEdge[V1] = OutVertexToEdge[V1] != INDEX_NONE ? OutVertexToEdge[V1] : TriangleEdge + 1;
			OutVertexToEdge[V2] = OutVertexToEdge[V2] != INDEX_NONE ? OutVertexToEdge[V2] : TriangleEdge + 2;
		}

		return true;
	}

	/**
	 * Replaces the first edge of each vertex with the head edge of its fan. Walks backwards around the vertex position until a
	 * border is found. Twins of edges ending at the vertex start at the vertex position, so the walk also crosses UV seams.
	 * Closed or too long fans keep the start edge.
	 * @param EdgeToTwinEdge - LOD global twin of each edge of the section.
	 * @param BaseEdge - First edge of the section in the LOD.
	 * @param InOutVertexToEdge - Section local first edge of each vertex, INDEX_NONE if it has none. LOD global head edge on return.
	 */
	void WalkHeadEdges(FSectionScratch& Scratch, TConstArrayView<int32> EdgeToTwinEdge, int32 BaseEdge, TArrayView<int32> InOutVertexToEdge)
	{
		MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_Section_WalkHeadEdges);

		const int32 NumVertices = InOutVertexToEdge.Num();
		const int32 NumEdges = EdgeToTwinEdge.Num();

		// Result of a previous walk that visited the edge. The vertices at a position share its fan, so each fan is walked once
		// instead of once per vertex, which matters for hard edges where every face has its own vertices.
		constexpr int32 UnknownFan = INDEX_NONE;
		constexpr int32 ClosedFan = -2;

		const TArrayView<int32> FanHeads = Scratch.Allocate<int32>(NumEdges);
		FMemory::Memset(FanHeads.GetData(), 0xFF, NumEdges * sizeof(int32));
		static_assert(UnknownFan == -1);

		int32 FanEdges[MaxFanIterations];

		for (int32 Vertex = 0; Vertex < NumVertices; ++Vertex)
		{
			const int32 StartEdge = InOutVertexToEdge[Vertex];
			if (StartEdge == INDEX_NONE)
			{
				continue;
			}

			int32 FanHead = FanHeads[StartEdge];
			if (FanHead == UnknownFan)
			{
				int32 NumFanEdges = 0;
				for (int32 Edge = StartEdge; NumFanEdges < MaxFanIterations;)
				{
					FanEdges[NumFanEdges++] = Edge;

					const int32 GlobalTwinEdge = EdgeToTwinEdge[PrevCornerEdge(Edge)];
					if (GlobalTwinEdge == INDEX_NONE)
					{
						FanHead = Edge;
						break;
					}

					const int32 TwinEdge = GlobalTwinEdge - BaseEdge;
					if (TwinEdge == StartEdge)
					{
						FanHead = ClosedFan;
						break;
					}

					Edge = TwinEdge;
				}

				// Walks from the visited edges end the same way, in fewer steps. A walk cut by MaxFanIterations depends on
				// where it starts, so it is not shared.
				if (FanHead != UnknownFan)
				{
					for (const int32 FanEdge : MakeArrayView(FanEdges, NumFanEdges))
					{
						FanHeads[FanEdge] = FanHead;
					}
				}
			}

			const int32 HeadEdge = FanHead >= 0 ? FanHead : StartEdge;
			InOutVertexToEdge[Vertex] = HeadEdge + BaseEdge;
		}
	}
}


namespace UE::Mutable::Private::SkeletalMeshHalfEdgeBuilder
{
	bool BuildHalfEdges(
		TConstArrayView<FVector3f> Positions,
		const FSectionIndices& Indices,
		uint32 SourceBaseVertex,
		uint32 BaseEdge,
		TArrayView<int32> OutVertexToEdge,
		TArrayView<int32> OutEdgeToTwinEdge)
	{
		using namespace SkeletalMeshHalfEdgeBuilderPrivate;

		MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_Section);

		const int32 NumVertices = Positions.Num();
		const int32 NumEdges = GetNumIndices(Indices);
		check(NumEdges % 3 == 0 && OutVertexToEdge.Num() == NumVertices && OutEdgeToTwinEdge.Num() == NumEdges);

		// No head edges or twins until they are found.
		FMemory::Memset(OutVertexToEdge.GetData(), 0xFF, NumVertices * sizeof(int32));
		FMemory::Memset(OutEdgeToTwinEdge.GetData(), 0xFF, NumEdges * sizeof(int32));

		// Must cover the Allocate calls below and in PairTwinEdges: the point of each vertex and the first vertex of each point,
		// then the larger of the points table and the edge arrays, which reuse its memory. The bucket offsets are sized by the
		// points, at most one per vertex. WalkHeadEdges allocates after everything is released, and needs less. Each array may
		// need up to 16 bytes of alignment padding.
		constexpr int32 NumScratchArrays = 7;
		const SIZE_T PointsTableSize = static_cast<SIZE_T>(GetPointsTableSize(NumVertices)) * sizeof(int32);
		const SIZE_T EdgeSize =
			static_cast<SIZE_T>(NumEdges) * (sizeof(int32) + sizeof(FBucketItem)) +
			(static_cast<SIZE_T>(NumVertices) + 1) * sizeof(int32);

		FSectionScratch Scratch(static_cast<SIZE_T>(NumVertices) * sizeof(int32) * 2 + FMath::Max(PointsTableSize, EdgeSize) + NumScratchArrays * 16);

		const TArrayView<int32> VertexPoints = Scratch.Allocate<int32>(NumVertices);
		const TArrayView<int32> PointVertices = Scratch.Allocate<int32>(NumVertices);

		// Released before the edge arrays are allocated, so they reuse its memory, which is already paged in.
		const SIZE_T PointsTableMark = Scratch.GetMark();
		const TArrayView<int32> PointsTable = Scratch.Allocate<int32>(static_cast<int32>(GetPointsTableSize(NumVertices)));
		const int32 NumPoints = FindVertexPoints(Positions, PointsTable, VertexPoints, PointVertices);
		Scratch.Rewind(PointsTableMark);

		const TArrayView<int32> CornerPoints = Scratch.Allocate<int32>(NumEdges);

		// The indices are only read here. The rest of the build doesn't depend on their size.
		const bool bValidIndices = Indices.IsType<TConstArrayView<uint16>>()
			? FillCorners(Indices.Get<TConstArrayView<uint16>>(), SourceBaseVertex, VertexPoints, CornerPoints, OutVertexToEdge)
			: FillCorners(Indices.Get<TConstArrayView<uint32>>(), SourceBaseVertex, VertexPoints, CornerPoints, OutVertexToEdge);

		if (!bValidIndices)
		{
			return false;
		}

		// Indexed by section local edges, holds LOD global twins.
		PairTwinEdges(Scratch, CornerPoints, PointVertices, Positions, NumPoints, static_cast<int32>(BaseEdge), OutEdgeToTwinEdge);

		// Only the outputs are read from here, so the head edge walk reuses all the scratch memory.
		Scratch.Rewind(0);

		WalkHeadEdges(Scratch, OutEdgeToTwinEdge, static_cast<int32>(BaseEdge), OutVertexToEdge);

		return true;
	}
}
