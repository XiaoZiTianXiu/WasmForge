// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Geometry/DoodleGeoLasso.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Curve/GeneralPolygon2.h"
#include "Geometry/DoodleGeo.h"
#include "Geometry/DoodleGeoPolygon.h"
#include "Geometry/DoodleGeoStroke.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Polygon2.h"
#include "Primitives/DoodleLasso.h"

namespace UE::Doodle
{

uint32 HashGeometry(const FDoodleLassos& InLassos, int32 InLassoIndex)
{
	uint32 Hash = HashBrushGeometry(InLassos.GetBrushStyles(), InLassoIndex);
	Hash = HashCombineFast(Hash, HashPoints(InLassos.GetPoints(InLassoIndex)));
	Hash = HashCombineFast(Hash, HashStrokeScales(InLassos.GetStrokeScales(InLassoIndex)));

	const bool bHasFillOpacity = InLassos.GetFillOpacities()[InLassoIndex] > 0.f;
	Hash = HashCombineFast(Hash, GetTypeHash(bHasFillOpacity));
	return Hash;
}

FGeometrySize GetGeometrySize(const FDoodleLassos& InLassos, const FGeometryOptions& InOptions)
{
	const TConstArrayView<int32> PointRanges = InLassos.GetPointRanges();
	const TConstArrayView<float> BrushSizes = InLassos.GetBrushSizes();
	const TConstArrayView<float> FillOpacities = InLassos.GetFillOpacities();

	const int32 LassoCount = ensure(PointRanges.Num() == BrushSizes.Num() && PointRanges.Num() == FillOpacities.Num())
		? PointRanges.Num()
		: FMath::Min(PointRanges.Num(), BrushSizes.Num(), FillOpacities.Num());

	if (LassoCount == 0)
	{
		// Return empty size if no lasso. No lasso can return an empty "exact" geometry size.
		return FGeometrySize();
	}

	FGeometrySize Size;

	for (int32 Index = 0; Index < LassoCount; ++Index)
	{
		// BuildGeometry earlies out for brush sizes less than 0
		if (BrushSizes[Index] <= 0.f)
		{
			continue;
		}

		const TConstArrayView<FVector2f> Points = InLassos.GetPoints(Index);
		const int32 PointCount = Points.Num();

		const FPolylineStyle Style
			{
				.BrushSize = BrushSizes[Index],
				.StrokeScales = InLassos.GetStrokeScales(Index),
			};

		// A preview keeps the open path, and a lasso short of three distinct points encloses nothing and caps into a dot
		if (InOptions.bPreview || PointCount < 3 || !HasValidPath(Points))
		{
			Size.Accumulate(GetPolylineGeometrySize(PointCount, Style));
			continue;
		}

		Size.Accumulate(GetClosedPolylineGeometrySize(Points, Style));

		if (FillOpacities[Index] > 0.f)
		{
			// The fill comes out of a triangulation of the lasso's points, which adds a vertex wherever the lasso crosses itself
			Size.Bound = EGeometrySizeBound::Estimate;
			Size.VertexCount += PointCount;
			Size.TriangleCount += GetTriangulationTriangleCount(PointCount);
		}
	}

	return Size;
}

void BuildGeometry(const FGeometryBuilder& InBuilder, const FDoodleLassos& InLassos, int32 InLassoIndex, const FGeometryOptions& InOptions)
{
	const TConstArrayView<FVector2f> Points = InLassos.GetPoints(InLassoIndex);
	const float BrushSize = InLassos.GetBrushSizes()[InLassoIndex];
	if (Points.IsEmpty() || BrushSize <= 0.f)
	{
		return;
	}

	const FPolylineStyle Style
		{
			.BrushSize = BrushSize,
			.StrokeScales = InLassos.GetStrokeScales(InLassoIndex),
		};

	// A preview is an open lasso with no fill, and a lasso short of three distinct points encloses nothing and caps into a dot
	if (InOptions.bPreview || Points.Num() < 3 || !HasValidPath(Points))
	{
		BuildPolylineGeometry(InBuilder, Points, Style);
		return;
	}

	BuildClosedPolylineGeometry(InBuilder, Points, Style);

	if (InLassos.GetFillOpacities()[InLassoIndex] > 0.f)
	{
		TArray<FVector2d> FillVertices;
		FillVertices.Reserve(Points.Num());
		for (const FVector2f& Point : Points)
		{
			FillVertices.Add(FVector2d(Point));
		}

		const Geometry::FGeneralPolygon2d FillPolygon(Geometry::FPolygon2d(MoveTemp(FillVertices)));
		AddPolygonsGeometry(InBuilder, MakeConstArrayView(&FillPolygon, 1), EVertexGroup::Fill, InLassoIndex, TEXT("fill"));
	}
}

FVertexColors GetVertexColors(const FDoodleLassos& InLassos, int32 InLassoIndex)
{
	const FLinearColor BrushColor = InLassos.GetBrushColors()[InLassoIndex];
	return FVertexColors
		{
			.Stroke = BrushColor,
			.Fill = GetFillColor(BrushColor, InLassos.GetFillOpacities()[InLassoIndex]),
		};
}

} // UE::Doodle
