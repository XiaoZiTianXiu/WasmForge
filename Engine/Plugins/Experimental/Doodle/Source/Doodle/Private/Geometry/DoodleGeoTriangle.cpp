// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoTriangle.h"
#include "Geometry/DoodleGeo.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/EnumerateRange.h"
#include "Primitives/DoodleTriangle.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Returns true if any of the triangle's edges has no length */
bool HasNearZeroLengthEdge(const FVector2f (&InEdges)[3])
{
	for (const FVector2f& Edge : InEdges)
	{
		if (Edge.IsNearlyZero())
		{
			return true;
		}
	}
	return false;
}

} // Anonymous namespace
} // Private

uint32 HashGeometry(const FDoodleTriangles& InTriangles, int32 InTriangleIndex)
{
	uint32 Hash = HashBrushGeometry(InTriangles.GetBrushStyles(), InTriangleIndex);
	Hash = HashCombineFast(Hash, HashPoints(InTriangles.GetPoints(InTriangleIndex)));

	const bool bHasFillOpacity = InTriangles.GetFillOpacities()[InTriangleIndex] > 0.f;
	Hash = HashCombineFast(Hash, GetTypeHash(bHasFillOpacity));
	return Hash;
}

FGeometrySize GetGeometrySize(const FDoodleTriangles& InTriangles, const FGeometryOptions& InOptions)
{
	FGeometrySize Size;

	const TConstArrayView<float> FillOpacities = InTriangles.GetFillOpacities();

	for (TConstEnumerateRef<float> BrushSize : EnumerateRange(InTriangles.GetBrushSizes()))
	{
		// BuildGeometry earlies out for brush sizes of zero or less
		if (*BrushSize <= 0.f)
		{
			continue;
		}

		const TConstArrayView<FVector2f> Points = InTriangles.GetPoints(BrushSize.GetIndex());
		if (Points.Num() != 3)
		{
			continue;
		}

		const FVector2f Edges[] = 
			{
				Points[2] - Points[1], // Side opposite to Point[0]
				Points[2] - Points[0], // Side opposite to Point[1]
				Points[1] - Points[0], // Side opposite to Point[2]
			};
		// Skip if there are zero-length edges
		if (Private::HasNearZeroLengthEdge(Edges))
		{
			continue;
		}

		const int32 ArcSegmentCount = GetSemiCircleSegmentCount(*BrushSize * 0.5f);

		// Each corner has: 1 inner vertex and 2 outer (overshooting incoming and outgoing edge normals respectively)
		// And (ArcSegmentCount-1) additional vertices for the arc segments.
		const int32 PerCornerVertexCount = 3 + ArcSegmentCount - 1;

		// ArcSegmentCount of triangles + the quad forming the body of one of the neighboring edges.
		const int32 PerCornerTriangleCount = ArcSegmentCount + 2;

		// Border
		Size.VertexCount += 3 * PerCornerVertexCount;
		Size.TriangleCount += 3 * PerCornerTriangleCount;

		const float FillOpacity = FillOpacities[BrushSize.GetIndex()];
		if (FillOpacity > 0.f)
		{
			// Fill 3 vertices to form a triangle
			Size.VertexCount += 3;
			Size.TriangleCount += 1;
		}
	}

	return Size;
}

void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleTriangles& InTriangles, int32 InTriangleIndex, const FGeometryOptions& InOptions)
{
	const TConstArrayView<FVector2f> Points = InTriangles.GetPoints(InTriangleIndex);
	const float BrushSize = InTriangles.GetBrushSizes()[InTriangleIndex];

	if (BrushSize <= 0.f || Points.Num() != 3)
	{
		return;
	}

	const FVector2f Edges[] = 
		{
			Points[2] - Points[1], // Side opposite to Point[0]
			Points[2] - Points[0], // Side opposite to Point[1]
			Points[1] - Points[0], // Side opposite to Point[2]
		};

	// Skip if there are zero-sized edges
	if (Private::HasNearZeroLengthEdge(Edges))
	{
		return;
	}

	const float EdgeLengths[] =
		{
			Edges[0].Length(),
			Edges[1].Length(),
			Edges[2].Length(),
		};

	const float Perimeter = EdgeLengths[0] + EdgeLengths[1] + EdgeLengths[2];
	check(!FMath::IsNearlyZero(Perimeter)); // None of the edges were near zero. Perimeter can't be zero.

	const float FillOpacity     = InTriangles.GetFillOpacities()[InTriangleIndex];
	const float BrushHalfSize   = BrushSize * 0.5f;
	const int32 ArcSegmentCount = GetSemiCircleSegmentCount(BrushHalfSize);

	// https://mathworld.wolfram.com/Incenter.html
	const FVector2f Incenter = (1.f / Perimeter) * FVector2f(
		(EdgeLengths[0] * Points[0].X + EdgeLengths[1] * Points[1].X + EdgeLengths[2] * Points[2].X),
		(EdgeLengths[0] * Points[0].Y + EdgeLengths[1] * Points[1].Y + EdgeLengths[2] * Points[2].Y)
	);

	// https://mathworld.wolfram.com/Inradius.html
	const float DoubleArea = FMath::Abs(Edges[0].X * Edges[1].Y - Edges[0].Y * Edges[1].X);
	const float Inradius   = DoubleArea / Perimeter;

	// Compute outwards normals of the triangle edges
	FVector2f EdgeNormals[3];
	for (int32 EdgeIndex = 0; EdgeIndex < 3; ++EdgeIndex)
	{
		const FVector2f Start     = Points[EdgeIndex];
		const FVector2f End       = Points[FMath::WrapExclusive(EdgeIndex + 1, 0, 3)];
		const FVector2f Direction = (End - Start).GetSafeNormal();

		FVector2f Normal = FVector2f(-Direction.Y, Direction.X);

		// Ensure that the normal is outwards
		const FVector2f EdgeMidpoint = (Start + End) * 0.5f;
		if (FVector2f::DotProduct(Normal, EdgeMidpoint - Incenter) < 0.f)
		{
			Normal = -Normal;
		}
		EdgeNormals[EdgeIndex] = Normal;
	}

	const float InnerAlpha = FMath::IsNearlyZero(Inradius) ? 0.f : FMath::Min(BrushHalfSize, Inradius) / Inradius;

	int32 Incoming[3]; // outer vertex extrapolated from the edge entering the corner
	int32 Outgoing[3]; // outer vertex extrapolated from the edge exiting the corner
	int32 Inner[3];

	// position of each inner vertex, reused for the fill triangle
	FVector2f InnerPosition[3];

	for (int32 CornerIndex = 0; CornerIndex < 3; ++CornerIndex)
	{
		const int32 NextCornerIndex    = FMath::WrapExclusive(CornerIndex + 2, 0, 3);
		const FVector2f Point          = Points[CornerIndex];
		const FVector2f IncomingNormal = EdgeNormals[NextCornerIndex];
		const FVector2f OutgoingNormal = EdgeNormals[CornerIndex];

		InnerPosition[CornerIndex] = FMath::Lerp(Point, Incenter, InnerAlpha);

		Incoming[CornerIndex] = InBuilder.AddVertex(Point + IncomingNormal * BrushHalfSize);
		Outgoing[CornerIndex] = InBuilder.AddVertex(Point + OutgoingNormal * BrushHalfSize);
		Inner[CornerIndex]    = InBuilder.AddVertex(InnerPosition[CornerIndex]);
	}

	// Round each outer corner with an arc from incoming to outgoing
	for (int32 CornerIndex = 0; CornerIndex < 3; ++CornerIndex)
	{
		const FVector2f Point          = Points[CornerIndex];
		const FVector2f IncomingNormal = EdgeNormals[FMath::WrapExclusive(CornerIndex + 2, 0, 3)];
		const FVector2f OutgoingNormal = EdgeNormals[CornerIndex];

		// Short-way angle from the incoming to the outgoing normal
		const float Dot        = FMath::Clamp(FVector2f::DotProduct(IncomingNormal, OutgoingNormal), -1.f, 1.f);
		const float Cross      = FVector2f::CrossProduct(IncomingNormal, OutgoingNormal);
		const float SweepAngle = FMath::Acos(Dot) * FMath::Sign(Cross);

		int32 PreviousArcVertex = Incoming[CornerIndex];
		for (int32 ArcSegmentIndex = 1; ArcSegmentIndex <= ArcSegmentCount; ++ArcSegmentIndex)
		{
			int32 CurrentArcVertex;
			if (ArcSegmentIndex == ArcSegmentCount)
			{
				// Reuse the outgoing outer vertex exactly so the arc closes onto the next edge quad.
				CurrentArcVertex = Outgoing[CornerIndex];
			}
			else
			{
				const float Theta    = SweepAngle * (static_cast<float>(ArcSegmentIndex) / static_cast<float>(ArcSegmentCount));
				const float SinTheta = FMath::Sin(Theta);
				const float CosTheta = FMath::Cos(Theta);

				const FVector2f ArcDirection(
					IncomingNormal.X * CosTheta - IncomingNormal.Y * SinTheta,
					IncomingNormal.X * SinTheta + IncomingNormal.Y * CosTheta
				);
				CurrentArcVertex = InBuilder.AddVertex(Point + ArcDirection * BrushHalfSize);
			}

			InBuilder.AddTriangle(Inner[CornerIndex], PreviousArcVertex, CurrentArcVertex);
			PreviousArcVertex = CurrentArcVertex;
		}
	}

	// Each edge is a quad between its two edge-aligned outer vertices and the two inner vertices.
	for (int32 EdgeIndex = 0; EdgeIndex < 3; ++EdgeIndex)
	{
		const int32 NextEdgeIndex = FMath::WrapExclusive(EdgeIndex + 1, 0, 3);
		InBuilder.AddTriangle(Outgoing[EdgeIndex], Incoming[NextEdgeIndex], Inner[NextEdgeIndex]);
		InBuilder.AddTriangle(Outgoing[EdgeIndex], Inner[NextEdgeIndex]   , Inner[EdgeIndex]);
	}

	// Fill triangle
	if (FillOpacity > 0.f)
	{
		InBuilder.SetVertexGroup(EVertexGroup::Fill);

		const int32 FillV0 = InBuilder.AddVertex(InnerPosition[0]);
		const int32 FillV1 = InBuilder.AddVertex(InnerPosition[1]);
		const int32 FillV2 = InBuilder.AddVertex(InnerPosition[2]);

		InBuilder.AddTriangle(FillV0, FillV1, FillV2);
	}
}

FVertexColors GetVertexColors(const FDoodleTriangles& InTriangles, int32 InTriangleIndex)
{
	const FLinearColor BrushColor = InTriangles.GetBrushColors()[InTriangleIndex];
	return FVertexColors
		{
			.Stroke = BrushColor,
			.Fill = GetFillColor(BrushColor, InTriangles.GetFillOpacities()[InTriangleIndex]),
		};
}

} // UE::Doodle
