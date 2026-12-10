// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoPolygon.h"
#include "BoxTypes.h"
#include "CompGeom/ExactPredicates.h"
#include "ConstrainedDelaunay2.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Curve/PolygonIntersectionUtils.h"
#include "DoodleLog.h"
#include "IndexTypes.h"
#include "Math/IntPoint.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Polygon2.h"
#include "Templates/Function.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Finds the vertices near a box quickly, by putting them in the cells of a grid */
class FVertexGrid
{
public:
	explicit FVertexGrid(TConstArrayView<FVector2d> InVertices)
	{
		Geometry::FAxisAlignedBox2d Bounds = Geometry::FAxisAlignedBox2d::Empty();
		for (const FVector2d& Vertex : InVertices)
		{
			Bounds.Contain(Vertex);
		}

		// Sized for about one vertex per cell
		Origin = Bounds.Min;
		Extent = Bounds.MaxDim();
		CellSize = FMath::Max(Extent / FMath::Max(1.0, FMath::Sqrt(static_cast<double>(InVertices.Num()))), UE_DOUBLE_SMALL_NUMBER);

		for (int32 VertexIndex = 0; VertexIndex < InVertices.Num(); ++VertexIndex)
		{
			Cells.FindOrAdd(GetCell(InVertices[VertexIndex])).Add(VertexIndex);
		}
	}

	/** Largest dimension of the box bounding every vertex */
	double GetExtent() const
	{
		return Extent;
	}

	/** Calls the given function for each vertex that may lie in the box. Some lie just outside it, so callers still test each one. */
	void ForEachVertexInBox(const Geometry::FAxisAlignedBox2d& InBox, TFunctionRef<void(int32)> InFunc) const
	{
		const FIntPoint MinCell = GetCell(InBox.Min);
		const FIntPoint MaxCell = GetCell(InBox.Max);

		for (int32 CellY = MinCell.Y; CellY <= MaxCell.Y; ++CellY)
		{
			for (int32 CellX = MinCell.X; CellX <= MaxCell.X; ++CellX)
			{
				if (const TArray<int32>* const VertexIndices = Cells.Find(FIntPoint(CellX, CellY)))
				{
					for (const int32 VertexIndex : *VertexIndices)
					{
						InFunc(VertexIndex);
					}
				}
			}
		}
	}

private:
	FIntPoint GetCell(const FVector2d& InPoint) const
	{
		return FIntPoint(FMath::FloorToInt32((InPoint.X - Origin.X) / CellSize), FMath::FloorToInt32((InPoint.Y - Origin.Y) / CellSize));
	}

	TMap<FIntPoint, TArray<int32>> Cells;
	FVector2d Origin = FVector2d::ZeroVector;
	double Extent = 0.0;
	double CellSize = 1.0;
};

/**
 * Moves each vertex onto an earlier vertex that is within the tolerance.
 * @return the number of vertices that were moved
 */
int32 SnapNearbyVertices(TArray<FVector2d>& InOutVertices, const FVertexGrid& InGrid, double InTolerance)
{
	const double ToleranceSquared = InTolerance * InTolerance;

	int32 SnapCount = 0;

	for (int32 VertexIndex = 0; VertexIndex < InOutVertices.Num(); ++VertexIndex)
	{
		Geometry::FAxisAlignedBox2d VertexBox = Geometry::FAxisAlignedBox2d::Empty();
		VertexBox.Contain(InOutVertices[VertexIndex]);
		VertexBox.Expand(InTolerance);

		// Earlier vertices have already moved onto any vertex before them, so the earliest one nearby is where they all meet
		int32 TargetIndex = VertexIndex;
		InGrid.ForEachVertexInBox(VertexBox,
			[&InOutVertices, VertexIndex, ToleranceSquared, &TargetIndex](int32 InOtherIndex)
			{
				if (InOtherIndex < TargetIndex && FVector2d::DistSquared(InOutVertices[InOtherIndex], InOutVertices[VertexIndex]) <= ToleranceSquared)
				{
					TargetIndex = InOtherIndex;
				}
			});

		if (InOutVertices[TargetIndex] != InOutVertices[VertexIndex])
		{
			InOutVertices[VertexIndex] = InOutVertices[TargetIndex];
			++SnapCount;
		}
	}

	return SnapCount;
}

/**
 * Edges on the same segment become one edge, or none if they cancel out. Edges with no length are removed.
 * @return the number of edges that were removed
 */
int32 ResolveCoincidentEdges(TConstArrayView<FVector2d> InVertices, TArray<Geometry::FIndex2i>& InOutEdges)
{
	// The triangulation merges vertices at the same position, so the segments are between those
	TMap<FVector2d, int32> FirstAtPosition;
	FirstAtPosition.Reserve(InVertices.Num());

	TArray<int32> MergedVertices;
	MergedVertices.SetNumUninitialized(InVertices.Num());
	for (int32 VertexIndex = 0; VertexIndex < InVertices.Num(); ++VertexIndex)
	{
		MergedVertices[VertexIndex] = FirstAtPosition.FindOrAdd(InVertices[VertexIndex], VertexIndex);
	}

	// For each segment, add 1 for each edge going from its lower vertex index to its higher one, and subtract 1 for each edge going back.
	// Zero means they cancel out.
	TMap<TPair<int32, int32>, int32> NetCounts;
	NetCounts.Reserve(InOutEdges.Num());
	for (const Geometry::FIndex2i& Edge : InOutEdges)
	{
		const int32 A = MergedVertices[Edge.A];
		const int32 B = MergedVertices[Edge.B];
		if (A != B)
		{
			NetCounts.FindOrAdd(TPair<int32, int32>(FMath::Min(A, B), FMath::Max(A, B))) += A < B ? 1 : -1;
		}
	}

	const int32 EdgeCount = InOutEdges.Num();
	TArray<Geometry::FIndex2i> ResolvedEdges;
	ResolvedEdges.Reserve(EdgeCount);

	for (const Geometry::FIndex2i& Edge : InOutEdges)
	{
		const int32 A = MergedVertices[Edge.A];
		const int32 B = MergedVertices[Edge.B];
		int32* const NetCount = A != B ? NetCounts.Find(TPair<int32, int32>(FMath::Min(A, B), FMath::Max(A, B))) : nullptr;

		// Keep one edge per segment, pointing the way its count says
		if (NetCount && *NetCount != 0)
		{
			const TPair<int32, int32> Segment(FMath::Min(A, B), FMath::Max(A, B));
			ResolvedEdges.Emplace(*NetCount > 0 ? Segment.Key : Segment.Value, *NetCount > 0 ? Segment.Value : Segment.Key);
			*NetCount = 0;
		}
	}

	InOutEdges = MoveTemp(ResolvedEdges);
	return EdgeCount - InOutEdges.Num();
}

/**
 * Splits each edge at its T-junctions: the vertices that lie on it, within the tolerance. Each edge keeps its direction.
 * @return the number of edges that were split
 */
int32 SplitEdgesAtTJunctions(TConstArrayView<FVector2d> InVertices, const FVertexGrid& InGrid, double InTolerance, TArray<Geometry::FIndex2i>& InOutEdges)
{
	const double ToleranceSquared = InTolerance * InTolerance;

	TArray<Geometry::FIndex2i> SplitEdges;
	SplitEdges.Reserve(InOutEdges.Num());

	// Vertices lying on the current edge, along with how far along the edge each one lies
	TArray<TPair<double, int32>> VerticesOnEdge;

	int32 SplitCount = 0;

	for (const Geometry::FIndex2i& Edge : InOutEdges)
	{
		const FVector2d A = InVertices[Edge.A];
		const FVector2d B = InVertices[Edge.B];
		const FVector2d AB = B - A;
		const double LengthSquared = AB.SquaredLength();

		VerticesOnEdge.Reset();

		if (LengthSquared > 0.0)
		{
			Geometry::FAxisAlignedBox2d EdgeBox = Geometry::FAxisAlignedBox2d::Empty();
			EdgeBox.Contain(A);
			EdgeBox.Contain(B);

			EdgeBox.Expand(InTolerance);

			InGrid.ForEachVertexInBox(EdgeBox,
				[&InVertices, &VerticesOnEdge, &A, &B, &AB, LengthSquared, ToleranceSquared](int32 InVertexIndex)
				{
					const FVector2d Vertex = InVertices[InVertexIndex];

					// Vertices at the edge's own ends are joined to them by the triangulation rather than blocking the edge
					if (FVector2d::DistSquared(Vertex, A) <= ToleranceSquared || FVector2d::DistSquared(Vertex, B) <= ToleranceSquared)
					{
						return;
					}

					const double Alpha = FVector2d::DotProduct(Vertex - A, AB) / LengthSquared;
					if (Alpha <= 0.0 || Alpha >= 1.0)
					{
						return;
					}

					// Distance to the edge within the tolerance, compared squared as the cross product over the edge length
					const double Cross = FVector2d::CrossProduct(AB, Vertex - A);
					if (Geometry::ExactPredicates::Orient2(A, B, Vertex) == 0.0 || Cross * Cross <= ToleranceSquared * LengthSquared)
					{
						VerticesOnEdge.Emplace(Alpha, InVertexIndex);
					}
				});
		}

		if (VerticesOnEdge.IsEmpty())
		{
			SplitEdges.Add(Edge);
			continue;
		}

		VerticesOnEdge.Sort(
			[](const TPair<double, int32>& InLeft, const TPair<double, int32>& InRight)
			{
				return InLeft.Key < InRight.Key;
			});

		int32 PreviousVertexIndex = Edge.A;
		for (const TPair<double, int32>& VertexOnEdge : VerticesOnEdge)
		{
			// Several vertices can share a position on the edge, and only one of them needs to split it
			if (FVector2d::DistSquared(InVertices[VertexOnEdge.Value], InVertices[PreviousVertexIndex]) <= ToleranceSquared)
			{
				continue;
			}

			SplitEdges.Emplace(PreviousVertexIndex, VertexOnEdge.Value);
			PreviousVertexIndex = VertexOnEdge.Value;
		}
		SplitEdges.Emplace(PreviousVertexIndex, Edge.B);

		++SplitCount;
	}

	InOutEdges = MoveTemp(SplitEdges);
	return SplitCount;
}

} // Anonymous namespace
} // Private

int32 GetTriangulationTriangleCount(int32 InVertexCount)
{
	// A triangulation of V points has 2V - 2 - H triangles, where H is the number of those points on its convex hull,
	// which is at least 3. Only the subset of those triangles that lands inside the polygons is kept.
	return FMath::Max(0, 2 * InVertexCount - 5);
}

void AddPolygonsGeometry(const FGeometryBuilder& InBuilder, TConstArrayView<Geometry::FGeneralPolygon2d> InPolygons, EVertexGroup InGroup, int32 InPrimitiveIndex, const TCHAR* InDebugName)
{
	if (InPolygons.IsEmpty())
	{
		return;
	}

	TArray<Geometry::FGeneralPolygon2d> ResolvedPolygons;
	if (!Geometry::PolygonsUnion(InPolygons, ResolvedPolygons, /*bCopyInputOnFailure*/true))
	{
		UE_LOGF(LogDoodle, Verbose, "The polygons of the %ls of the primitive at index %d could not be resolved, so they are triangulated as they are", InDebugName, InPrimitiveIndex);
	}

	if (ResolvedPolygons.IsEmpty())
	{
		return;
	}

	Geometry::FConstrainedDelaunay2d Delaunay;
	Delaunay.FillRule = Geometry::FConstrainedDelaunay2d::EFillRule::NonZero;

	for (const Geometry::FGeneralPolygon2d& Polygon : ResolvedPolygons)
	{
		// Holes go in as plain edges, wound against their outer, and the fill rule cuts them out.
		// As hole edges, the triangulation would never fill past them, losing any island inside a hole.
		Delaunay.Add(Polygon.GetOuter());
		for (const Geometry::FPolygon2d& Hole : Polygon.GetHoles())
		{
			Delaunay.Add(Hole);
		}
	}

	// The triangulation loses an edge when a vertex is on it or very close to it, when edges overlap, or when an edge has no length.
	// Clean those up first.
	{
		const Private::FVertexGrid VertexGrid(Delaunay.Vertices);
		const double OnEdgeTolerance = VertexGrid.GetExtent() * 1e-9;

		const int32 SnapCount = Private::SnapNearbyVertices(Delaunay.Vertices, VertexGrid, OnEdgeTolerance);
		UE_CLOGF(SnapCount > 0, LogDoodle, Verbose, "The %ls of the primitive at index %d snapped %d vertices onto others very close by", InDebugName, InPrimitiveIndex, SnapCount);

		const int32 SplitCount = Private::SplitEdgesAtTJunctions(Delaunay.Vertices, VertexGrid, OnEdgeTolerance, Delaunay.Edges);
		UE_CLOGF(SplitCount > 0, LogDoodle, Verbose, "The %ls of the primitive at index %d split %d boundary edges at vertices lying on them", InDebugName, InPrimitiveIndex, SplitCount);

		const int32 DropCount = Private::ResolveCoincidentEdges(Delaunay.Vertices, Delaunay.Edges);
		UE_CLOGF(DropCount > 0, LogDoodle, Verbose, "The %ls of the primitive at index %d dropped %d boundary edges that cancel out or have no length", InDebugName, InPrimitiveIndex, DropCount);
	}

	if (!Delaunay.Triangulate())
	{
		UE_LOGF(LogDoodle, Verbose, "The %ls of the primitive at index %d lost boundary edges when triangulated, so its triangles are classified against its polygons instead", InDebugName, InPrimitiveIndex);

		// A box test first skips most polygons cheaply
		TArray<Geometry::FAxisAlignedBox2d> PolygonBounds;
		PolygonBounds.Reserve(ResolvedPolygons.Num());
		for (const Geometry::FGeneralPolygon2d& Polygon : ResolvedPolygons)
		{
			PolygonBounds.Add(Polygon.GetOuter().Bounds());
		}

		Delaunay.Triangulate(
			[&ResolvedPolygons, &PolygonBounds](const TArray<FVector2d>& InVertices, const Geometry::FIndex3i& InTriangle)
			{
				const FVector2d Centroid = (InVertices[InTriangle.A] + InVertices[InTriangle.B] + InVertices[InTriangle.C]) / 3.0;
				for (int32 PolygonIndex = 0; PolygonIndex < ResolvedPolygons.Num(); ++PolygonIndex)
				{
					if (PolygonBounds[PolygonIndex].Contains(Centroid) && ResolvedPolygons[PolygonIndex].Contains(Centroid))
					{
						return true;
					}
				}
				return false;
			});
	}

	if (Delaunay.Triangles.IsEmpty())
	{
		UE_LOGF(LogDoodle, Verbose, "The %ls of the primitive at index %d was left undrawn as its polygons could not be triangulated", InDebugName, InPrimitiveIndex);
		return;
	}

	InBuilder.SetVertexGroup(InGroup);

	// Delaunay's fill rule drops every triangle outside the polygons,
	// so emitting the whole triangulation would leave unreferenced vertices, causing padding in the scene buffer.
	TArray<int32> VertexRemap;
	VertexRemap.Init(INDEX_NONE, Delaunay.Vertices.Num());

	auto MapVertex =
		[&InBuilder, &Delaunay, &VertexRemap](int32 InSourceIndex)->int32
		{
			int32& MappedIndex = VertexRemap[InSourceIndex];
			if (MappedIndex == INDEX_NONE)
			{
				MappedIndex = InBuilder.AddVertex(FVector2f(Delaunay.Vertices[InSourceIndex]));
			}
			return MappedIndex;
		};

	for (const Geometry::FIndex3i& Triangle : Delaunay.Triangles)
	{
		// Evaluation order is unspecified. Evaluate them as locals first.
		// https://en.cppreference.com/cpp/language/eval_order
		const int32 IndexA = MapVertex(Triangle.A);
		const int32 IndexB = MapVertex(Triangle.B);
		const int32 IndexC = MapVertex(Triangle.C);

		InBuilder.AddTriangle(IndexA, IndexB, IndexC);
	}
}

} // UE::Doodle
